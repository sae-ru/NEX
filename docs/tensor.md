# Native tensors in SDK 2.4

See [video batches](video.md) for timestamp selection, MJPEG, decoder reuse and asynchronous decoding.

See [model preparation](model-tools.md) for graph inspection, SafeTensors and verification.

Development API for Linux, macOS and native Windows x64, language 0.30. Native programs use
`server resource Tensor` with `!{ffi}`. One optional native module owns
storage and calls vendor APIs in process. This keeps opaque handles inside
a single authorized ABI boundary. Existing std/compute and std/model wire
types keep their separate limits. No language migration is needed.

## First run

Use an installed SDK with a C++20 toolchain. Set NEX_SDK to its root.
Under macOS set SDKROOT using `xcrun --sdk macosx --show-sdk-path`.

```sh
export NEX="$NEX_SDK/bin/nex"
tools="$NEX_SDK/share/nex/tools/tensor"
"$NEX" describe --field model.tensor_provider --json
bash "$tools/build.sh" demo
cp "$tools/smoke.nex" demo/
cd demo
"$NEX" build smoke.nex --target native --profile release -o smoke
./smoke --nex-foreign foreign.json
```

The builder uses Bash, the NEX compiler, a C++ compiler, POSIX tools
and SHA-256. It runs no Python model converter. The generated tensor.nex,
foreign.json and bundle directory share a pin. Keep the source and pin when
reviewing changes. Rebuild the module on the deployment OS. A standalone
runtime needs the executable, catalogue, bundle, vendor libraries, authorized
artifacts and required notices. Vendor paths and system drivers remain
operator dependencies. Review native modules and model files before loading.

## Build options

Select adapters with a space-separated NX_FEATURES. Check the generated
signatures in [api.def](../tools/tensor/api.def). Numeric operations and
the DLPack bridge are built by default. For example, use
`NX_FEATURES=opencv bash "$tools/build.sh" images` with opencv4.pc.
A script argument following the new output directory authorizes a local
artifact by its basename and SHA-256. At launch set NEX_TENSOR_MODEL_DIR
to a directory containing the same files. For adapters reading artifacts,
provide OpenSSL headers and libcrypto using OPENSSL_INCLUDE and CRYPTO_LIB
when they are outside the compiler search path.

