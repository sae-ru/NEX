# Preparing models for SDK 2.3

Use a separate offline preparation environment for trusted local files.
Set `NEX_PYTHON` to an absolute Python 3.10+ executable in a virtual
environment. Install `numpy`, `onnx` and `onnxruntime` there. Add
`safetensors` for weight files and `torch` for TorchScript or state
dictionaries. The compiler runs the model helper in isolated mode. The
native service only needs its [tensor module and vendor libraries](tensor.md).

## Inspect and import

```sh
nex model inspect network.onnx --json
nex model inspect trained.safetensors --json
nex model import trained.safetensors --manifest mapping.json --output network.onnx --json
nex model verify network.onnx --manifest compare.json --json
```

Inspect reports a SHA-256, graph inputs, outputs and operations or a table
of named weights. Paths in a manifest are relative to that manifest. An
import writes a new file and refuses to overwrite an existing one.

For a single fully connected f32 layer with a [out,in] weight and optional
[out] bias, use `{"architecture":"linear"}`. This builds a Gemm graph with
input `x`, output `y` and a dynamic batch. The state keys are `weight` and
`bias`. A .pth checkpoint must be readable with weights_only and contain a
state dictionary, optionally under state_dict.

For larger architectures, supply a reviewed, self-contained ONNX template.

```json
{"template":"network-template.onnx","mapping":{"layer.weight":"W","layer.bias":"B"}}
```

Each file tensor must match one distinct initializer with the same dtype
and dimensions. Without mapping, names must already match. Unmapped template
initializers keep their existing values. A weight file alone cannot determine
an arbitrary network architecture, preprocessing or output interpretation.

For a trusted TorchScript .pt or .torchscript file, provide an NPZ of sample
inputs in positional order, for example
`{"inputs":"batch.npz","outputs":["scores","boxes"],"opset":17}`. Export
uses the TorchScript exporter. Operators and dynamic shapes depend on that
exporter. Check the resulting ports. Existing self-contained .onnx files can
also be validated and copied with import. A valid ONNX file still needs a
runtime that implements its operators and supports its shapes.

## Compare outputs

```json
{"inputs":"batch.npz","reference":"original.pt","atol":0.000001,"rtol":0.00001}
```

NPZ input names match ONNX input ports. The reference may be an independent
TorchScript model, another ONNX graph, or an NPZ of expected outputs keyed
by port. TorchScript tuples and lists are compared in output order. All
outputs must have matching names, dtype and shape. Integer equality is
exact. Finite floating outputs allow absolute error up to
`atol + rtol * abs(reference)`. A mismatch returns a nonzero status.
Run separate fixtures for each required shape and for representative data.
This comparison uses ONNX Runtime CPU. Confirm the native execution provider
and performance separately on the deployment target.

## Native application

With `NX_FEATURES=weights`, pass the SafeTensors file to
`tools/tensor/build.sh` and use `load_weight(alias, key)` to load a
named tensor into CPU memory. This validates the artifact digest and tensor
range table on each call. Use the ONNX template path when an entire model
needs many weights. Supported dense tensor types are u8, i8, i32, i64, f16,
f32 and f64. The weight header limit is 16 MiB. The requested tensor must
have positive dimensions and rank 1–8.

With `NX_FEATURES=torch`, use `forward_many(session, inputs)`, then
`output_count` and `output`. Close the output set and individual tensors.
The module accepts 1–64 positional tensors and a tensor or flat list or
tuple of 1–64 contiguous tensors on the input device. Single-tensor
`forward` still works. See [the runnable example](../tools/tensor/multi_smoke.nex).
These optional native adapters use the POSIX build script.
