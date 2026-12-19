"""Test driver only. The SDK and generated executable never launch Python."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import statistics
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
EPS = dict(cpu="CPU", cuda="CUDA", tensorrt="Tensorrt", tensorrt_graph="Tensorrt", zhouyi="Zhouyi")

def baseline(a):
    import numpy as np
    import onnxruntime as ort
    opts = ort.SessionOptions()
    opts.intra_op_num_threads = opts.inter_op_num_threads = 1
    if a.backend != "cpu":
        opts.add_session_config_entry("session.disable_cpu_ep_fallback", "1")
    ep = EPS[a.backend] + "ExecutionProvider"
    if ep not in ort.get_available_providers():
        raise RuntimeError("Python runtime lacks " + ep)
    model = Path(os.environ["NEX_TENSOR_MODEL_DIR"]) / a.graph
    options = {}
    if a.backend in ("tensorrt", "tensorrt_graph"):
        tag = f"{hashlib.sha256(model.read_bytes()).hexdigest()}-{a.backend}-0-{ort.get_version_string()}"
        cache = Path(os.environ["NEX_TENSOR_TRT_CACHE"]) / hashlib.sha256(tag.encode()).hexdigest()
        cache.mkdir(exist_ok=True)
        options = {"trt_engine_cache_enable": True, "trt_engine_cache_path": str(cache)}
    if a.backend == "tensorrt_graph":
        options["trt_cuda_graph_enable"] = True
    session = ort.InferenceSession(model.read_bytes(), opts, providers=[(ep, options)])
    if session.get_providers()[0] != ep:
        raise RuntimeError("unexpected provider")
    device = "cuda" if a.backend in ("cuda","tensorrt","tensorrt_graph") else "cpu"
    x = ort.OrtValue.ortvalue_from_numpy(np.ones(a.shape, dtype=np.float32),device,0)
    output = session.get_outputs()[0]
    shape = [d if isinstance(d,int) else a.shape[0] for d in output.shape]
    y = ort.OrtValue.ortvalue_from_shape_and_type(shape,np.float32,device,0)
    binding = session.io_binding()
    binding.bind_ortvalue_input(session.get_inputs()[0].name, x)
    binding.bind_ortvalue_output(output.name,y)
    samples = [0] * a.count
    for i in range(-8, a.count):
        start = time.perf_counter_ns()
        session.run_with_iobinding(binding)
        binding.synchronize_outputs()
        elapsed = time.perf_counter_ns() - start
        if i >= 0:
            samples[i] = elapsed
    for t in samples:
        print(t)
    print(hashlib.sha256(y.numpy().tobytes()).hexdigest())

def compare(a):
    root = Path.cwd()
    if a.backend in ("tensorrt", "tensorrt_graph"):
        # The three processes must deserialize the same optimized plan.
        import tempfile
        temp = tempfile.TemporaryDirectory(dir=root)
        os.environ["NEX_TENSOR_TRT_CACHE"] = temp.name
    per_block = a.count // a.blocks
    inp = "unwrap(t::upload(x, 0, 0))" if a.backend in ("cuda","tensorrt","tensorrt_graph") else "x"
    template = (HERE / "bench.nex.in").read_text()
    for k, v in dict(graph=a.graph,backend=a.backend,count=per_block,shape=a.shape,input=inp).items():
        template = template.replace("@"+k.upper()+"@",str(v))
    (root/"bench.nex").write_text(template)
    suffix = ".exe" if os.name == "nt" else ""
    exe = root/("bench-"+a.backend+suffix)
    nex = os.environ.get("NEX","nex")
    subprocess.run([nex,"build","bench.nex","--target","native","--profile","release",
                    "-o",str(exe),"--quiet"], check=True)
    jobs = {"cpp":[str(root/("direct"+suffix)),a.graph,a.backend,str(per_block),*map(str,a.shape)],
            "nex":[str(exe),"--nex-foreign","foreign.json"]}
    if not a.no_python:
        jobs["python"] = [sys.executable, str(__file__), *sys.argv[1:],"--count",str(per_block),"--blocks","1","--baseline"]
    model = Path(os.environ["NEX_TENSOR_MODEL_DIR"]) / a.graph
    report = dict(backend=a.backend,graph=a.graph,shape=a.shape,
                  graph_sha256=hashlib.sha256(model.read_bytes()).hexdigest(),
                  binary_sha256=hashlib.sha256(exe.read_bytes()).hexdigest(),
                  host=platform.machine(),compiler=json.loads(subprocess.check_output(
                      [nex,"describe","--field","model.session_provider","--json"]))["toolchain"],
                  samples_ns=[], rounds=a.rounds, count=a.count, blocks=a.blocks,
                  order=[], warmup=8, affinity=sorted(os.sched_getaffinity(0))
                  if hasattr(os,"sched_getaffinity") else None)
    for i in range(a.rounds):
        row = {lang: [] for lang in jobs}
        for k in range(a.blocks):
            # Alternate short blocks to limit scheduler/DVFS drift. Never
            # drop samples, normalize time or constrain process affinity.
            sequence = list(jobs)
            if a.blocks > 1:
                offset = ((i*a.blocks+k)//2) % len(sequence)
                sequence = sequence[offset:] + sequence[:offset]
            if (i*a.blocks+k) % 2:
                sequence.reverse()
            report["order"].append(sequence)
            for lang in sequence:
                lines = subprocess.check_output(jobs[lang],text=True,timeout=300).splitlines()
                if len(lines)!=per_block+1 or min(map(int,lines[:-1]))<=0:
                    raise ValueError((lang,lines[:2],lines[-2:]))
                if lines[-1]!=report.setdefault("result_sha256",lines[-1]):
                    raise ValueError((lang,"output mismatch",lines[-1],report["result_sha256"]))
                row[lang].extend(map(int,lines[:-1]))
        report["samples_ns"].append(row)
        (root/(a.backend+".json")).write_text(json.dumps(report))
    if a.backend in ("tensorrt", "tensorrt_graph"):
        engines = list(Path(temp.name).rglob("*.engine"))
        if len(engines) != 1:
            raise ValueError("comparison requires one shared TensorRT engine")
        report["engine_sha256"] = hashlib.sha256(engines[0].read_bytes()).hexdigest()
    med = statistics.median
    times = {lang: [med(row[lang]) for row in report["samples_ns"]] for lang in jobs}
    report["median_us"] = {k:round(med(v)/1000,3) for k,v in times.items()}
    report["ratios"] = [n/c for n,c in zip(times["nex"],times["cpp"])]
    report["ratio"] = med(report["ratios"])
    report["within_5_percent"] = report["ratio"]<=1.05 and sum(r<=1.05 for r in report["ratios"])>=0.8*a.rounds
    (root/(a.backend+".json")).write_text(json.dumps(report))
    print(json.dumps({k:v for k,v in report.items() if k not in ("samples_ns","order")}))

if __name__ == "__main__":
    p=argparse.ArgumentParser()
    p.add_argument("backend", choices=EPS)
    p.add_argument("--count", default=40, type=int)
    p.add_argument("--blocks", default=1, type=int)
    p.add_argument("--rounds", default=5, type=int)
    p.add_argument("--graph", default="conv.onnx",choices=["conv.onnx","fixed.onnx","small.onnx","static-small.onnx","matrix.onnx","half.onnx","pointwise.onnx","model.bin"])
    p.add_argument("--shape",nargs="+", type=int, default=[8,3,640,640])
    p.add_argument("--baseline", action="store_true")
    p.add_argument("--no-python", action="store_true")
    a=p.parse_args()
    if a.count<1 or a.rounds<1: p.error("positive trial counts required")
    if a.blocks < 1 or a.count % a.blocks: p.error("blocks must divide count")
    baseline(a) if a.baseline else compare(a)
