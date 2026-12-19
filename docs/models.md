# Named model contract

For SDK 2.3 see [model import, inspection and verification](model-tools.md).
For SDK 2.2 and newer use the [native tensor provider](tensor.md) for larger models, bounded dynamic batches,
device memory, DLPack and asynchronous work. Query `model.tensor_provider`.
The existing `model.session_provider` below keeps its host-byte limits and independent-frame semantics.

Toolchain0.122 provides `std/model.nex`, an ordinary language0.20 library for
validated named tensor/model requests, explicit precision and provider dispatch.
Query `nex describe --field model --json` before use. It changes no language
syntax, canonical format, effect/realm semantics or migration requirement.

```nex
module model_input;
import "std/model.nex" as m;

fn main()->unit !{io} {
  let input:m::Tensor=unwrap(m::from_exact_i32("X",[3,2],[-2,-1,0,1,2,3]));
  assert(unwrap(m::to_exact_i32(input))==[-2,-1,0,1,2,3]);
  print(encode_base64(input.data));
}
```

`Port(name,dtype,shape)` defines an ordered input/output. `Tensor` adds immutable
row-major `bytes`. Dtypes are F32, U8, I8 and I32; numeric words use little-endian
encoding. F32 bytes must encode finite IEEE754 binary32 values, including
subnormals and signed zero. NaN/infinity are rejected. This does not narrow NEX
f64 or specify a vendor kernel's internal arithmetic. The exact-integer helpers
accept only integers in[-16777216,16777216]; use explicit raw bytes for other
finite binary32 values. `is_sha256` validates lowercase64-hex syntax; it does
not calculate a digest.

`Model(id,sha256,precision,inputs,outputs)` binds the artifact digest, complete
port metadata and precision policy. IDs/port names are bounded Unicode strings
without NUL. Each direction needs1..16 unique ordered ports, rank1..4 with
positive dimensions and at most262144 elements per port. Combined input/output
storage is capped at786432 bytes, within the normal typed-FFI copy budget.
`validate_model`, `tensor` and `validate_request` return recoverable errors for
invalid metadata/data; every provider independently validates its native input.

`Precision::MatchCPU()` requests a separately attributed CPU comparison;
`Precision::Vendor()` selects vendor arithmetic without that extra inference.
A provider must implement or reject the policy. CPU reference work is not
fallback and its cost must be reported separately. No built-in inference engine
is supplied by this library, including for explicit CPU requests.

## Select a provider

Import `std/compute.nex` for `Kind`, `Selection` and `Fallback`.
`Device(kind,id,provider,version,provenance,models)` advertises complete supported
model bindings. A server Context holds checked devices and an ordinary
`server fn(Request,Device)->result<Response> !{ffi}` callback. Create it with
`context`, create a request with `request`, then call `execute` from a server
function declaring ffi. Context is non-wire and grants no host permission.
It is not an owned model/device resource. Existing opaque callable forwarding
and passive resource-free capture rules still apply; invocation needs server/ffi.

An explicit device ID never switches to another accelerator. Dispatch checks
version/correlation, exact model digest/ports/precision, complete selected
device and output tensor validity. Provider responses cannot invent fallback.
`Fallback::CPU()` handles only unavailable/unsupported placement and invokes the
declared CPU provider. The final response reports its actual CPU device, flag
and reason. Invalid input/output, precision mismatch, runtime failures, traps,
cancellation and host limits remain errors. A model/device descriptor alone
does not prove physical execution.

## Reusable model sessions

Run `nex describe --field model.session_provider --json` to discover installed
adapters. A generated NEX application calls a native module through typed FFI.
It opens the selected runtime on the first request and reuses the session and
host buffers for subsequent requests in the same process. A mutex serializes
calls per loaded module. Failed engine runs discard the session. Preparation
validates the manifest and compiler signature without executing the model.