| Feature | Inputs and behavior |
| --- | --- |
| ort | ORT_LIB is an absolute library path supporting ONNX Runtime C API 20. CPU uses one intra-op and one inter-op thread. For Zhouyi use ZHOUYI=1, the vendor runtime and OPERATOR_PATH pointing to its operator directory with a trailing slash. |
| cuda | CUDA toolkit, cuBLAS and cuDNN development files. NVIDIA_ROOT accepts a CUDA prefix or an NVIDIA wheel directory with CUDA 12, cuBLAS 12 and cuDNN 9. Set NVCC_INCLUDE to the directory containing crt for split installations. For split CCCL headers add the directory containing nv/target to CPLUS_INCLUDE_PATH. |
| ort cuda | Select cuda or tensorrt. TensorRT uses the [ONNX Runtime execution provider](https://onnxruntime.ai/docs/execution-providers/TensorRT-ExecutionProvider.html). Supply the matching runtime and GPU libraries. Use a private NEX_TENSOR_TRT_CACHE for the driver and device environment. The adapter separates entries by model SHA-256, backend, device ID and ONNX Runtime version. |
| torch | TORCH_ROOT points at LibTorch. With Linux wheels match TORCH_ABI to the vendor C++ ABI. Load trusted read-only TorchScript modules. Use forward for one tensor or forward_many for 1–64 positional tensors and a tensor, flat tuple or tensor list of 1–64 contiguous outputs. Device -1 selects CPU. Register model constants as buffers to preserve device placement. A scripted CPU cast stays on CPU even after a CUDA load. |
| weights | Use load_weight with a pinned SafeTensors file and key. Dense little-endian tensors of the supported types are copied into owned CPU storage. |
| rknn | RKNN_INCLUDE and librknnrt, with a model compiled for the target SoC. The adapter supports one NHWC or NCHW input and one f32 output. npu_input allocates and syncs an unpadded, mapped RKNN buffer. The vendor inputs_set path can perform an internal copy. |
| opencv | JPEG in memory, HWC views with row pitch, color conversion, resize, padding, affine warp, histogram, statistics, Laplacian, blending, drawing, channel normalization to NCHW or NHWC, dense f32/f64 matmul and SVD. |
| ffmpeg | pkg-config for libavformat, libavcodec, libavutil and libswscale. Read a pinned file, drain delayed frames and return BGR plus presentation time in microseconds. open_nvdec requests CUDA. next_frame returns host BGR. open_video_tensor reads a dense encoded CPU u8 vector. open_rtsp uses an operator alias mapped to NEX_VIDEO_ALIAS on a private RTSP network over TCP. Set stream to -1 for automatic selection. video_timing returns stream index, raw PTS, packet DTS and time base numerator and denominator. The missing timestamp sentinel is INT64_MIN. rewind_video resets local sources and cancel_video requests terminal cancellation. Use next_cuda_rgb for device-resident output. |
| nvdec | Enables ffmpeg and cuda. Requires FFmpeg with CUDA hardware support and current_ctx, the CUDA driver, NVRTC and NV12 hardware frames. Use CUDA_DRIVER_DIR to select the driver library directory. |

### Native Windows

Use PowerShell with an x64 SDK, LLVM-MinGW and the CPU ONNX Runtime library.
The runtime directory contains `capi/onnxruntime.dll`, LICENSE and
ThirdPartyNotices.txt. No Python runtime or WSL is used to build the module.

```powershell
$env:NEX = "$env:NEX_SDK\bin\nex.exe"
$tools = "$env:NEX_SDK\share\nex\tools\tensor"
$env:NEX_TENSOR_MODEL_DIR = (Resolve-Path .\models).Path
$models = (Get-ChildItem "$env:NEX_TENSOR_MODEL_DIR\*.onnx").FullName
& "$tools\build.ps1" -Output .\app -LlvmBin $env:LLVM_MINGW_BIN -OrtDir $env:ORT_DIR -Models $models
```

Omit OrtDir and Models for the base provider. Omit LlvmBin to use a bundled
LLVM-MinGW toolchain with the SDK's Windows sysroot. The Windows script bundles the
chosen DLL and its notices.

For native NVDEC pass `-FfmpegDir $ff -CudaDir $env:CUDA_PATH`. Supply a
compact shared x64 MinGW build with include, lib, bin and LICENSE.txt.
The tested build enabled the H.264 parser, decoder and NVDEC acceleration,
RTSP and MOV demuxers, TCP, CUDA and swscale. The SDK pins avformat, avcodec,
avutil, swscale and optional swresample. Each DLL must fit the 64 MiB per-file
limit. Custom builds with additional dependencies must supply their closure.
CUDA 11.8 compiles the NV12 conversion kernel during the build. PTX and the
CUDA runtime travel with the module. The deployed application needs an NVIDIA
driver. It loads the module without NVRTC or changes to PATH.

For a loopback check, include `-OrtDir` and a model in `-Models` for the hash
operation. Copy [nvdec_smoke.nex](../tools/tensor/nvdec_smoke.nex) into
the generated project. Build it as nvdec_smoke.exe. In that directory run

```powershell
python "$tools\rtsp_fixture.py" .\test.h264 "$PWD\nvdec_smoke.exe" --nex-foreign foreign.json
```

The Python fixture supplies a local stream. The native executable checks
the GPU counters before each diagnostic download and prints 12 RGB hashes.
The Windows video profile includes streams, transfers and NVDEC. It omits
cuBLAS and cuDNN operations. CUDA inference, cuBLAS, cuDNN and TensorRT
were exercised in the Linux environment on the same GPU.

## Run a model

```sh
export NEX_TENSOR_MODEL_DIR="$PWD/models"
export ORT_LIB=/absolute/path/to/libonnxruntime.so
NX_FEATURES=ort bash "$tools/build.sh" inference "$NEX_TENSOR_MODEL_DIR/conv.onnx"
```

The following entry targets the dynamic graph generated by
[make_graph.py](../tools/tensor/make_graph.py). Create its directory and
graph before building the adapter. Graph generation is a separate test step.

```nex
module demo;
import "./tensor.nex" as t;

server fn main() -> unit !{ffi, io} {
  let session = unwrap(t::open_onnx("conv.onnx", "cpu", 0, 8));
  let x = unwrap(t::full_f32([8, 3, 640, 640], 1.0));
  let job = unwrap(t::infer_async(session, [x]));
  let outputs = unwrap(t::collect(job, 30000));
  let y = unwrap(t::output(outputs, 0));
  assert(unwrap(t::shape(y)) == [8, 4, 320, 320]);
  print(unwrap(t::sha256(y)));
}
```

Use backend for the configured execution provider and port_count, port_name,
port_shape and port_dtype to inspect the session. A leading -1 is a dynamic
batch. Use output_count to inspect returned results. A batch occupies
the leading tensor dimension and triggers one engine invocation. A symbolic axis can occur anywhere. Axes sharing a symbol must have
identical positive sizes. The leading dynamic dimension is capped by
max_batch. For derived output sizes, use `prepare_shaped(s, [x], [[2, 15]])`
with one shape per output. Contradictory profiles fail before execution.
When the actual size depends on data, provide the exact expected shape or
choose a model with known output sizes. Unknown outputs never trigger
unbounded allocations. See [dynamic_smoke.nex](../tools/tensor/dynamic_smoke.nex). The engine receives dense device-appropriate memory with
[ONNX I/O binding](https://onnxruntime.ai/docs/performance/tune-performance/iobinding.html).
A missing GPU, unsupported graph, or wrong memory type returns an error.
No automatic CPU fallback is enabled.

Use infer for fresh inputs and returned device tensors, or infer_async with
completed, collect and cancel. By default eight jobs run per module and another 32 may wait.
Requests beyond that limit fail before creating a thread. A collection timeout leaves the job live. Cancellation
requests cooperative termination. Close joins the worker before unloading.
For a hard deadline, run each job outside the main service with the
`nex-supervise` executable created by the provider build.

```sh
./nex-supervise --timeout-ms 30000 --restarts 1 --backoff-ms 250 -- ./worker --nex-foreign foreign.json
```

The timeout covers one entire child process, including initialization.
A timeout terminates its process group on POSIX or job object on Windows.
The parent waits for the child and reports each attempt on stderr.
Exit 124 means timeout, 125 means supervisor setup failed. Retries default
to zero. Enable them only for idempotent work. The worker retains the caller's OS permissions. The host must reconcile external writes after
an interrupted job.

prepare stores a session, its inputs and preallocated outputs. execute
reruns those same inputs. snapshot copies a completed output to an independent
CPU tensor. execute_with reuses the allocated output buffers with fresh input
addresses of compatible shape and type. A rejected binding keeps the old plan.
After a successful binding, execute repeats the newly selected inputs. The [benchmark](sdk-2.2-checks.md) measures only completed
execution. Use a new plan when output shapes change.

## Memory and ownership

Supported scalars are u8, i8, i32, i64, f16, f32 and f64. Vendor support
varies by operation. Shapes have 1–8 positive dimensions. narrow uses an
axis, starting element, count and positive step. Strides are in elements.
Slices retain storage after the original handle is closed. from_bytes
takes one owned copy. `as_bytes` exports an immutable dense CPU view and
`view_bytes` retains a slice without copying. A pinned owner keeps storage and
module code alive until the final consumer releases the range. The independent
[consumer](../tools/tensor/pin_probe.cpp) uses the append-only FFI v1
pin_bytes API. Call release(owner) exactly once. Device storage stays inside
the provider and uses DLPack internally. read requires contiguous CPU storage and returns at
most 1 MiB per call. Explicitly close long-lived resources with
`resource_close`. Keep host resources out of wire and browser values.

The C++ [DLPack](https://dmlc.github.io/dlpack/latest/c_api.html) bridge
exchanges DLManagedTensor owners. export_dl waits for producer completion.
import_dl consumes the owner and requires the actual allocation capacity.
Consumers must preserve the producer's lifetime, respect strides and treat
shared inputs as read-only. The bridge does not pass raw pointers through NEX.

upload and download move data explicitly. gemm calls cuBLAS for row-major
FP32 matrices and relu calls cuDNN for FP16/FP32. Streams 0–7 use CUDA
events to order dependent work. Pinned downloads retain the source until
completion. Synchronize with wait before timing completed work. metrics
returns live storage bytes, high water bytes, allocation count, explicit
host copy bytes, H2D bytes, D2H bytes, engine invocations and event waits.
This counts adapter operations, excluding vendor-internal transfers.
Set NEX_TENSOR_TIMING=1 before prepare to record the last completed
RunWithBinding and output synchronization in engine_ns(plan). This clock
excludes dispatch, rebinding and snapshot copies. Read it from a single
caller per plan for unambiguous correlation. The default leaves the inner
clock off. [overhead.nex](../tools/tensor/overhead.nex) compares both clocks
on one invocation for a small static Zhouyi fixture.

### Static TensorRT plans

Use the optional `tensorrt_graph` backend for fixed shapes with repeated
execution of one prepared plan. This asks [ONNX Runtime](https://onnxruntime.ai/docs/execution-providers/TensorRT-ExecutionProvider.html#trt_cuda_graph_enable)
to capture the engine as a CUDA Graph. Use a new session for another plan.
The plan owns fixed GPU input and output addresses. `execute` repeats
existing inputs. `execute_with` validates fresh tensors and copies them
device to device into the retained inputs. Regular `tensorrt` remains the
choice for changing shapes or binding new input addresses directly.
See [the replay test](../tools/tensor/trt_graph_smoke.nex).

### GPU video and metrics

Build with `NX_FEATURES="nvdec ort"`. Open a local video via open_nvdec
or a TCP source via `open_rtsp("TEST", -1, 10000, true)` with NEX_VIDEO_TEST
set in the service environment. `next_cuda_rgb(video, 640, 640, 0)`
converts an NV12 hardware frame to RGB FP32 in [0,1] on cuda:0. It uses
nearest-neighbor resizing, channels first and a batch of one. The
[CUDA kernel](../tools/tensor/nvdec.hpp) uses [NVRTC](https://docs.nvidia.com/cuda/nvrtc/index.html)
and retains the source image through an event on the chosen stream.
Use [video_gpu_smoke.nex](../tools/tensor/video_gpu_smoke.nex) with
[rtsp_fixture.py](../tools/tensor/rtsp_fixture.py) for an independent
loopback source. Pass an Annex B H.264 file with access unit delimiters
followed by the client executable and its arguments. No camera is required.

`telemetry()` returns 19 integers. All counts are per loaded module.
Set NEX_TENSOR_TIMING=1 before the first call to accumulate elapsed
nanoseconds. These are host-observed execution times including synchronization.
They do not represent device utilization.

| Indices | Meaning in order |
| --- | --- |
| 0–2 | Jobs queued, running and peak queued |
| 3–6 | Rejections, cancellation requests, collection timeouts, queue wait ns |
| 7–12 | CPU calls and ns, GPU calls and ns, NPU calls and ns |
| 13–17 | Live device bytes, peak bytes, idle bytes, reused blocks, decoded frames |
| 18 | Device-to-device bytes staged for TensorRT graph replay |

CUDA storage is reused only for the same device and exact allocation size.
The idle pool holds at most 64 blocks. `trim_gpu()` frees idle storage and
returns the number of bytes released. Set the cache byte limit to zero to
disable caching.

| Operator setting | Default |
| --- | ---: |
| NEX_TENSOR_WORKERS | 8 |
| NEX_TENSOR_QUEUE | 32 |
| NEX_TENSOR_GPU_CACHE_BYTES | 64 MiB |
| NEX_TENSOR_ELEMENTS | 16,777,216 per tensor |
| NEX_TENSOR_IO_BYTES | 128 MiB, combined for each ONNX run |
| NEX_TENSOR_ARTIFACT_BYTES | 512 MiB per model or video |
| NEX_TENSOR_POOL_BYTES | 768 MiB of tracked tensor storage |

Quotas are selected once per loaded module. The FFI catalogue limits
resource handles and reservations separately. Aliases may count toward
both reservations. Vendor workspaces, pools and model weights require
separate process and device budgets.

For a portable LibTorch check, generate a tiny TorchScript file once with
`python3 make_torch.py models` in a test environment with PyTorch. Use
`NX_FEATURES=torch` for torch_smoke.nex or `NX_FEATURES="cuda torch"` for
torch_cuda_smoke.nex. Set NEX_TENSOR_MODEL_DIR to the generated directory,
pass models/model.pt to build.sh, and compile the chosen entry next to
tensor.nex. The GPU example passes the result through cuDNN and checks the
final element after one explicit download. The standalone executable loads
the C++ libraries directly.

## Data transport

Use NX_FEATURES=valkey with HIREDIS_ROOT and HIREDIS_LICENSE, or
NX_FEATURES=http with a recent libcurl supporting AWS SigV4. These adapters
are optional, independent of any model backend. Payload is an owned binary
response. Use payload_size, bounded payload_read and payload_tensor for
a CPU view of a nonempty payload, or decode_payload with OpenCV.

* Valkey uses NEX_VALKEY_HOST, NEX_VALKEY_PORT, NEX_VALKEY_DB and optional
  NEX_VALKEY_USER and NEX_VALKEY_PASSWORD. Use a private endpoint or local
  secure tunnel. A four-connection pool uses a read-only script for an atomic
  maximum-length check. The server must allow EVAL_RO. A missing key and an
  empty value produce distinct results. A failed read on a pooled connection
  gets one reconnect within the original deadline. Writes are never retried implicitly. kv_set_tensor accepts up to 16 MiB.
* HTTP, S3 and Milvus use NEX_HTTP_BASE, NEX_S3_BASE and NEX_MILVUS_BASE.
  Endpoints must be operator-controlled. HTTPS is the default. For a private
  test endpoint enable only the relevant NEX_HTTP_ALLOW_HTTP, NEX_S3_ALLOW_HTTP
  or NEX_MILVUS_ALLOW_HTTP flag with value 1. Paths are relative. Redirects
  are disabled. Set timeouts in ms. For streaming GET, call http_open or
  s3_open, then stream_next with a maximum chunk of 524288 bytes until it
  returns empty. The background transfer blocks at 256 KiB or 64 pending
  chunks. stream_cancel wakes a blocked producer. Close the resource after
  success, cancellation or error. Treat partial data as uncommitted until EOF.
  Use the regular buffered request to inspect response headers or ranges.
* S3 takes a path-style bucket/key, NEX_S3_REGION, NEX_S3_ACCESS_KEY,
  NEX_S3_SECRET_KEY and optional NEX_S3_SESSION_TOKEN. Signing uses
  [libcurl SigV4](https://curl.se/libcurl/c/CURLOPT_AWS_SIGV4.html).
  Pass -1, -1 for no range. Check status and response_header before use.
* Milvus takes an operation such as entities/search and a UTF-8 JSON body
  for the v2 REST API. Configure NEX_MILVUS_TOKEN when needed. Confirm
  collection readiness and visibility before searching. The client preserves
  the original response bytes. The application controls schema and retry policy.
  Reconcile ambiguous writes before retrying. For collections with an int64
  primary key id and float vector field vector, milvus_upsert writes one row.
  milvus_search returns a Hits resource. Read hit_ids and hit_distances in
  ranking order. Integer keys never pass through floating point.

See [JetStream](dependency-clients.md) and [transactional SQL](stdlib-application.md)
for the separate queue and database interfaces.
