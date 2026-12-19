"""Offline model preparation. The deployed tensor provider does not import Python."""
import argparse
import collections
import hashlib
import json
import math
from pathlib import Path
import sys
import tempfile


def require(condition, why):
    if not condition:
        raise ValueError(why)


def fingerprint(path):
    with path.open("rb") as f:
        value = hashlib.sha256()
        for part in iter(lambda: f.read(1024 * 1024), b""):
            value.update(part)
        return value.hexdigest()


def onnx_graph(path):
    import onnx
    from onnx import external_data_helper as external
    graph = onnx.load(path, load_external_data=False)
    require(all(not external.uses_external_data(t) for t in graph.graph.initializer),
            "supply a self-contained ONNX model")
    onnx.checker.check_model(graph)
    return graph


def torch_graph(path):
    import torch
    return torch.jit.load(str(path), map_location="cpu").eval()


def weights(path):
    if path.suffix == ".safetensors":
        from safetensors.numpy import load_file
        return load_file(str(path))
    require(path.suffix == ".pth", "use .safetensors or a .pth state dictionary")
    import torch
    data = torch.load(str(path), map_location="cpu", weights_only=True)
    if isinstance(data, dict) and isinstance(data.get("state_dict"), dict):
        data = data["state_dict"]
    require(isinstance(data, dict) and all(isinstance(k, str) and torch.is_tensor(v)
                                        for k, v in data.items()), "expected tensor state dictionary")
    return {k: v.detach().numpy() for k, v in data.items()}


def inspect(path):
    result = {"sha256": fingerprint(path), "bytes": path.stat().st_size}
    if path.suffix == ".onnx":
        import onnx
        model = onnx_graph(path)
        def port(item):
            t = item.type.tensor_type
            return {"name": item.name, "dtype": onnx.TensorProto.DataType.Name(t.elem_type),
                    "shape": [d.dim_value if d.HasField("dim_value") else d.dim_param or None
                              for d in t.shape.dim] if t.HasField("shape") else None}
        initial = {x.name for x in model.graph.initializer}
        result.update(format="onnx", inputs=[port(x) for x in model.graph.input if x.name not in initial],
                      outputs=[port(x) for x in model.graph.output],
                      opsets={x.domain or "ai.onnx": x.version for x in model.opset_import},
                      operations=dict(collections.Counter(x.op_type for x in model.graph.node)))
    elif path.suffix in (".pt", ".torchscript"):
        graph = torch_graph(path).inlined_graph
        def port(item):
            return {"name": item.debugName(), "type": str(item.type())}
        result.update(format="torchscript", inputs=[port(x) for x in list(graph.inputs())[1:]],
                      outputs=[port(x) for x in graph.outputs()],
                      operations=dict(collections.Counter(n.kind() for n in graph.nodes())))
    else:
        result.update(format="weights", tensors={k: {"shape": list(v.shape), "dtype": str(v.dtype)}
                                                  for k, v in weights(path).items()})
    return result


def named_arrays(path):
    import numpy as np
    with np.load(path, allow_pickle=False) as data:
        require(data.files and len(set(data.files)) == len(data.files), "expected distinct tensor names")
        values = {n: data[n] for n in data.files}
    for v in values.values():
        require(v.dtype.name in {"uint8","int8","int32","int64","float16","float32","float64"}
                and 1 <= v.ndim <= 8 and v.size and np.isfinite(v).all(),
                "expected nonempty finite SDK tensor")
    return values


def bind_weights(path, config, root):
    import onnx
    from onnx import helper, numpy_helper, TensorProto
    data = weights(path)
    if config.get("architecture") == "linear":
        require(set(config) == {"architecture"} and set(data) in ({"weight"}, {"weight", "bias"}),
                "linear expects weight and optional bias only")
        matrix = data["weight"]
        require(matrix.ndim == 2 and matrix.dtype.name == "float32", "expected f32 [out,in] weight")
        n, m = matrix.shape
        if "bias" in data:
            require(data["bias"].shape == (n,) and data["bias"].dtype == matrix.dtype,
                    "bias does not match weight")
        names = ["weight"] + (["bias"] if "bias" in data else [])
        node = helper.make_node("Gemm", ["x", *names], ["y"], transB=1)
        shape = lambda name, width: helper.make_tensor_value_info(name, TensorProto.FLOAT, ["batch", width])
        graph = helper.make_graph([node], "linear", [shape("x", m)], [shape("y", n)],
                                  [numpy_helper.from_array(data[k], k) for k in names])
        return helper.make_model(graph, opset_imports=[helper.make_opsetid("", 17)], ir_version=9)
    require(set(config) in ({"template"}, {"template","mapping"}), "weights require an ONNX template or architecture linear")
    model = onnx_graph(root / config["template"])
    params = {t.name: t for t in model.graph.initializer}
    mapping = config.get("mapping", {k:k for k in data})
    require(mapping and set(mapping) == set(data) and len(set(mapping.values())) == len(data),
            "map each checkpoint tensor to a distinct initializer")
    for name, dest in mapping.items():
        require(dest in params, "unknown initializer " + dest)
        incoming = numpy_helper.from_array(data[name], dest)
        current = params[dest]
        require(current.data_type == incoming.data_type and current.dims == incoming.dims,
                "incompatible initializer " + dest)
        current.CopyFrom(incoming)
    return model


