#!/usr/bin/env python3
"""Join two compatible ONNX models before session creation (requires onnx)."""
import argparse
import hashlib
import json
from pathlib import Path

from prepare_session import read_spec


def port(value):
    import onnx
    tensor = value.type.tensor_type
    types = {onnx.TensorProto.FLOAT: "f32", onnx.TensorProto.INT32: "i32",
             onnx.TensorProto.INT8: "i8", onnx.TensorProto.UINT8: "u8"}
    shape = [dim.dim_value for dim in tensor.shape.dim]
    if not shape or min(shape) < 1 or tensor.elem_type not in types:
        raise ValueError("expected a static, supported tensor port")
    return dict(name=value.name, dtype=types[tensor.elem_type], shape=shape)


def compose(first, second, output):
    import onnx
    models = [onnx.load(p, load_external_data=False) for p in (first, second)]
    for item in models:
        onnx.checker.check_model(item)
        if any(t.data_location == onnx.TensorProto.EXTERNAL for t in item.graph.initializer):
            raise ValueError("use self-contained ONNX artifacts")
    left, right = models
    if len(left.graph.output) != 1 or len(right.graph.input) != 1:
        raise ValueError("expected exactly one connecting tensor")
    src, dst = port(left.graph.output[0]), port(right.graph.input[0])
    if (src['dtype'], src['shape']) != (dst['dtype'], dst['shape']):
        raise ValueError("intermediate tensor types or dimensions differ")
    merged = onnx.compose.merge_models(left, right, [(src['name'], dst['name'])],
                                       prefix1="first_", prefix2="second_")
    onnx.checker.check_model(merged)
    # Only the external ports cross the application's FFI boundary.
    blob = merged.SerializeToString()
    spec = dict(schema="nex.model-artifact/1", id="chain", precision="vendor",
                sha256=hashlib.sha256(blob).hexdigest(),
                inputs=list(map(port, merged.graph.input)),
                outputs=list(map(port, merged.graph.output)))
    output.mkdir(parents=True, exist_ok=False)
    (output / 'model.onnx').write_bytes(blob)
    (output / 'spec.json').write_text(json.dumps(spec, indent=2))
    read_spec(output / 'spec.json', output / 'model.onnx')
    return spec


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("first", type=Path)
    cli.add_argument("second", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    print(json.dumps(compose(args.first, args.second, args.output)))
