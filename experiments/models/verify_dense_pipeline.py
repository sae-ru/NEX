#!/usr/bin/env python3
"""Exercise dense NEX buffers across real ONNX Runtime and both NMS APIs."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import statistics
import subprocess
import sys

from make_fixtures import model, node


PROGRAM = """
fn weighted(score: f64, factor: f64) -> f64 { return score * factor; }

fn candidate(rows: d::F32, i: i64) -> nms::Candidate {
  let offset = 5 * i;
  return nms::Candidate(i, weighted(unwrap(d::f32_at(rows, offset + 4)), 1.0),
    list(4, fn(j: i64) -> f64 { return unwrap(d::f32_at(rows, offset + j)); }));
}

server fn main() -> unit !{ffi, io} {
  let boxes = unwrap(d::pack_f32([
    0.0, 0.0, 3.0, 1.0, 0.5,
    1.0, 0.0, 4.0, 1.0, 0.5,
    9.0, 0.0, 12.0, 1.0, 0.25
  ]));
  let gain_a = unwrap(d::pack_f32([
    1.0,1.0,1.0,1.0,1.5, 1.0,1.0,1.0,1.0,1.0, 1.0,1.0,1.0,1.0,1.0
  ]));
  let gain_b = unwrap(d::pack_f32([
    1.0,1.0,1.0,1.0,1.0, 1.0,1.0,1.0,1.0,1.5, 1.0,1.0,1.0,1.0,1.0
  ]));
  var i = 0;
  while i < 31 {
    var gain = gain_a;
    if i % 2 == 1 { gain = gain_b; }
    let start = t::monotonic();
    let output = unwrap(infer_bytes([boxes.data, gain.data]));
    let rows = unwrap(d::view_f32(output[0], 15));
    let selected = unwrap(d::nms_f32(rows, 0.5));
    let elapsed = unwrap(t::elapsed(start, t::monotonic()));
    assert(selected == [i % 2, 2]);
    assert(nms::select([candidate(rows, 0), candidate(rows, 1), candidate(rows, 2)], 0.5) == selected);
    print(elapsed);
    i = i + 1;
  }
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("sdk", "runtime", "output"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--backend", choices=("onnx-cpu", "onnx-cuda"), default="onnx-cpu")
    a = parser.parse_args()
    sdk, runtime, out = a.sdk.resolve(), a.runtime.resolve(strict=True), a.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    compiler = sdk / "bin/nex"
    shape = [3, 5]
    inputs, outputs = [("X", shape), ("gain", shape)], [("Y", shape)]
    graph = model("scores", [node("weight", "Mul", ["X", "gain"], ["Y"])], inputs, outputs)
    (out / "scores.onnx").write_bytes(graph)

    def ports(items):
        return [dict(name=name, dtype="f32", shape=dimensions) for name, dimensions in items]

    spec = {"schema": "nex.model-artifact/1", "id": "scores", "sha256": hashlib.sha256(graph).hexdigest(),
            "inputs": ports(inputs), "outputs": ports(outputs)}
    (out / "spec.json").write_text(json.dumps(spec), encoding="utf-8")
    app = out / "app"
    subprocess.run([sys.executable, "-B", Path(__file__).with_name("prepare_session.py"),
                    "--sdk", sdk, "--runtime", runtime, "--backend", a.backend, "--model", out / "scores.onnx",
                    "--spec", out / "spec.json", "--output", app], check=True, timeout=240)
    path = app / "main.nex"
    original = path.read_text(encoding="utf-8")
    prefix = original[:original.index("server fn main()")].replace(
        "module inference;", 'module inference;\nimport "std/dense.nex" as d;\n'
        'import "std/nms.nex" as nms;\nimport "std/time.nex" as t;')
    path.write_text(prefix + PROGRAM, encoding="utf-8")
    env = dict(os.environ, NEX_RESOURCE_DIR=str(sdk / "share/nex"), NEX_MODEL_TRACE_FILE=str(out / "trace.jsonl"))

    def cli(*args):
        run = subprocess.run([compiler, *args], cwd=app, env=env, text=True,
                             capture_output=True, timeout=420)
        if run.returncode:
            raise RuntimeError(run.stdout[-1100:] + run.stderr[-1000:])
        return run.stdout

    built = json.loads(cli("build", "--profile", "release", "--json"))
    exe = Path(built["executable"])
    digest = hashlib.sha256(exe.read_bytes()).hexdigest()
    if digest != built["binary_sha256"]:
        raise RuntimeError("binary digest differs from the build receipt")
    ir = Path(built["llvm"]).read_text()
    for instruction in ("call ptr @nex_numeric_nms_at(", "call ptr @nex_dense_at(", "fmul double"):
        if instruction not in ir:
            raise RuntimeError("missing native operation " + instruction)
    run = json.loads(cli("run", "--foreign", "host.json", "--profile", "release", "--json"))
    if run.get("build_key") != built["build_key"]:
        raise RuntimeError("the run used a different build than the verified binary")
    elapsed = list(map(int, run["stdout"].splitlines()))
    trace = [json.loads(row) for row in (out / "trace.jsonl").read_text().splitlines()]
    if (len(elapsed) != 31 or len(trace) != 31 or any(v <= 0 for v in elapsed)
            or any(v["backend"] != a.backend or v["cold"] != (i == 0) or v["sha256"] != spec["sha256"]
                   for i, v in enumerate(trace))):
        raise RuntimeError("wrong backend, model, timing or session lifetime")
    if hashlib.sha256(exe.read_bytes()).hexdigest() != digest:
        raise RuntimeError("binary changed during the run")
    report = dict(schema="nex.dense-pipeline/1", matched=True, backend=a.backend,
                  model_sha256=spec["sha256"], revision=built["revision"], build_key=built["build_key"],
                  binary_sha256=digest, first_ns=elapsed[0], warm_median_ns=statistics.median(elapsed[1:]),
                  warm_ns=elapsed[1:], session_opens=1, verified_calls=31)
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({k: v for k, v in report.items() if k != "warm_ns"}))


if __name__ == "__main__":
    main()