| Backend | Artifact and native dependencies |
| --- | --- |
| `onnx-cpu` | `.onnx` and a local ONNX Runtime shared library |
| `onnx-cuda` | `.onnx` and [ONNX Runtime with CUDA EP](https://onnxruntime.ai/docs/execution-providers/CUDA-ExecutionProvider.html) and compatible provider libraries |
| `onnx-zhouyi` | `.onnx`, the CIX Linux ARM64 runtime and the vendor's `OPERATOR_PATH` |
| `rknn` | A [compiled Rockchip model](https://github.com/airockchip/rknn-toolkit2) for the target SoC, `librknnrt.so`, `--include` pointing to the directory containing `rknn_api.h` and `--license` pointing to the corresponding notice |
| `torch-cpu`, `torch-cuda` | A TorchScript `.pt` or [AOTInductor package](https://docs.pytorch.org/docs/main/torch.compiler_aot_inductor.html) `.pt2` matching the target. Pass a LibTorch prefix containing `include` and `lib` as `--runtime`, plus its `--license` if outside the prefix |

Use Python 3.10+ and a C++20 compiler at preparation time on Linux or macOS.
NPU preparation targets Linux ARM64. Replace the two paths below and start
in a writable directory outside an existing project.

```sh
export SDK=/absolute/path/to/sdk
export ORT=/absolute/path/to/libonnxruntime.so
export NEX_RESOURCE_DIR="$SDK/share/nex"
tools="$NEX_RESOURCE_DIR/tools/models"
python3 "$tools/make_fixtures.py" --output fixtures
case_dir=fixtures/two-outputs
python3 "$tools/prepare_session.py" --sdk "$SDK" --backend onnx-cpu \
  --runtime "$ORT" --model "$case_dir/model.onnx" --spec "$case_dir/spec.json" \
  --example "$case_dir/example.json" --output inference
cd inference
NEX_MODEL_TRACE_FILE="$PWD/session.jsonl" "$SDK/bin/nex" run --foreign host.json --profile release --quiet
```

The example compares the output bytes twice and prints `PASS`. Expect two
trace records with `cold` set to true and false respectively. The optional
trace records the backend, model digest and host time around the engine call.
It excludes opening, input validation, FFI marshalling and response construction.
Without `--example` the generated entry prints the definition only. Call
`infer(inputs)` for ordered, named `m::Tensor` values or `infer_bytes(values)`
for already validated dense ports in the exact declared order. The latter
still checks counts, byte lengths and finite f32 values.

Use the fixture's `spec.json` as a template. Replace the ID, artifact SHA-256
and ordered port declarations. Each direction has 1–16 ports with static
ranks 1–4 and at most 262,144 elements per port. The combined input and output
limit is 786,432 bytes. Supported elements are little-endian f32, i32, u8 and
i8. The model file limit is 64 MiB. For RKNN the helper in
`session/inspect_rknn.cpp` reports native names, layout and quantization on
the device. Integer buffers use the device's quantized values. F32 ports
request runtime conversion. For PyTorch the application defines the names and
the model consumes positional tensors. GPU ordinal defaults to zero and can
be changed with `--device`. A missing requested provider fails the call.
The ONNX accelerator adapters disable CPU execution-provider fallback.

Use trusted artifacts and runtimes only. This path loads native code in the
application process. The bundle pins the model and module. The runtime path
is external and its preparation-time hash is informational. Hardware, drivers
and dependencies remain host requirements. Requests cross the boundary in
host memory. Cancellation is polled while waiting for the session and around
synchronous execution. A blocked vendor call cannot be interrupted by this
adapter. Keep the isolated worker below for process isolation. This API covers
inference, with training, dynamic shapes and device-resident interchange left
for future work.

## Prepare an external ONNX provider

Check the actual source template and foreign signature against your installed
compiler before supplying a native runtime or model:

```sh
python3 /path/to/sdk/share/nex/tools/models/prepare.py --sdk /path/to/sdk --check-sdk
```

This mode checks the compiler's source-FFI capabilities, parses/checks the real
provider template with vendored model/compute libraries, and queries its actual
foreign signature in a temporary project. It works on any SDK host and does not
build a native worker, load an inference runtime or execute a device. The result
reports the checked language, compiler/library/source hashes and signature hash.
Normal preparation still targets Linux ARM64. The template checker also prevents
an old fixed list of language versions from rejecting a compatible newer SDK.

The installed `tools/models/prepare.py` generates a pinned project/catalogue
from a separate self-contained model, its SHA256/port spec and an installed ONNX
Runtime C API20. Current native preparation targets Linux ARM64. The operator
supplies runtime, compatible headers and optional Zhouyi operator directory;
these installed dependencies remain outside the bundle's immutable pin.

```sh
python3 /path/to/sdk/share/nex/tools/models/prepare.py \
  --sdk /path/to/sdk --model /path/model.onnx --spec /path/spec.json \
  --ort-library /absolute/libonnxruntime.so --include /path/headers \
  --output /new/model-project
cd /new/model-project
/path/to/sdk/bin/nex run --foreign ./host.json --json
```

The generated project vendors both standard source libraries and binds its
prepared native module, worker, model, normalized spec and notices by manifest.
Preparation checks signatures/source/catalogue without initializing a device.
Without `--example`, main prints metadata and exported `run` accepts validated
tensor input. Add `--example` to check known data; Zhouyi is opt-in via
`--enable-zhouyi --operator-path /absolute/operators`.

The current compatible0.120 CIX experiment ran two small F32 graphs on Zhouyi;
a two-input MatMul graph was refused when CPU EP fallback was disabled. These
[recorded receipts](evidence/named-models-0.121-development.json) retain their
exact earlier source/compiler scope. They do not validate every graph or the
new0.122 installed SDK. The matching library/delivery gates are recorded in
STATUS.md. Other formats, dynamic/scalar shapes, larger artifacts, owned device
buffers/session handles, persistent workers and task/async integration remain
pending.

Keep source, `nex.json`, ordered specs, model provenance and preparation recipes
in Git. Retain exact pinned model/bundle artifacts and dependency versions for
replay/deployment. Source replay does not package the installed driver/runtime.

<a id="compare-inference-with-c"></a>
### Compare inference with C++

For single-input, single-output sessions, `prepare_session.py --batch`
adds `infer_batch_bytes(frames: list<bytes>) -> result<list<bytes>>`.
One call processes 1–16 independent frames in order with the existing
session. The aggregate input and output limit is 786,432 bytes. Each
frame still invokes the native engine. The adapter polls between frames.
A failed call returns no partial list. Earlier frames may already have
executed, so use independent inputs. Single-call port validation stays
unchanged.

The optional `--benchmark DIR` builds a standalone NEX driver and a direct
C++20 driver. Supply two distinct raw inputs named `x0` and `x1` that
produce different outputs. Run in a fresh output directory. The C++ driver
writes the reference outputs `y0` and `y1`. Both drivers use the same
model, backend, host buffers and engine implementation. The NEX driver
also measures the typed FFI call. The timer excludes warmup and result
comparison. The runner rejects failed processes and mismatched output
bytes. Use deterministic models.

```sh
tools="$SDK/share/nex/tools/models"
python3 "$tools/make_fixtures.py" --output models
mkdir inputs
python3 - <<'PY'
from pathlib import Path
import struct
for k in range(2):
    Path(f'inputs/x{k}').write_bytes(struct.pack('<6f', k-2, -1, 0, 1, 2, 3))
PY
python3 "$tools/prepare_session.py" --sdk "$SDK" --backend onnx-cuda \
  --runtime "$ORT" --model models/mul3x2/model.onnx \
  --spec models/mul3x2/spec.json --benchmark inputs --output trial
(cd trial && python3 "$tools/bench_session.py" results.json)
```

For longer measurements set `--blocks 8` on **prepare_session.py**. Both
binaries will do the original 32 warmup frames followed by 8 × 320 timed
frames in the same session. The default is one block. The runner reads the
block count from `preparation.json`. Keep the receipt with the binaries and
compare runs with identical settings.

On Linux or WSL, use `bench_session.py results.json --rounds 48 --cpu 2`
to run both programs on an available logical processor. Omit `--cpu` to
use normal scheduling. The runner alternates which program starts first.
`by_order` gives median paired ratios by launch order, `relative_mad` is
the median absolute deviation of launch medians divided by their median.
The interval resamples whole pairs of launches. Longer runs improve the
observation of steady operation but cannot guarantee stable GPU clocks.
Run `python3 "$tools/bench_session.py" --summary results.json` to recompute
statistics offline from saved samples. The report stays unchanged.
`block_medians` shows corresponding 320-frame intervals across launches.
Use it to spot a change in latency after warmup. A block is part of a
launch and does not count as an independent sample in the interval.

All timings include the host interface. The direct C++ driver validates
its input before the timed loop and its output after each timing. NEX
must validate the ports inside the FFI call as well.

For eight-frame timing add `--batch` to both Python commands that prepare
and run the trial, and choose a new output directory. Report the amortized
time separately from single-call latency. For a larger workload run
`bench_vision.py` in an empty directory with PyTorch and ONNX installed.
Use either generated model, its matching `.json` and the generated inputs.
Keep the artifact identical across the two executables. For RKNN use a
device-specific artifact and matching raw input layout. See the
[hardware measurements](nex-2.0.md#accelerator-comparison).

## Two ONNX stages and video

Use the installed SDK paths from the CPU example above, starting in an empty
directory. Install the Python package `onnx` for preparation. FFmpeg must support
FFV1, raw video and grayf32le. The fixture contains 32 alternating 64×64 frames.
The first stage computes mean intensity, the second generates three candidates.
The NEX entry checks both surviving indices after NMS on every frame.

```sh
python3 "$tools/video_fixture.py" film
python3 "$tools/chain_onnx.py" film/mean.onnx film/scores.onnx chain
python3 "$tools/prepare_session.py" --sdk "$SDK" --backend onnx-cpu \
  --runtime "$ORT" --model chain/model.onnx --spec chain/spec.json --output video
cp film/frames.mkv video/
pin=$(python3 -c 'import json; print(json.load(open("video/preparation.json"))["manifest_sha256"])')
sed "s/@PIN@/$pin/g" "$tools/video.nex.in" > video/main.nex
cd video
NEX_PROCESS_TOOL_FFMPEG="$(command -v ffmpeg)" NEX_MODEL_TRACE_FILE="$PWD/trace.jsonl" \
  "$SDK/bin/nex" run --foreign host.json --profile release --quiet
```

The three lines are decode time in ns, inference including first use and NMS
in ns, and the frame count (32). This example buffers the decoded clip.
Composition requires self-contained models with compatible opsets, one
connecting output/input and matching static shapes and element types.
The intermediate tensor stays inside a single ONNX Runtime graph.
The application still supplies host inputs and receives host outputs.
This does not establish device-to-device zero-copy execution.
