"""Test-only, deterministic dynamic-batch ONNX workload. No project files or weights."""
from pathlib import Path
import sys
import onnx
from onnx import TensorProto, helper as h

def graph(path, batch, side, width, large=False):
    source = h.make_tensor_value_info("input", TensorProto.FLOAT, [batch, 3, side, side])
    result = h.make_tensor_value_info("output", TensorProto.FLOAT, [batch, 4, side//2, side//2])
    nodes, weights = [], []
    inputs = 3
    src = "input"
    if large:
        # A genuine 64 MiB FP32 initializer. Gather one neutral bias without
        # changing any outputs or requiring a large external data file.
        weights.append(h.make_tensor("bias", TensorProto.FLOAT, [1 << 24],
                                     bytes(1 << 26), raw=True))
        weights.append(h.make_tensor("zero", TensorProto.INT64, [], [0]))
        nodes.append(h.make_node("Gather", ["bias", "zero"], ["offset"]))
        nodes.append(h.make_node("Add", [src, "offset"], ["adjusted"]))
        src = "adjusted"
    for i, channels in enumerate([width, width, 4]):
        name, dst = f"w{i}", f"y{i}"
        values = [((j*13 + 3*i) % 11 - 4) / 64 for j in range(9 * inputs * channels)]
        weights.append(h.make_tensor(name, TensorProto.FLOAT, [channels, inputs, 3, 3], values))
        stride = 2 if i == 0 else 1
        nodes.append(h.make_node("Conv", [src, name], [dst], pads=[1,1,1,1],
                                 kernel_shape=[3,3], strides=[stride, stride]))
        src = f"relu{i}" if i < 2 else "output"
        nodes.append(h.make_node("Relu", [dst], [src]))
        inputs = channels
    model = h.make_model(h.make_graph(nodes, "nex_test", [source], [result], weights),
                         opset_imports=[h.make_opsetid("", 17)], ir_version=8)
    onnx.checker.check_model(model)
    onnx.save(model, path)

def dense(path, batch=8, width=512, fp16=False):
    # Fixed rank-two input also exercises accelerators without dynamic shapes.
    x = h.make_tensor_value_info("x", TensorProto.FLOAT, [batch, width])
    y = h.make_tensor_value_info("y", TensorProto.FLOAT, [batch, width])
    weights = h.make_tensor("w", TensorProto.FLOAT16 if fp16 else TensorProto.FLOAT, [width, width],
                            [((i * 7 + i // width) % 23 - 10) / width
                             for i in range(width * width)])
    nodes = []
    name = "x"
    if fp16:
        nodes.append(h.make_node("Cast", ["x"], ["half"], to=TensorProto.FLOAT16))
        name = "half"
    for i in range(4):
        out = "y" if i == 3 and not fp16 else f"r{i}"
        nodes.append(h.make_node("MatMul", [name, "w"], [f"v{i}"]))
        nodes.append(h.make_node("Relu", [f"v{i}"], [out]))
        name = out
    if fp16:
        nodes.append(h.make_node("Cast", [name], ["y"], to=TensorProto.FLOAT))
    model = h.make_model(h.make_graph(nodes, "dense", [x], [y], [weights]),
                         opset_imports=[h.make_opsetid("", 17)], ir_version=8)
    onnx.checker.check_model(model)
    onnx.save(model, path)


def pointwise(path, batch=8, width=16384):
    shape = [batch, width]
    x = h.make_tensor_value_info("x", TensorProto.FLOAT, shape)
    y = h.make_tensor_value_info("y", TensorProto.FLOAT, shape)
    k = h.make_tensor("scales", TensorProto.FLOAT, shape,
                      [(i % 16 + 1) / 16 for i in range(batch * width)])
    nodes = [h.make_node("Mul", ["x", "scales"], ["a"]),
             h.make_node("Mul", ["a", "a"], ["b"]),
             h.make_node("Add", ["a", "b"], ["y"])]
    model = h.make_model(h.make_graph(nodes, "pointwise", [x], [y], [k]),
                         opset_imports=[h.make_opsetid("", 17)], ir_version=8)
    onnx.checker.check_model(model)
    onnx.save(model, path)


def dynamic(path, derived):
    inp = h.make_tensor_value_info("x", TensorProto.FLOAT, ["batch", "rows", "cols"])
    out = h.make_tensor_value_info("y", TensorProto.FLOAT,
                                   ["batch", "area"] if derived else ["batch", "cols", "rows"])
    node = h.make_node("Flatten", ["x"], ["y"], axis=1) if derived else h.make_node(
        "Transpose", ["x"], ["y"], perm=[0, 2, 1])
    model = h.make_model(h.make_graph([node], "dynamic", [inp], [out]),
                         opset_imports=[h.make_opsetid("", 17)], ir_version=8)
    onnx.checker.check_model(model)
    onnx.save(model, path)


if __name__ == "__main__":
    dest = Path(sys.argv[1])
    dest.mkdir(exist_ok=True)
    graph(dest / "conv.onnx", "batch", 640, 16)
    graph(dest / "fixed.onnx", 8, 640, 16)
    graph(dest / "small.onnx", "batch", 128, 16)
    dynamic(dest / "dynamic.onnx", False)
    dynamic(dest / "flatten.onnx", True)
    graph(dest / "frame.onnx", 1, 640, 16)
    if "--dense" in sys.argv[2:]:
        dense(dest / "matrix.onnx")
        dense(dest / "half.onnx", fp16=True)
        pointwise(dest / "pointwise.onnx")
    if "--static-small" in sys.argv[2:]:
        graph(dest / "static-small.onnx", 1, 128, 16)
    if "--large" in sys.argv[2:]:
        graph(dest / "large.onnx", "batch", 640, 16, large=True)
