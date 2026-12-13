#!/usr/bin/env python3
"""Bind a trusted model and runtime to a reusable, typed NEX provider."""
import argparse
import base64
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import re
import shutil
import struct
import subprocess
import tempfile

ORIGIN = Path(__file__).resolve().parent
BACKENDS = {
    "onnx-cpu": ("ORT", "CPU", ".onnx"),
    "onnx-cuda": ("ORT", "GPU", ".onnx"),
    "onnx-zhouyi": ("ORT", "NPU", ".onnx"),
    "rknn": ("RKNN", "NPU", ".rknn"),
    "torch-cpu": ("TORCH", "CPU", ".pt"),
    "torch-cuda": ("TORCH", "GPU", ".pt"),
}
TYPES = {"f32": "f", "i32": "i", "i8": "b", "u8": "B"}


def sha(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def quote(text):
    if not isinstance(text, str) or not 1 <= len(text) <= 128 or not text.isprintable():
        raise ValueError("invalid model or port name")
    return json.dumps(text, ensure_ascii=False)


def read_spec(path, model):
    if path.stat().st_size > 65536 or not 0 < model.stat().st_size <= 64 * 1024 * 1024:
        raise ValueError("invalid model or spec size")
    spec = json.loads(path.read_text(encoding="utf-8"))
    keys = {"id", "schema", "sha256", "inputs", "outputs"}
    if not isinstance(spec, dict) or set(spec) not in (keys, keys | {"precision"}):
        raise ValueError("unexpected spec fields")
    if spec["schema"] != "nex.model-artifact/1" or spec["sha256"] != sha(model):
        raise ValueError("model schema or SHA-256 mismatch")
    quote(spec["id"])
    if spec.setdefault("precision", "vendor") != "vendor":
        raise ValueError("a single session cannot provide a match-cpu cross-check")
    total = 0
    for direction in ("inputs", "outputs"):
        ports = spec[direction]
        if not isinstance(ports, list) or not 1 <= len(ports) <= 16:
            raise ValueError("expected 1..16 ports in each direction")
        names = set()
        for port in ports:
            if not isinstance(port, dict) or set(port) != {"name", "dtype", "shape"}:
                raise ValueError("malformed port")
            quote(port["name"])
            if port["name"] in names or port["dtype"] not in TYPES:
                raise ValueError("duplicate port name or unsupported dtype")
            names.add(port["name"])
            shape = port["shape"]
            if (not isinstance(shape, list) or not 1 <= len(shape) <= 4
                    or any(type(x) is not int or x < 1 for x in shape)
                    or math.prod(shape) > 262144):
                raise ValueError("invalid static shape or too many elements")
            total += math.prod(shape) * struct.calcsize("<" + TYPES[port["dtype"]])
    if total > 786432:
        raise ValueError("combined host tensor payload exceeds 786432 bytes")
    return spec


def port_args(port):
    return (quote(port["name"]) + ", m::DType::" + port["dtype"].upper()
            + "(), " + json.dumps(port["shape"]))


def model_source(spec):
    def ports(direction):
        return "[" + ", ".join("m::Port(" + port_args(p) + ")" for p in spec[direction]) + "]"
    return (f'm::Model({quote(spec["id"])}, "{spec["sha256"]}", m::Precision::Vendor(), '
            + ports("inputs") + ", " + ports("outputs") + ")")


def example_source(path, spec):
    if not path:
        return "server fn main() -> unit !{io} { print(encode_json(definition())); }"
    case = json.loads(path.read_text(encoding="utf-8"))
    def raw(port, data):
        if len(data) != math.prod(port["shape"]) or not all(math.isfinite(x) for x in data):
            raise ValueError("invalid example data")
        packed = struct.pack("<" + str(len(data)) + TYPES[port["dtype"]], *data)
        return 'unwrap(decode_base64("' + base64.b64encode(packed).decode() + '"))'
    inputs = ["unwrap(m::tensor(" + port_args(p) + ", " + raw(p, data) + "))"
              for p, data in zip(spec["inputs"], case["inputs"], strict=True)]
    checks = [f'  assert(result.outputs[{i}].data == {raw(p, data)});'
              for i, (p, data) in enumerate(zip(spec["outputs"], case["expected"], strict=True))]
    return """server fn verify_session() -> unit !{ffi} {
  let input = [""" + ", ".join(inputs) + """];
  let result = unwrap(infer(input));
  assert(result.device == device() && !result.fallback_used);
""" + "\n".join(checks) + """
}
server test fn twice() -> unit !{ffi} {
  verify_session();
  verify_session();
}
server fn main() -> unit !{ffi, io} {
  verify_session();
  verify_session();
  print("PASS");
}"""


def torch_abi_flags(prefix):
    # Respect the vendor's C++ ABI choice without running its CMake code.
    path = prefix / "share/cmake/Torch/TorchConfig.cmake"
    if not path.is_file():
        return []
    text = path.read_text(encoding="utf-8")
    choices = set(re.findall(r"(?m)^\s*set\(TORCH_CXX_FLAGS\s+[^\n]*?-D_GLIBCXX_USE_CXX11_ABI=([01])\b", text))
    if len(choices) > 1:
        raise ValueError("ambiguous LibTorch C++ ABI")
    return ["-D_GLIBCXX_USE_CXX11_ABI=" + x for x in choices]


def benchmark_source(batch, pin, blocks):
    if type(blocks) is not int or not 1 <= blocks <= 32:
        raise ValueError("choose 1 to 32 blocks of 320 frames")
    template = "bench_batch.nex.in" if batch else "bench_session.nex.in"
    return (ORIGIN / template).read_text().replace("@PIN@", pin).replace("@TOTAL@", str(32+320*blocks))


def prepare(a, root):
    sdk = a.sdk.resolve(strict=True)
    resources = sdk / "share/nex"
    compiler = sdk / "bin/nex"
    engine, kind, suffix = BACKENDS[a.backend]
    system = platform.system()
    arch = {"aarch64": "arm64", "arm64": "arm64", "x86_64": "x86_64"}.get(platform.machine())
    if not arch or system not in ("Linux", "Darwin"):
        raise ValueError("native session preparation currently requires Linux or macOS")
    if kind == "NPU" and (system != "Linux" or arch != "arm64"):
        raise ValueError("NPU sessions require Linux ARM64 and the matching vendor runtime")
    if a.device < 0 or a.device > 127 or (kind != "GPU" and a.device):
        raise ValueError("only CUDA supports a nonzero device ordinal (0..127)")
    aoti = engine == "TORCH" and a.model.suffix.lower() == ".pt2"
    if a.model.suffix.lower() != suffix and not aoti:
        raise ValueError("expected a " + (".pt or .pt2" if engine == "TORCH" else suffix) + " artifact for " + a.backend)
    runtime = a.runtime.resolve(strict=True)
    if engine == "TORCH":
        torch = runtime
        runtime = torch / "lib" / ("libtorch.dylib" if system == "Darwin" else "libtorch.so")
    if not runtime.is_file():
        raise ValueError("runtime library unavailable")
    spec = read_spec(a.spec, a.model)
    env = dict(os.environ, NEX_RESOURCE_DIR=str(resources))
    def cli(*args):
        cmd = [compiler, *args, "--json"]
        p = subprocess.run(cmd, cwd=root, env=env, capture_output=True, text=True, timeout=180)
        if p.returncode:
            raise ValueError(f"{args}: {p.stdout[-1400:]} {p.stderr[-400:]}")
        return json.loads(p.stdout)
    def write(path, value):
        (root / path).write_text(json.dumps(value, indent=2, sort_keys=True) + "\n", encoding="utf-8")

    descriptor = cli("describe", "--field", "model")
    if a.backend not in descriptor["value"].get("session_provider", {}).get("backends", []):
        raise ValueError("SDK does not advertise this session backend")
    write("nex.json", {"schema": "nex.project/1", "language": descriptor["language"], "entry": "main.nex"})
    runtime_hash = sha(runtime)
    source = (ORIGIN / "session/main.nex.in").read_text(encoding="utf-8")
    if a.batch:
        if len(spec["inputs"]) != 1 or len(spec["outputs"]) != 1:
            raise ValueError("--batch requires one input and one output")
        source += '''
server extern fn model_run_many(frames: list<bytes>) -> result<list<bytes>> !{ffi} =
  foreign("model", "model_run_many", "@PIN@");

/// Execute 1 to 16 independent frames in order on this session.
pub server fn infer_batch_bytes(frames: list<bytes>) -> result<list<bytes>> !{ffi} {
  return model_run_many(frames);
}
'''
    # Use one substitution pass. Names supplied by the model are data.
    fields = {"MODEL": model_source(spec), "BACKEND": a.backend, "KIND": kind,
              "DEVICE": str(a.device), "PROVENANCE": "runtime SHA256 at preparation " + runtime_hash,
              "EXAMPLE": example_source(a.example, spec)}
    def emit(pin):
        generated = re.sub(r"@([A-Z]+)@", lambda m: {**fields, "PIN": pin}[m[1]], source)
        (root / "main.nex").write_text(generated, encoding="utf-8")
    emit("0" * 64)
    signature = cli("ffi", "--symbol", "model_run")
    digest = hashlib.sha256(json.dumps(signature, sort_keys=True, separators=(",", ":"),
                                       ensure_ascii=False).encode()).hexdigest()
    bundle = root / "bundle"
    bundle.mkdir()
    shutil.copyfile(a.model, bundle / "model.bin")
    if sha(bundle / "model.bin") != spec["sha256"]:
        raise ValueError("model changed during preparation")
    write("bundle/model.json", spec)
    config = dict(spec, backend=a.backend, runtime=str(runtime), device=a.device, device_kind=kind)
    (root / "model-config.inc").write_text(
        "static constexpr const char modelConfiguration[]=" + json.dumps(json.dumps(config)) + ";\n")
    flags = [a.cxx, "-std=c++20", "-O3", "-ffp-contract=off", "-fPIC", "-shared", "-fvisibility=hidden",
             "-I" + str(resources / "runtime"), "-I" + str(root), "-I" + str(ORIGIN),
             "-DNEX_SESSION_" + engine, '-DNEX_MODEL_SIGNATURE="' + digest + '"',
             ORIGIN / "session/module.cpp", "-o", bundle / "module.so", "-pthread", "-ldl"]
    exports = {"model_run": digest}
    if a.batch:
        if cli("ffi", "--symbol", "model_run_many") != signature:
            raise ValueError("frame ABI differs from single-call ABI")
        flags.append("-DNEX_SESSION_BATCH")
        exports["model_run_many"] = digest
    notices = [resources / "runtime/third_party/JSON-LICENSE.MIT"]
    if engine == "ORT":
        headers = resources / "tools/owned-opencl/include"
        flags += ["-I" + str(headers)]
        notices.append(headers / "ONNX-LICENSE")
        if a.backend == "onnx-zhouyi":
            flags.append("-DNEX_SESSION_ZHOUYI")
            notices.append(headers / "OPENCL-LICENSE")
    if engine == "RKNN":
        if not a.include or not (a.include / "rknn_api.h").is_file():
            raise ValueError("provide the installed RKNN headers with --include")
        flags += ["-I" + str(a.include.resolve())]
        notices.append(a.license or a.include / "LICENSE")
    if engine == "TORCH":
        if system == "Linux":
            flags += torch_abi_flags(torch)
        if aoti:
            flags.append("-DNEX_SESSION_AOTI")
        flags += ["-I" + str(torch / "include"), "-I" + str(torch / "include/torch/csrc/api/include"),
                  "-L" + str(torch / "lib"), "-Wl,-rpath," + str(torch / "lib"),
                  "-ltorch", "-ltorch_cpu", "-lc10"]
        if kind == "GPU":
            # CUDA kernels are registered when the shared library loads.
            flags += ["-Wl,--no-as-needed", "-ltorch_cuda", "-lc10_cuda", "-Wl,--as-needed"]
        notices.append(a.license or torch / "LICENSE")
    subprocess.run(flags, check=True, cwd=root, timeout=300)
    (bundle / "NOTICE").write_text("\n".join(p.read_text(encoding="utf-8") for p in notices), encoding="utf-8")
    target = ("macos" if system == "Darwin" else "linux") + "-" + arch
    write("bundle/manifest.json", {"schema": "nex.foreign-bundle/1", "platform": target,
        "entry": "module.so", "exports": exports, "notices": ["NOTICE"],
        "files": [{"path": p.name, "sha256": sha(p)} for p in sorted(bundle.iterdir())]})
    pin = sha(bundle / "manifest.json")
    emit(pin)
    write("host.json", {"schema": "nex.foreign-host/1", "module_limit": 64,
        "libraries": {"model": {"directory": "bundle", "manifest_sha256": pin, "exports": list(exports)}}})
    if a.benchmark:
        if len(spec["inputs"]) != 1 or len(spec["outputs"]) != 1:
            raise ValueError("benchmark requires one input and one output")
        for name in ("x0", "x1"):
            shutil.copyfile(a.benchmark / name, root / name)
        (root / "main.nex").write_text(benchmark_source(a.batch, pin, a.blocks))
        # dladdr resolves the executable directory for the direct C++ path.
        shutil.copyfile(bundle / "model.bin", root / "model.bin")
        direct = list(flags)
        direct.remove("-shared")
        direct.append(f"-DNEX_BENCH_TOTAL={32+320*a.blocks}")
        direct[direct.index(ORIGIN / "session/module.cpp")] = ORIGIN / "bench_session.cpp"
        direct[direct.index(bundle / "module.so")] = root / "direct"
        if a.batch:
            direct.append("-DNEX_BENCH_BATCH")
        subprocess.run(direct, check=True, cwd=root, timeout=300)
    cli("check")
    cli("foreign", "host.json")
    if a.benchmark:
        cli("build", "--profile", "release", "-o", "bench")
    report = {"schema": "nex.model-session-preparation/1", "backend": a.backend,
        "device": a.device, "target": target, "compiler_build": descriptor["compiler_build"],
        "hardware_executed": False, "model_sha256": spec["sha256"], "manifest_sha256": pin,
        "runtime": str(runtime), "runtime_sha256_at_preparation": runtime_hash,
        "runtime_immutable_pin": False}
    if a.benchmark:
        report.update(benchmark_blocks=a.blocks, benchmark_frames_per_call=8 if a.batch else 1)
    write("preparation.json", report)
    return report


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for option in ("sdk", "model", "spec", "runtime", "output"):
        p.add_argument("--" + option, type=Path, required=True)
    p.add_argument("--backend", choices=BACKENDS, required=True)
    p.add_argument("--device", type=int, default=0)
    p.add_argument("--include", type=Path)
    p.add_argument("--license", type=Path)
    p.add_argument("--benchmark", type=Path, metavar="DIR", help="build NEX and C++ timed drivers using x0 and x1 from DIR")
    p.add_argument("--batch", action="store_true", help="also export ordered single-port inference for 1..16 frames")
    p.add_argument("--blocks", type=int, default=1, help="1 to 32 measured blocks of 320 frames per launch")
    p.add_argument("--example", type=Path)
    p.add_argument("--cxx", default="c++")
    args = p.parse_args()
    if not 1 <= args.blocks <= 32 or (args.blocks != 1 and not args.benchmark):
        p.error("--blocks needs --benchmark and a count from 1 to 32")
    dest = args.output.absolute()
    if dest.exists():
        p.error("output must be a new directory")
    with tempfile.TemporaryDirectory(prefix="nex-model-", dir=dest.parent) as tmp:
        root = Path(tmp) / "project"
        root.mkdir()
        try:
            report = prepare(args, root)
        except (KeyError, OSError, TypeError, ValueError, OverflowError, struct.error, subprocess.SubprocessError) as e:
            p.error(str(e))
        root.rename(dest)
    print(json.dumps(report))


if __name__ == "__main__":
    main()
