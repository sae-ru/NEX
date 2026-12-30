"""Exercise a real SDK build, an owned-resource executable and the DLPack ABI."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

if sys.platform not in {"darwin", "linux"}:
    sys.exit(77)
root = Path(__file__).resolve().parents[1]
provider = root / "tools/tensor"
nex, cxx = map(lambda x: str(Path(x).absolute()), sys.argv[1:])
with tempfile.TemporaryDirectory() as work:
    env = dict(os.environ, NEX=nex, CXX=cxx, NX_FEATURES="", NX_BENCH="0")
    if sys.platform == "darwin":
        env["SDKROOT"] = subprocess.check_output(
            ["xcrun", "--sdk", "macosx", "--show-sdk-path"], text=True).strip()
    def run(*args):
        return subprocess.check_output(args, env=env, cwd=work, text=True)
    meta = json.loads(run(nex,"describe","--field","model.tensor_provider","--json"))["value"]
    for task, name in (("tensor cuda gemm", "gemm"), ("onnx tensorrt", "open_onnx"),
                       ("native opencv resize", "resize"),
                       ("tensor rtsp", "open_rtsp"),
                       ("tensor engine_ns", "engine_ns"), ("safetensors weights", "load_weight"),
                       ("libtorch multiple inputs outputs", "forward_many")):
        card = json.loads(run(nex, "find", task, "--limit", "1", "--json"))["results"][0]
        assert card["declarations"][0]["symbol"] == "tensor::" + name, card
    assert meta["default_io_bytes"] == 128 << 20 and meta["engine_batch"]
    run(cxx, "-std=c++20", provider/"core_test.cpp", "-o", "core")
    assert "zero copies" in run("./core")
    run("bash", provider/"build.sh", "bundle-test")
    work = Path(work)/"bundle-test"
    run(sys.executable, provider/"supervise_test.py", work/"nex-supervise")
    (work/"smoke.nex").write_bytes((provider/"smoke.nex").read_bytes())
    run(nex, "build", "smoke.nex", "--target", "native", "--profile", "release", "-o", "smoke")
    assert "tensor OK" in run("./smoke", "--nex-foreign", "foreign.json")
    monitored = subprocess.run(["./smoke", "--nex-foreign", "foreign.json"], cwd=work,
                               env=dict(env, NEX_MEMCHECK="1"), check=True, capture_output=True,
                               text=True, timeout=60)
    markers = [line.split()[1:] for line in monitored.stderr.splitlines()
               if line.startswith("NEX_TENSOR_MEMORY/1 ")]
    assert markers, monitored.stderr
    for values in markers:
        live, device_live, peak, cached, gpu, npu, errors = map(int, values)
        assert live == device_live == peak == gpu == npu == errors == 0, values
        assert cached >= 0

    # Compile a second, independent consumer. A borrowed resource cannot
    # cross module identities, but an immutable pinned byte range can.
    def sha(data):
        return hashlib.sha256(data).hexdigest()

    probe = work / "reader"
    probe.mkdir()
    source = work / "exchange.nex"
    template = """module exchange;
import "./tensor.nex" as t;
server extern fn inspect(data: bytes) -> result<bool> !{ffi} = foreign("reader", "inspect", "@PIN@");
server fn main() -> unit !{ffi, io} {
  let input = unwrap(t::full_f32([6220800], 1.0));
  let data = unwrap(t::as_bytes(input));
  assert(resource_close(input));
  assert(unwrap(inspect(data)));
  assert(unwrap(t::metrics())[3] == 0);
  print("independent consumer OK");
}
"""
    source.write_text(template.replace("@PIN@", "0"*64))
    signature = sha("".join(run(nex,"ffi",source,"--symbol","inspect","--json").split()).encode())
    (work/"probe_signature.h").write_text('#define PROBE_PIN "' + signature + '"\n')
    darwin = sys.platform == "darwin"
    entry = "reader.dylib" if darwin else "reader.so"
    run(cxx, "-std=c++20", "-fPIC", "-dynamiclib" if darwin else "-shared",
        "-I", root/"runtime", "-I", work, provider/"pin_probe.cpp", "-o", probe/entry)
    (probe/"LICENSE").write_bytes((root/"LICENSE").read_bytes())
    platform = json.loads((work/"bundle/manifest.json").read_text())["platform"]
    manifest = dict(schema="nex.foreign-bundle/1", platform=platform, entry=entry,
                    exports=dict(inspect=signature), notices=["LICENSE"],
                    files=[dict(path=p, sha256=sha((probe/p).read_bytes())) for p in [entry,"LICENSE"]])
    raw = json.dumps(manifest).encode()
    (probe/"manifest.json").write_bytes(raw)
    source.write_text(template.replace("@PIN@", sha(raw)))
    grants = json.loads((work/"foreign.json").read_text())
    grants["module_limit"] = 2
    grants["libraries"]["reader"] = dict(directory="reader", manifest_sha256=sha(raw), exports=["inspect"])
    (work/"dual.json").write_text(json.dumps(grants))
    assert "independent consumer OK" in run(nex,"run",source,"--foreign","dual.json")

    # Optional integration tier with explicitly provisioned local fixtures.
    if os.environ.get("NEX_TENSOR_PROFILE_MODELS"):
        models = Path(os.environ["NEX_TENSOR_PROFILE_MODELS"]).resolve(strict=True)
        env.update(NEX_TENSOR_MODEL_DIR=str(models), NX_FEATURES="ort")
        work = work.parent
        run("bash", provider/"build.sh", "ort", models/"large.onnx", models/"conv.onnx")
        work = work/"ort"
        (work/"profile_smoke.nex").write_bytes((provider/"profile_smoke.nex").read_bytes())
        run(nex, "build", "profile_smoke.nex", "--target", "native", "--profile", "release", "-o", "profile")
        for timing in ("0", "1"):
            env["NEX_TENSOR_TIMING"] = timing
            assert "rebind, async and rollback OK" in run("./profile", "--nex-foreign", "foreign.json")
