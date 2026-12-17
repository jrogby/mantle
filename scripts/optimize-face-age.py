# /// script
# requires-python = ">=3.11"
# dependencies = ["onnx>=1.16", "numpy"]
# ///
"""Rewrite the FRAN face ageing model so it runs about ten times faster.

    uv run scripts/optimize-face-age.py [models folder] [size ...]

The exported model runs its U-Net nine times, on overlapping 512 px windows of
the 1024 px face, and averages them. The network itself takes any size, so one
pass over the whole face does. It learned faces about 1024 px wide: 768 still
looks the same, 512 and less get doubled lips and blotchy skin. Besides that: half precision, and reflection
padding (which CoreML lacks) written as slices, so CoreML runs the whole model.

Reads face_age_fran.onnx, writes face_age_fran_<size>.onnx next to it.
"""

import sys
from pathlib import Path

import numpy as np
import onnx
from onnx import TensorProto, helper, numpy_helper


def resize(image, size):
    """Bilinear, pixel centres aligned."""
    at = np.clip((np.arange(size) + 0.5) * image.shape[0] / size - 0.5, 0, image.shape[0] - 1)
    low = np.minimum(at.astype(int), image.shape[0] - 2)
    part = at - low
    rows = image[low] * (1 - part)[:, None] + image[low + 1] * part[:, None]
    return rows[:, low] * (1 - part) + rows[:, low + 1] * part


def rewrite(src, dst, size):
    model = onnx.load(str(src))
    nodes = list(model.graph.node)
    weights = {i.name: numpy_helper.to_array(i) for i in model.graph.initializer}
    start = next(i for i, n in enumerate(nodes) if n.op_type == "Conv")
    end = next(i for i, n in enumerate(nodes) if n.op_type == "Conv" and weights[n.input[1]].shape == (3, 64, 1, 1))

    new, init = [], {}

    def const(value, name):
        init[name] = numpy_helper.from_array(np.asarray(value), name)
        return name

    def ints(*values):
        return const(np.array(values, np.int64), "ints_" + "_".join(map(str, values)).replace("-", "m"))

    def op(kind, inputs, out, **attrs):
        new.append(helper.make_node(kind, inputs, [out], name=out, **attrs))
        return out

    def reflect(x, before, after, axis, out):
        """One pixel (or two, after) mirrored at the borders of an axis."""
        parts = [op("Slice", [x, ints(k), ints(k + 1), ints(axis)], f"{out}_{axis}_b{k}") for k in range(before, 0, -1)] + [x]
        parts += [op("Slice", [x, ints(-k - 1), ints(-k), ints(axis)], f"{out}_{axis}_a{k}") for k in range(1, after + 1)]
        return op("Concat", parts, f"{out}_{axis}", axis=axis)

    half = {"to": TensorProto.FLOAT16}
    op("Cast", ["target"], "image", **half)
    op("Cast", ["direction"], "ages", **half)
    planes = []
    for k in range(2):
        age = op("Reshape", [op("Slice", ["ages", ints(k), ints(k + 1), ints(0)], f"age_{k}"), ints(1, 1, 1, 1)], f"age_{k}_4d")
        ones = const(np.ones((1, 1, size, size), np.float16), "ones")
        planes.append(op("Mul", [ones, age], f"age_{k}_plane"))
    names = {nodes[start].input[0]: op("Concat", ["image", *planes], "input_5", axis=1)}
    for n in nodes[start : end + 1]:
        inputs = []
        for i in n.input:
            if n.op_type != "Pad" and i in weights:
                w = weights[i]
                const(w.astype(np.float16) if w.dtype == np.float32 else w, i)
            inputs.append(names.get(i, i))
        if n.op_type == "Pad":
            p = weights[n.input[1]].tolist()
            x = reflect(inputs[0], p[2], p[6], 2, n.output[0])
            names[n.output[0]] = reflect(x, p[3], p[7], 3, n.output[0])
            continue
        c = helper.make_node(n.op_type, inputs, list(n.output), name=n.output[0])
        c.attribute.extend(a for a in n.attribute if a.name != "auto_pad")
        new.append(c)
    # the change fades out towards the border of the crop, as in the original
    mask = const(resize(weights["mask"][0, 0], size)[None, None].astype(np.float16), "mask")
    change = op("Mul", [nodes[end].output[0], mask], "change")
    total = op("Cast", [op("Add", ["image", change], "sum")], "sum_32", to=TensorProto.FLOAT)
    op("Clip", [total, const(np.float32(0), "zero"), const(np.float32(1), "one")], "output")

    def image(name):
        return helper.make_tensor_value_info(name, TensorProto.FLOAT, [1, 3, size, size])

    ages = helper.make_tensor_value_info("direction", TensorProto.FLOAT, [2])
    graph = helper.make_graph(new, "fran", [image("target"), ages], [image("output")], list(init.values()))
    out = helper.make_model(graph, opset_imports=[helper.make_opsetid("", 18)], ir_version=8)
    onnx.checker.check_model(out)
    onnx.save(out, str(dst))
    print(f"{dst.name}: {len(nodes)} -> {len(new)} nodes, 1 pass instead of 9")


if __name__ == "__main__":
    folder = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).parent.parent / "data/models")
    for size in [int(a) for a in sys.argv[2:]] or [768, 1024]:
        rewrite(folder / "face_age_fran.onnx", folder / f"face_age_fran_{size}.onnx", size)
