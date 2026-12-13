#!/usr/bin/env python3
"""Run NEX's emitted examples/gpu-cuda.nex against CUDA C++ on one device."""
import argparse
from array import array
import ctypes as C
import hashlib
import json
import os
from pathlib import Path
import random
import statistics

REFERENCE = b"""
extern "C" __global__ void affine_cpp(const double *x, const double *gain,
    double *out, unsigned *errors, unsigned lanes, unsigned steps) {
  unsigned i = blockDim.x * blockIdx.x + threadIdx.x;
  if (i < lanes) out[i] = __dadd_rn(__dmul_rn(x[i],gain[i]), 1.0);
}
extern "C" __global__ void affine_checked(const double *x, const double *gain,
    double *out, unsigned *errors, unsigned lanes, unsigned steps) {
  unsigned i = blockDim.x * blockIdx.x + threadIdx.x;
  if (i < lanes) {
    double v = __dmul_rn(x[i],gain[i]);
    double w = __dadd_rn(v,1.0);
    bool ok = isfinite(x[i]) && isfinite(gain[i]) && isfinite(v) && isfinite(w);
    out[i] = ok && w != 0.0 ? w : 0.0;
    errors[i] = ok ? 0 : 7;
  }
}
"""


def call(lib, name, *args):
    status = getattr(lib, name)(*args)
    if status:
        raise RuntimeError(f"{name} returned {status}")


def ptx(rtc, source, compute):
    major, minor = C.c_int(), C.c_int()
    call(rtc, "nvrtcVersion", C.byref(major), C.byref(minor))
    if major.value < 12:
        raise RuntimeError("NVRTC 12+ is required")
    prog = C.c_void_p()
    call(rtc, "nvrtcCreateProgram", C.byref(prog), source, b"bench.cu", 0, None, None)
    try:
        flags = (C.c_char_p * 3)(b"--std=c++20", b"--fmad=false",
                                 f"--gpu-architecture=compute_{compute}".encode())
        size = C.c_size_t()
        if rtc.nvrtcCompileProgram(prog, len(flags), flags):
            call(rtc, "nvrtcGetProgramLogSize", prog, C.byref(size))
            log = C.create_string_buffer(size.value)
            call(rtc, "nvrtcGetProgramLog", prog, log)
            raise RuntimeError(log.value.decode(errors="replace"))
        call(rtc, "nvrtcGetPTXSize", prog, C.byref(size))
        blob = C.create_string_buffer(size.value)
        call(rtc, "nvrtcGetPTX", prog, blob)
        return blob, f"{major.value}.{minor.value}"
    finally:
        call(rtc, "nvrtcDestroyProgram", C.byref(prog))


