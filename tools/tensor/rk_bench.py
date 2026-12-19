"""Direct RKNN v2 Python reference for the documented NHWC i8 fixture."""
import ctypes as c
import hashlib
import json
import os
from pathlib import Path
from statistics import median
import subprocess
import sys
import time


class Input(c.Structure):
    _fields_ = [("index", c.c_uint32), ("buf", c.c_void_p), ("size", c.c_uint32),
                ("pass_through", c.c_uint8), ("dtype", c.c_int), ("fmt", c.c_int)]


class Output(c.Structure):
    _fields_ = [("want_float", c.c_uint8), ("prealloc", c.c_uint8), ("index", c.c_uint32),
                ("buf", c.c_void_p), ("size", c.c_uint32)]


def python():
    lib = c.CDLL("librknnrt.so")
    ctx = c.c_uint64()
    model = Path(os.environ["NEX_TENSOR_MODEL_DIR"],"model.bin").read_bytes()
    x = c.create_string_buffer(Path("x0").read_bytes())
    expected = Path("y0").read_bytes()
    if len(x)-1 != 224*224*3 or len(expected)!=4004:
        raise ValueError("wrong fixture")
    y = c.create_string_buffer(len(expected))
    inp = Input(0,c.addressof(x),len(x)-1,0,2,1)
    out = Output(1,1,0,c.addressof(y),len(expected))
    def check(code):
        if code: raise RuntimeError(code)
    check(lib.rknn_init(c.byref(ctx),model,len(model),0,None))
    try:
        for i in range(-16,160):
            start = time.perf_counter_ns()
            check(lib.rknn_inputs_set(ctx,1,c.byref(inp)))
            check(lib.rknn_run(ctx,None))
            check(lib.rknn_outputs_get(ctx,1,c.byref(out),None))
            check(lib.rknn_outputs_release(ctx,1,c.byref(out)))
            dt = time.perf_counter_ns()-start
            if y.raw != expected: raise ValueError("wrong RKNN output")
            if i>=0: print(dt)
    finally:
        check(lib.rknn_destroy(ctx))


def compare():
    jobs = {"cpp":["./direct-rk"], "nex":["./bench-rk","--nex-foreign","foreign.json"],
            "python":[sys.executable,__file__,"python"]}
    rows = []
    for i in range(5):
        row = {}
        for key in (list(jobs) if i%2==0 else list(reversed(jobs))):
            lines = subprocess.check_output(jobs[key],text=True,timeout=120).splitlines()
            row[key] = [int(v) for v in lines if v.isdecimal()]
            if len(row[key])!=160 or min(row[key])<=0:
                raise ValueError((key,lines[:3]))
        rows.append(row)
    times = {key:[median(r[key]) for r in rows] for key in jobs}
    ratios = [a/b for a,b in zip(times["nex"],times["cpp"])]
    model = Path(os.environ["NEX_TENSOR_MODEL_DIR"], "model.bin")
    report = dict(backend="rknn", graph="model.bin", shape=[1,224,224,3],
                  rounds=5, count=160, warmup=16,
                  graph_sha256=hashlib.sha256(model.read_bytes()).hexdigest(),
                  result_sha256=hashlib.sha256(Path("y0").read_bytes()).hexdigest(),
                  median_us={k:median(v)/1000 for k,v in times.items()},
                  ratio=median(ratios),ratios=ratios, within_5_percent=sum(r<=1.05 for r in ratios)>=4,
                  sha256={f:hashlib.sha256(Path(f).read_bytes()).hexdigest()
                          for f in ["x0","y0","bench-rk","direct-rk"]})
    print(json.dumps(report))
    Path("rknn.json").write_text(json.dumps(dict(report,samples_ns=rows)))


if __name__ == "__main__":
    python() if sys.argv[1:] == ["python"] else compare()
