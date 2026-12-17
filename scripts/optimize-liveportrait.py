# /// script
# requires-python = ">=3.11"
# dependencies = ["onnx>=1.16", "numpy"]
# ///
"""Rewrite LivePortrait's two slow models so CoreML runs them whole.

    uv run scripts/optimize-liveportrait.py [models folder]

The appearance volume (32 channels x 16 depth slices x 64 x 64) goes through
3-D convolutions and a trilinear warp. ONNX Runtime's CoreML provider has
neither, so most of the time went to the CPU. Both can be written with 2-D
operations and the same weights:

  3-D convolution   depth slices become the batch, each slice with its
                    neighbours stacked as extra channels: one 2-D convolution
  trilinear warp    the slices are laid out as tiles of one image: two 2-D
                    samples (the slice before and after), blended

Reads face_edit_liveportrait_{generator,feature_extractor}.onnx and writes
..._fast.onnx next to them; FaceEdit uses those when they are there.
"""

import sys
from pathlib import Path

import numpy as np
import onnx
from onnx import TensorProto, helper, numpy_helper

D, S = 16, 64  # depth slices, width and height of the volume
TILES_X, TILES_Y = 3, 6  # the D + 2 slices (one empty at each end) as tiles
TILE = S + 2  # with an empty border, as samples outside the volume are 0