def prepare(path, config, root, dest):
    import onnx
    require(dest is not None and dest.suffix == ".onnx" and not dest.exists(), "choose a new .onnx output")
    if path.suffix == ".onnx":
        require(not config, "ONNX input takes no conversion settings")
        model = onnx_graph(path)
    elif path.suffix in (".pt", ".torchscript"):
        import torch
        require("inputs" in config and set(config) <= {"inputs","outputs","opset"},
                "TorchScript export requires inputs NPZ in argument order")
        arrays = named_arrays(root / config["inputs"])
        with tempfile.TemporaryDirectory() as tmp, torch.inference_mode():
            target = Path(tmp)/"converted.onnx"
            args = tuple(torch.from_numpy(x) for x in arrays.values())
            module = torch_graph(path)
            values = flat_outputs(module(*args))
            outputs = config.get("outputs", ["out"+str(i) for i in range(len(values))])
            require(len(outputs)==len(values) and all(isinstance(k,str) and k for k in outputs)
                    and len(set(outputs))==len(outputs), "supply a unique name for each output")
            torch.onnx.export(module, args, str(target), input_names=list(arrays),
                              output_names=outputs, opset_version=config.get("opset",17), dynamo=False)
            model = onnx_graph(target)
    else:
        model = bind_weights(path, config, root)
    onnx.checker.check_model(model)
    payload = model.SerializeToString()
    with dest.open("xb") as out:
        out.write(payload)
    return {"source_sha256":fingerprint(path), "artifact":str(dest), **inspect(dest)}


def flat_outputs(result):
    import torch
    values = result if isinstance(result, (tuple,list)) else [result]
    require(1 <= len(values) <= 64 and all(torch.is_tensor(x) for x in values),
            "expected a tensor or a flat tuple/list of tensors")
    return values


def execute_onnx(path, data):
    import onnxruntime as ort
    onnx_graph(path)
    session = ort.InferenceSession(str(path), providers=["CPUExecutionProvider"])
    require(set(data)=={p.name for p in session.get_inputs()}, "input names differ from graph")
    return dict(zip([p.name for p in session.get_outputs()],session.run(None,data),strict=True))


def verify(path, config, root):
    import numpy as np
    require({"inputs","reference"} <= set(config) <= {"inputs","reference","atol","rtol"},
            "verify requires inputs and reference")
    atol,rtol = config.get("atol",1e-6),config.get("rtol",1e-5)
    require(all(type(v) in (int,float) and math.isfinite(v) and v>=0 for v in [atol,rtol]),
            "expected finite nonnegative tolerances")
    inputs = root/config["inputs"]
    data = named_arrays(inputs)
    expected = root/config["reference"]
    actual = execute_onnx(path,data)
    require(actual and fingerprint(expected)!=fingerprint(path), "use an independent reference")
    if expected.suffix == ".npz":
        reference = named_arrays(expected)
    elif expected.suffix == ".onnx":
        reference = execute_onnx(expected,data)
    elif expected.suffix in (".pt",".torchscript"):
        import torch
        with torch.inference_mode():
            values=flat_outputs(torch_graph(expected)(*(torch.from_numpy(v) for v in data.values())))
            reference=dict(zip(actual,(v.cpu().numpy() for v in values),strict=True))
    else:
        raise ValueError("reference must be NPZ, ONNX or TorchScript")
    require(actual.keys()==reference.keys(),"output names or counts differ")
    results = []
    for name,y in actual.items():
        x = reference[name]
        require(x.shape==y.shape and x.dtype==y.dtype and x.size and np.isfinite(y).all()
                and np.isfinite(x).all(), "shape, dtype or finiteness differs: "+name)
        if y.dtype.kind in "iu":
            ok = np.array_equal(y,x)
            error = int(np.abs(y.astype(object)-x.astype(object)).max()) if not ok else 0
        else:
            delta = np.abs(y.astype(np.float64)-x.astype(np.float64))
            error = float(delta.max())
            ok = np.all(delta <= atol+rtol*np.abs(x.astype(np.float64)))
        results.append({"name":name,"shape":list(y.shape),"dtype":str(y.dtype),
                        "max_abs":error,"ok":bool(ok)})
    return {"ok":all(item["ok"] for item in results),"outputs":results,"atol":atol,"rtol":rtol,
            "backend":"onnxruntime-cpu","inputs_sha256":fingerprint(inputs),
            "reference_sha256":fingerprint(expected),"sha256":fingerprint(path)}


def main():
    parser=argparse.ArgumentParser(prog="nex model")
    parser.add_argument("action",choices=["inspect","import","verify"])
    parser.add_argument("file",type=Path)
    parser.add_argument("--manifest",type=Path)
    parser.add_argument("--output",type=Path)
    parser.add_argument("--json",action="store_true")
    a=parser.parse_args()
    report={"schema":"nex.model-tools/1","action":a.action,"ok":True}
    try:
        require(a.output is None or a.action=="import","--output is for import")
        require(a.manifest is None or a.action!="inspect","inspect takes no manifest")
        config=json.loads(a.manifest.read_bytes()) if a.manifest else {}
        require(isinstance(config,dict),"expected manifest object")
        root=a.manifest.resolve().parent if a.manifest else Path.cwd()
        if a.action=="inspect": report.update(inspect(a.file))
        elif a.action=="import": report.update(prepare(a.file,config,root,a.output))
        else: report.update(verify(a.file,config,root))
        payload=json.dumps(report,ensure_ascii=False,indent=2,allow_nan=False)
    except Exception as exc:
        payload=json.dumps({"schema":"nex.model-tools/1","ok":False,"code":"E_MODEL",
                            "action":a.action,"message":str(exc)[:1200]},ensure_ascii=False)
        report["ok"]=False
    print(payload)
    return 0 if report["ok"] else 1


if __name__=="__main__":
    sys.exit(main())