def benchmark(cuda, blob, compact):
    def cu(name, *args):
        call(cuda, "cu" + name, *args)
    module = C.c_void_p()
    cu("ModuleLoadData", C.byref(module), blob)
    keys = ["nex_generated_cuda_map", "affine_cpp", "affine_checked"]
    kernels = {k: C.c_void_p() for k in keys}
    for key, function in kernels.items():
        cu("ModuleGetFunction", C.byref(function), module, key.encode())
    count, block = 1048576, 256
    x = array("d", [-1.0, 2.5, 3.25, -4.25, 0.5, 6., -1.5, 7.25]) * (count // 8)
    gain = array("d", [1., 3., 4., 0.5, -2., -1., 0., 10.]) * (count // 8)
    expected = array("d", [v * g + 1. for v, g in zip(x[:8], gain[:8])]) * (count // 8)
    def alloc(size):
        ptr = C.c_uint64()
        cu("MemAlloc_v2", C.byref(ptr), C.c_size_t(size))
        return ptr
    args = [alloc(count * n) for n in (8, 8, 8, 4)] + [C.c_uint(count), C.c_uint(1024)]
    for ptr, data in zip(args, [x, gain]):
        cu("MemcpyHtoD_v2", ptr, data.tobytes(), C.c_size_t(count * 8))
    params = (C.c_void_p * len(args))(*(C.addressof(a) for a in args))

    def launch(key):
        cu("LaunchKernel", kernels[key], count // block, 1, 1, block, 1, 1, 0, None, params, None)
    for key in keys:
        cu("MemsetD8_v2", args[2], 255, C.c_size_t(count * 8))
        cu("MemsetD8_v2", args[3], 255, C.c_size_t(count * 4))
        launch(key)
        status = bytes([255]) * 8 if compact and key == keys[0] else bytes(count * 4)
        for index, want in [(2, expected.tobytes()), (3, status)]:
            if index == 3 and key == "affine_cpp":
                continue
            got = C.create_string_buffer(len(want))
            cu("MemcpyDtoH_v2", got, args[index], C.c_size_t(len(want)))
            if got.raw != want:
                raise RuntimeError(f"{key} mismatch in output {index}")
        for _ in range(12):
            launch(key)
    # The checked C++ control writes dense statuses. Give NEX private scratch
    # so alternating the order of the timings cannot pollute its sentinel.
    first = alloc(8)
    cu("MemsetD8_v2", first, 255, C.c_size_t(8))
    dense = args[3].value
    cu("CtxSynchronize")
    begin, end = C.c_void_p(), C.c_void_p()
    for event in (begin, end):
        cu("EventCreate", C.byref(event), 0)
    trials, batch = [], 32
    rng = random.Random(20261212)
    for _ in range(30):
        row = {}
        for key in rng.sample(keys, len(keys)):
            args[3].value = first.value if compact and key == keys[0] else dense
            cu("EventRecord", begin, None)
            for _ in range(batch):
                launch(key)
            cu("EventRecord", end, None)
            cu("EventSynchronize", end)
            ms = C.c_float()
            cu("EventElapsedTime", C.byref(ms), begin, end)
            row[key] = ms.value * 1000 / batch
        trials.append(row)
    # Run error lanes after timing. The rest of the buffer remains valid.
    cu("MemcpyHtoD_v2", args[0], array("d", [float("nan"), 1e308]).tobytes(), C.c_size_t(16))
    args[3].value = first.value if compact else dense
    launch(keys[0])
    flags = (C.c_uint * 3)()
    if compact:
        word = C.c_uint64()
        cu("MemcpyDtoH_v2", C.byref(word), args[3], C.c_size_t(8))
        if word.value != 7:
            raise RuntimeError("did not report the first failing lane")
        # Verify a nonzero lane index and a clean launch after reset.
        for lane, value in [(0, 1 << 32 | 7), (1, (1 << 64) - 1)]:
            cu("MemsetD8_v2", first, 255, C.c_size_t(8))
            cu("MemcpyHtoD_v2", args[0], x[:lane+1].tobytes(), C.c_size_t(8 * (lane + 1)))
            launch(keys[0])
            cu("MemcpyDtoH_v2", C.byref(word), args[3], C.c_size_t(8))
            if word.value != value:
                raise RuntimeError("bad first-error index or stale error on reuse")
    else:
        cu("MemcpyDtoH_v2", flags, args[3], C.c_size_t(C.sizeof(flags)))
    if not compact and list(flags) != [7, 7, 0]:
        raise RuntimeError("missing per-lane NaN/overflow rejection")
    ratios = [r[keys[0]] / r[keys[1]] for r in trials]
    bootstrap = sorted(statistics.median(rng.choices(ratios, k=len(ratios))) for _ in range(10000))
    return dict(lanes=count, batch=batch, matched=True, first_error=compact, invalid_lanes=[0, 1] if compact else list(flags),
                median_us={k: statistics.median(r[k] for r in trials) for k in keys},
                paired_ratio=statistics.median(ratios), ci95=[bootstrap[249], bootstrap[9749]],
                trials_us=trials)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--shader", required=True, type=Path)
    parser.add_argument("--nvrtc", required=True, type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--first-error", action="store_true")
    a = parser.parse_args()
    shader = a.shader.read_bytes()
    path = a.nvrtc.resolve(strict=True)
    if os.name == "nt":
        directory = os.add_dll_directory(str(path.parent))
    rtc = C.CDLL(str(path))
    cuda = C.WinDLL("nvcuda.dll") if os.name == "nt" else C.CDLL("libcuda.so.1")
    call(cuda, "cuInit", 0)
    device, major, minor = C.c_int(), C.c_int(), C.c_int()
    call(cuda, "cuDeviceGet", C.byref(device), 0)
    name = C.create_string_buffer(256)
    call(cuda, "cuDeviceGetName", name, len(name), device)
    call(cuda, "cuDeviceComputeCapability", C.byref(major), C.byref(minor), device)
    compute = major.value * 10 + minor.value
    prefix = b"#define NEX_CUDA_FIRST_ERROR 1\n" if a.first_error else b""
    blob, version = ptx(rtc, prefix + shader + REFERENCE, compute)
    ctx = C.c_void_p()
    call(cuda, "cuCtxCreate_v2", C.byref(ctx), 0, device)
    try:
        result = benchmark(cuda, blob, a.first_error)
    finally:
        # A private context owns all allocations, events and the loaded module.
        call(cuda, "cuCtxDestroy_v2", ctx)
    result.update(schema="nex.cuda-affine/1", nvrtc=version, device=name.value.decode(),
                  compute=compute, shader_sha256=hashlib.sha256(shader).hexdigest())
    a.output.write_text(json.dumps(result, indent=2))
    print(json.dumps({k: v for k, v in result.items() if k != "trials_us"}))


if __name__ == "__main__":
    main()