class Graph:
    """Nodes and weights of the new model; every method returns the name of its result."""

    def __init__(self, dtype):
        self.nodes, self.init, self.dtype, self.n = [], [], dtype, 0

    def op(self, kind, *inputs, out=None, **attrs):
        self.n += 1
        out = out or f"fast_{self.n}_{kind}"
        self.nodes.append(helper.make_node(kind, [i if isinstance(i, str) else self.const(i) for i in inputs], [out], name=out, **attrs))
        return out

    def const(self, value):
        self.n += 1
        name = f"fast_{self.n}_const"
        value = np.asarray(value)
        self.init.append(numpy_helper.from_array(value.copy(), name))
        return name

    def reshape(self, x, *shape):
        return self.op("Reshape", x, np.array(shape, np.int64))

    def slice(self, x, start, end, axis):
        return self.op("Slice", x, *(np.array([v], np.int64) for v in (start, end, axis)))

    def transpose(self, x, *perm):
        return self.op("Transpose", x, perm=list(perm))

    def floor(self, x):
        """Of values >= 0. The CoreML provider has no Floor, casts it has."""
        return self.op("Cast", self.op("Cast", x, to=TensorProto.INT32), to=TensorProto.FLOAT)

    def conv3d(self, x, shape, w, b):
        """x: [D, C, H, W] (batch 1, depth first), shape: (C, H, W), w: [O, C, K, K, K]."""
        k = w.shape[2]
        if k > 1:
            pad = self.const(np.zeros((k // 2, *shape), self.dtype))
            padded = self.op("Concat", pad, x, pad, axis=0)
            x = self.op("Concat", *(self.slice(padded, i, i + D, 0) for i in range(k)), axis=1)
        w2 = w.transpose(0, 2, 1, 3, 4).reshape(w.shape[0], -1, *w.shape[3:])
        return self.op("Conv", x, w2.astype(self.dtype), b.astype(self.dtype), kernel_shape=[k, k], pads=[k // 2] * 4)

    def tiles(self, x, channels):
        """[D, C, S, S] -> [1, C, TILES_Y * TILE, TILES_X * TILE]."""
        x = self.op("Pad", x, np.array([0, 0, 1, 1, 0, 0, 1, 1], np.int64), np.array(0, self.dtype), mode="constant")
        empty = self.const(np.zeros((1, channels, TILE, TILE), self.dtype))
        x = self.op("Concat", empty, x, empty, axis=0)
        rows = []
        for r in range(TILES_Y):
            row = [self.slice(x, i, i + 1, 0) for i in range(r * TILES_X, (r + 1) * TILES_X)]
            rows.append(self.op("Concat", *row, axis=3))
        return self.op("Concat", *rows, axis=2)

    def warp(self, tiles, batch, grid):
        """Trilinear sampling (zeros outside, align_corners = 0). grid: 3 x [batch, D * S, S], -1..1 -> [batch, C, D * S, S]."""
        f = np.float32
        x, y, z = (
            self.op("Clip", self.op("Add", self.op("Mul", g, f(n / 2)), f(n / 2 - 0.5)), f(-1), f(hi))
            for g, n, hi in zip(grid, (S, S, D), (S, S, D - 0.001))
        )
        z = self.op("Add", z, f(1))  # the empty slice in front
        z0 = self.floor(z)
        t = self.op("Sub", z, z0)
        samples = []
        for first in (z0, self.op("Add", z0, f(1))):
            row = self.floor(self.op("Mul", self.op("Add", first, f(0.5)), f(1 / TILES_X)))
            col = self.op("Sub", first, self.op("Mul", row, f(TILES_X)))
            uv = []
            for pos, tile, count in ((x, col, TILES_X), (y, row, TILES_Y)):
                # pixel (tile * TILE + 1 + pos) as -1..1
                p = self.op("Add", self.op("Mul", tile, f(2 / count)), self.op("Mul", pos, f(2 / (count * TILE))))
                uv.append(self.op("Unsqueeze", self.op("Add", p, f(3 / (count * TILE) - 1)), np.array([3], np.int64)))
            samples.append(self.op("GridSample", tiles, self.op("Concat", *uv, axis=3), mode="bilinear", padding_mode="zeros", align_corners=0))
        t = self.op("Unsqueeze", t, np.array([1], np.int64))
        if self.dtype != f:
            t = self.op("Cast", t, to=TensorProto.FLOAT16)
        return self.op("Add", samples[0], self.op("Mul", self.op("Sub", samples[1], samples[0]), t))


def load(path):
    model = onnx.load(str(path))
    weights = {i.name: numpy_helper.to_array(i) for i in model.graph.initializer}
    return model, weights


def save(model, graph, kept, weights, path):
    """The kept nodes of the original after the new ones, in one model."""
    used = {i for n in kept for i in n.input}
    init = [numpy_helper.from_array(v, k) for k, v in weights.items() if k in used]
    g = helper.make_graph(graph.nodes + kept, "liveportrait-fast", model.graph.input, model.graph.output, graph.init + init)
    new = helper.make_model(g, opset_imports=[helper.make_opsetid("", 16)], ir_version=8)
    onnx.checker.check_model(new)
    onnx.save(new, str(path))
    print(f"{path.name}: {len(model.graph.node)} -> {len(g.node)} nodes")


def generator(src, dst):
    model, weights = load(src)
    nodes = list(model.graph.node)
    half = np.float16
    g = Graph(half)
    convs = [n for n in nodes if n.op_type == "Conv" and weights[n.input[1]].ndim == 5]
    w3 = iter([(weights[n.input[1]], weights[n.input[2]]) for n in convs])
    assert len(convs) == 13, "not the expected generator"
    K = 22  # 21 keypoints + background

    volume = g.op("Cast", "feature_volume", to=TensorProto.FLOAT16)
    slices = g.transpose(g.reshape(volume, 32, D, S, S), 1, 0, 2, 3)

    # where each keypoint moves the volume: the identity grid, shifted
    axes = [(2 * np.arange(n, dtype=np.float32) / (n - 1) - 1) for n in (S, S, D)]
    zz, yy, xx = np.meshgrid(axes[2], axes[1], axes[0], indexing="ij")
    identity = [v.reshape(1, D * S, S).astype(np.float32) for v in (xx, yy, zz)]
    shift = g.op("Sub", "target", "source")  # [1, 21, 3]
    shift = g.op("Concat", np.zeros((1, 1, 3), np.float32), shift, axis=1)
    moved = [g.op("Add", identity[a], g.reshape(g.slice(shift, a, a + 1, 2), K, 1, 1)) for a in range(3)]

    small = g.op("Relu", g.conv3d(slices, (32, S, S), *next(w3)))
    tiled = g.op("Concat", *[g.tiles(small, 4)] * K, axis=0)
    deformed = g.warp(tiled, K, moved)  # [K, 4, D * S, S]

    # gaussians around the keypoints: source - target
    def heat(points):
        total = None
        for a in range(3):
            p = g.reshape(g.slice(points, a, a + 1, 2), K - 1, 1, 1)
            d = g.op("Sub", identity[a], p)
            d = g.op("Mul", d, d)
            total = d if total is None else g.op("Add", total, d)
        return g.op("Exp", g.op("Mul", total, np.float32(-0.5 / 0.01)))

    heatmap = g.op("Sub", heat("source"), heat("target"))
    heatmap = g.op("Cast", g.op("Concat", np.zeros((1, D * S, S), np.float32), heatmap, axis=0), to=TensorProto.FLOAT16)
    features = g.op("Concat", g.reshape(heatmap, K, 1, D * S, S), deformed, axis=1)
    x = g.transpose(g.reshape(features, K * 5, D, S, S), 1, 0, 2, 3)

    # hourglass
    skips, size, channels = [x], S, K * 5
    for _ in range(5):
        w, b = next(w3)
        x = g.op("Relu", g.conv3d(x, (channels, size, size), w, b))
        x = g.op("AveragePool", x, kernel_shape=[2, 2], strides=[2, 2], pads=[0] * 4)
        channels, size = w.shape[0], size // 2
        skips.append(x)
    skips.pop()
    for _ in range(5):
        x = g.op("Resize", x, "", np.array([1, 1, 2, 2], np.float32), mode="nearest", coordinate_transformation_mode="asymmetric",
                 nearest_mode="floor")  # fmt: skip
        size *= 2
        w, b = next(w3)
        x = g.op("Relu", g.conv3d(x, (w.shape[1], size, size), w, b))
        x = g.op("Concat", x, skips.pop(), axis=1)
    w, b = next(w3)
    x = g.op("Relu", g.conv3d(x, (142, S, S), w, b))
    mask = g.op("Softmax", g.conv3d(x, (142, S, S), *next(w3)), axis=1)  # [D, K, S, S]

    # the dense motion: shifted grids weighted by the mask = identity + weighted shifts
    weight = g.reshape(g.transpose(g.op("Cast", mask, to=TensorProto.FLOAT), 1, 0, 2, 3), K, D * S, S)
    dense = []
    for a in range(3):
        s = g.op("Mul", weight, moved[a])
        dense.append(g.op("ReduceSum", s, np.array([0], np.int64), keepdims=1))
    warped = g.warp(g.tiles(slices, 32), 1, dense)  # [1, 32, D * S, S]

    # back into the original: occlusion map and decoder
    flat = next(n for n in nodes if n.op_type == "Reshape" and n.output[0].endswith("Reshape_13_output_0"))
    g.op("Reshape", g.transpose(x, 1, 0, 2, 3), np.array([1, 142 * D, S, S], np.int64), out=flat.output[0])
    flat2 = next(n for n in nodes if n.op_type == "Reshape" and n.output[0] == "/model/Reshape_2_output_0")
    g.op("Reshape", warped, np.array([1, 32 * D, S, S], np.int64), out=flat2.output[0])
    start = nodes.index(flat)
    kept = [n for n in nodes[start + 1 : start + 3]] + nodes[nodes.index(flat2) + 1 :]
    assert [n.op_type for n in kept[:2]] == ["Conv", "Sigmoid"], "not the expected generator"
    save(model, g, kept, weights, dst)


def feature_extractor(src, dst):
    """3-D batch norm and convolutions: the same on [D, 32, S, S]."""
    model, weights = load(src)
    nodes = list(model.graph.node)
    g = Graph(np.float32)
    cut = next(i for i, n in enumerate(nodes) if n.op_type == "Reshape")
    head, body = nodes[:cut], nodes[cut + 1 :]
    g.nodes = [n for n in head if n.op_type != "Constant"]
    names = {nodes[cut].output[0]: g.transpose(g.reshape(nodes[cut].input[0], 32, D, S, S), 1, 0, 2, 3)}
    for n in body:
        x = names[n.input[0]]
        if n.op_type == "Conv":
            out = g.conv3d(x, (32, S, S), weights[n.input[1]], weights[n.input[2]])
        elif n.op_type == "BatchNormalization":
            eps = next(a.f for a in n.attribute if a.name == "epsilon")
            out = g.op("BatchNormalization", x, *(weights[i] for i in n.input[1:]), epsilon=eps)
        elif n.op_type == "Relu":
            out = g.op("Relu", x)
        elif n.op_type == "Add":
            out = g.op("Add", x, names[n.input[1]])
        else:
            raise SystemExit(f"unexpected {n.op_type} in the feature extractor")
        names[n.output[0]] = out
    last = model.graph.output[0].name
    g.op("Reshape", g.transpose(names[last], 1, 0, 2, 3), np.array([1, 32, D, S, S], np.int64), out=last)
    g.init += [numpy_helper.from_array(weights[i], i) for n in head for i in n.input if i in weights]
    save(model, g, [], weights, dst)


if __name__ == "__main__":
    folder = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).parent.parent / "data/models")
    out = Path(sys.argv[2]) if len(sys.argv) > 2 else folder
    for name, rewrite in (("generator", generator), ("feature_extractor", feature_extractor)):
        file = f"face_edit_liveportrait_{name}"
        rewrite(folder / f"{file}.onnx", out / f"{file}_fast.onnx")
