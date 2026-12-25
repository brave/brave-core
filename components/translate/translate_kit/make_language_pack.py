#!/usr/bin/env python3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Makes a language pack for brave_translate_kit.

Downloads Firefox Translations models (ONNX int8, MODELS_REPO at
MODELS_REVISION) and converts each to TFLite: every ONNX node maps to one TF
op, int8 weights are dequantized, and the TFLite converter quantizes them
again (int8 weights, float math).

usage: make_language_pack.py <pack dir> [<direction>...]
Needs tensorflow, onnx and numpy (Python 3.12).
"""

import pathlib
import sys
import urllib.request

import numpy as np
import onnx
import tensorflow as tf
from onnx import numpy_helper

MODELS_REPO = "marcosremar2/firefox-translations-ucast-onnx"
MODELS_REVISION = "b09aac4d42436afb3fa71c537ca97cb3e3235a28"
# en-ru: Firefox desktop uses a model that is not on HF. Put its ONNX export
# in <pack>/en-ru/onnx/ (see README.md) and pass en-ru.
DIRECTIONS = ["ru-en"]


class Float:
    """Output of DynamicQuantizeLinear: the float input, not quantized."""

    def __init__(self, x):
        self.x = x


def const(v):
    return isinstance(v, np.ndarray)


def to_tf(v):
    if isinstance(v, Float):
        return v.x
    if const(v) and v.dtype == np.int64:
        v = v.astype(np.int32)  # TFLite: int32 stands for int64.
    return tf.convert_to_tensor(v) if const(v) else v


def run_node(op, ins, a):
    x = (
        to_tf(ins[0])
        if ins and op not in ("Constant", "MatMulInteger", "DequantizeLinear")
        else None
    )
    if op == "Constant":
        return numpy_helper.to_array(a["value"])
    if op == "DynamicQuantizeLinear":
        return Float(x), np.asarray(1, np.float32), np.asarray(0, np.uint8)
    if op == "MatMulInteger":
        # The Mul that follows applies the scales.
        x, w, _, w_zero = ins
        assert isinstance(x, Float) and const(w)
        w_zero = 0 if w_zero is None else w_zero
        return tf.matmul(x.x, w.astype(np.float32) - np.float32(w_zero))
    if op == "DequantizeLinear":  # The embeddings: uint8 rows.
        x, scale, zero = ins
        return (tf.cast(to_tf(x), tf.float32) - float(zero)) * float(scale)
    if op == "Cast":
        to = {1: tf.float32, 6: tf.int32, 7: tf.int32, 9: tf.bool}[a["to"]]
        return x if x.dtype == to else tf.cast(x, to)
    if op in ("Add", "Sub", "Mul", "Div", "Pow"):
        y = to_tf(ins[1])
        y = y if y.dtype == x.dtype else tf.cast(y, x.dtype)
        if op == "Pow" and const(ins[1]) and float(ins[1]) == 2:
            return tf.square(x)
        if op == "Div" and x.dtype == tf.int32:
            return tf.math.floordiv(x, y)
        return {
            "Add": tf.add,
            "Sub": tf.subtract,
            "Mul": tf.multiply,
            "Div": tf.divide,
            "Pow": tf.pow,
        }[op](x, y)
    if op in ("Sqrt", "Relu", "Sigmoid", "Sin", "Cos"):
        return {
            "Sqrt": tf.sqrt,
            "Relu": tf.nn.relu,
            "Sigmoid": tf.sigmoid,
            "Sin": tf.sin,
            "Cos": tf.cos,
        }[op](x)
    if op == "Softmax":
        return tf.nn.softmax(x, axis=a.get("axis", -1))
    if op == "MatMul":
        return tf.matmul(x, to_tf(ins[1]))
    if op == "Shape":
        return tf.shape(x, out_type=tf.int32)
    if op == "Gather":
        return tf.gather(x, to_tf(ins[1]), axis=a.get("axis", 0))
    if op == "Concat":
        return tf.concat([to_tf(i) for i in ins], axis=a["axis"])
    if op == "Unsqueeze":
        for axis in sorted(int(i) for i in ins[1]):
            x = tf.expand_dims(x, axis)
        return x
    if op == "Squeeze":
        return tf.squeeze(x, [int(i) for i in ins[1]])
    if op == "Reshape":
        shape = ins[1]
        if const(shape) and (shape == 0).any():  # 0 copies the input dim.
            dims = tf.shape(x)
            shape = tf.stack(
                [dims[i] if d == 0 else int(d) for i, d in enumerate(shape)]
            )
        return tf.reshape(x, to_tf(shape))
    if op == "Transpose":
        return tf.transpose(x, a["perm"])
    if op in ("ReduceMean", "ReduceSum"):
        axes = a.get("axes")
        axes = [int(i) for i in ins[1]] if axes is None else list(axes)
        fn = tf.reduce_mean if op == "ReduceMean" else tf.reduce_sum
        return fn(x, axis=axes, keepdims=bool(a.get("keepdims", 1)))
    if op == "Range":
        return tf.range(*[to_tf(i) for i in ins])
    raise NotImplementedError(op)


def run_graph(graph, feeds, outputs, runs=lambda index: True):
    """Runs the nodes for which `runs(index)` holds; returns `outputs`."""
    env = {t.name: numpy_helper.to_array(t) for t in graph.initializer}
    env[""] = None
    env.update(feeds)
    for index, node in enumerate(graph.node):
        if not runs(index):
            continue
        a = {i.name: onnx.helper.get_attribute_value(i) for i in node.attribute}
        out = run_node(node.op_type, [env[i] for i in node.input], a)
        for name, value in zip(
            node.output, out if isinstance(out, tuple) else (out,)
        ):
            env[name] = value
    return [env[o] for o in outputs]


def step_invariant(graph, sources):
    """The nodes that only depend on `sources` and constants, the nodes that
    compute constants, and what of the former the other nodes read."""
    known = set(sources)
    constant = {t.name for t in graph.initializer} | {""}
    nodes = set()
    constant_nodes = set()
    for index, node in enumerate(graph.node):
        inputs = set(node.input)
        if inputs <= constant:  # Constant, or computed from constants.
            constant_nodes.add(index)
            constant.update(node.output)
        elif inputs <= known | constant:
            nodes.add(index)
            known.update(node.output)
    boundary = []
    for index, node in enumerate(graph.node):
        if index not in nodes:
            boundary += [
                i
                for i in node.input
                if i in known and i not in constant and i not in boundary
            ]
    return nodes, constant_nodes, boundary


def dims(value_info):
    return [d.dim_value or None for d in value_info.type.tensor_type.shape.dim]


def spec(value_info, name=None):
    shape = dims(value_info)
    if value_info.name.startswith("past_key_values."):
        # One step of state: the SSRU cell, or the position. The decoder reads
        # the sum of the position steps, so one step works.
        shape[2] = 1
    dtype = (
        tf.float32 if value_info.type.tensor_type.elem_type == 1 else tf.int32
    )
    return tf.TensorSpec(shape, dtype, name or value_info.name)


def write_tflite(function, path):
    converter = tf.lite.TFLiteConverter.from_concrete_functions(
        [function.get_concrete_function()], function
    )
    converter.optimizations = [tf.lite.Optimize.DEFAULT]
    path.write_bytes(converter.convert())
    print("wrote", path)


def convert_encoder(onnx_path, out_path):
    graph = onnx.load(onnx_path).graph
    inputs = list(graph.input)
    # brave_translate_kit.cc relies on this order.
    assert [i.name for i in inputs] == ["input_ids", "attention_mask"]
    assert [o.name for o in graph.output] == ["last_hidden_state"]

    @tf.function(input_signature=[spec(i) for i in inputs], autograph=False)
    def encoder(*args):
        feeds = {i.name: a for i, a in zip(inputs, args)}
        return [
            to_tf(v) for v in run_graph(graph, feeds, ["last_hidden_state"])
        ]

    write_tflite(encoder, out_path)


def convert_decoder(onnx_path, out_dir):
    """Writes decoder_init.tflite, which computes what does not change
    between steps (e.g. the cross-attention keys and values) once per
    sentence, and decoder.tflite, one step.

    decoder_init: source mask, source states -> step-invariant tensors.
    decoder: token, the step-invariant tensors, layer states, position ->
    logits, layer states, position, alignment.
    """
    graph = onnx.load(onnx_path).graph
    inputs = {i.name: i for i in graph.input}
    sources = ["encoder_attention_mask", "encoder_hidden_states"]
    states = [n for n in inputs if n.startswith("past_key_values.")]
    outputs = [o.name for o in graph.output]
    # brave_translate_kit.cc relies on this order.
    assert list(inputs) == ["input_ids", *sources, *states, "use_cache_branch"]
    assert outputs == [
        "logits",
        *[s.replace("past_key_values", "present") for s in states],
    ]
    # The alignment: the last layer's attention over the source, head 0,
    # which Marian trains for that (guided alignment).
    alignment = [n.output[0] for n in graph.node if n.op_type == "Softmax"][-1]

    nodes, constant_nodes, boundary = step_invariant(graph, sources)
    constants = {}  # Step-invariant but constant, filled when tracing.

    @tf.function(
        input_signature=[spec(inputs[n]) for n in sources], autograph=False
    )
    def init(*args):
        values = run_graph(
            graph,
            dict(zip(sources, args)),
            boundary,
            lambda index: index in nodes | constant_nodes,
        )
        out = []
        for name, value in zip(boundary, values):
            if const(value):
                constants[name] = value
            else:
                out.append(to_tf(value))
        return out

    write_tflite(init, out_dir / "decoder_init.tflite")
    passed = [n for n in boundary if n not in constants]
    traced = init.get_concrete_function().structured_outputs
    names = ["input_ids", *passed, *states]
    signature = [
        spec(inputs["input_ids"]),
        *[
            tf.TensorSpec(t.shape, t.dtype, f"init_{i}")
            for i, t in enumerate(traced)
        ],
        *[spec(inputs[n]) for n in states],
    ]

    @tf.function(input_signature=signature, autograph=False)
    def decoder(*args):
        feeds = {
            "use_cache_branch": np.array([True]),
            **constants,
            **dict(zip(names, args)),
        }
        values = [
            to_tf(v)
            for v in run_graph(
                graph,
                feeds,
                outputs + [alignment],
                lambda index: index not in nodes,
            )
        ]
        # [1, heads, 1, source] -> [1, source]
        return values[:-1] + [values[-1][0, 0]]

    write_tflite(decoder, out_dir / "decoder.tflite")


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    pack = pathlib.Path(sys.argv[1])
    for direction in sys.argv[2:] or DIRECTIONS:
        src = pack / direction / "onnx"
        src.mkdir(parents=True, exist_ok=True)
        for name in (
            "encoder_model.int8.onnx",
            "decoder_model_merged.int8.onnx",
            "source.spm",
            "target.spm",
        ):
            if (src / name).exists():  # From an interrupted run.
                continue
            url = (
                f"https://huggingface.co/{MODELS_REPO}/resolve/"
                f"{MODELS_REVISION}/{direction}/{name}"
            )
            with urllib.request.urlopen(url, timeout=600) as response:
                data = response.read()
            (src / name).write_bytes(data)
        out = pack / direction
        convert_encoder(src / "encoder_model.int8.onnx", out / "encoder.tflite")
        convert_decoder(src / "decoder_model_merged.int8.onnx", out)
        for name in ("source.spm", "target.spm"):
            (src / name).replace(out / name)
        for f in src.iterdir():
            f.unlink()
        src.rmdir()


if __name__ == "__main__":
    main()
