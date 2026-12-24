#!/usr/bin/env python3
"""Converts one of Photon's AI models from ONNX to Core ML (.mlpackage, fp16).

Run by cmake/CoreMLModels.cmake for iOS builds (venv from
scripts/coreml-requirements.txt). The Neural Engine computes in fp16, whose
range ends at 65504; the RawNIND denoise models reach ~1e9 in their last
layers. --fp16-rescale divides each convolution's output by a power of two,
folded into its weights and bias and into the next convolution's input
weights. That is exact because every other layer of these models (LeakyReLU,
max pooling, concatenation, pixel shuffle) commutes with a positive
per-channel scale, which is checked numerically for each of them. The output
scale is stored in the metadata (photon.outputScale) and applied by the app
(src/engine/CoreMLModel.mm).

fp16 rounding still adds up over the denoise models' ~20 layers (7e-3 for
RawNIND Bayer). --fp32-tail keeps the smallest tail of the network in fp32
(Core ML runs it on the GPU, the rest on the Neural Engine) that brings the
error under the tolerance: the last 1, 2, 3, 4, 6, 8, 12, 16 or all
convolutions, measured with Core ML on macOS.

Fatal checks: the rescaled fp32 model reproduces the original; no rescaled
activation passes 1/32 of fp16's range on the calibration tile; on macOS,
Core ML's prediction matches the fp32 model within 5e-3 (the app's
on-device tolerance, AiDenoiser.cpp).

usage: coreml-convert.py model.onnx out.mlpackage --channels C
       [--sizes 512,256] [--fp16-rescale] [--fp32-tail]
"""
import argparse
import gc
import math
import sys

import coremltools as ct
import numpy as np
import onnx
import torch
from onnx2torch import convert
from torch import fx, nn

FP16_MAX = 65504.0
TARGET = 1024.0  # rescaled activations stay under this on the calibration tile
TOLERANCE = 5e-3


def calibration(channels, size):
    """AiDenoiser.cpp's check tile: a smooth scene with signal-dependent noise."""
    rng = np.random.default_rng(12345)
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    scene = 0.05 + 0.25 * (0.5 + 0.5 * np.sin(x * 0.0176) * np.cos(y * 0.0137))
    gains = [0.6, 1.0, 1.0, 0.45] if channels == 4 else [0.8, 1.0, 0.7][:channels]
    planes = []
    for c in range(channels):
        v = scene * gains[c % len(gains)]
        noise = rng.uniform(-0.5, 0.5, v.shape) * 2.0 * np.sqrt(v * 0.002 + 1e-5)
        planes.append(v + noise)
    return np.stack(planes)[None].astype(np.float32)


class FirstOutput(nn.Module):
    """The app reads the first output only (ISNet and U2-Net add side outputs)."""

    def __init__(self, model):
        super().__init__()
        self.model = model

    def forward(self, x):
        y = self.model(x)
        return y[0] if isinstance(y, (tuple, list)) else y


class Recorder(fx.Interpreter):
    """Runs the graph and keeps every node's value."""

    def __init__(self, gm):
        super().__init__(gm)
        self.values = {}

    def run_node(self, n):
        value = super().run_node(n)
        self.values[n] = value
        return value


def first(value):
    return value[0] if isinstance(value, (tuple, list)) else value


def relative_error(out, ref):
    return float((out - ref).abs().sum() / ref.abs().sum().clamp_min(1e-30))


def flat_nodes(args):
    out = []
    for a in args:
        if isinstance(a, fx.Node):
            out.append(a)
        elif isinstance(a, (tuple, list)):
            out.extend(flat_nodes(a))
        elif isinstance(a, dict):
            out.extend(flat_nodes(list(a.values())))
    return out


def broadcast(scale, like):
    return scale.view(1, -1, *([1] * (like.dim() - 2)))


def rescale(gm, x):
    """Folds a power-of-two divisor per convolution into the weights; returns
    the output scale. Raises when a layer does not commute with the scales."""
    modules = dict(gm.named_modules())
    recorder = Recorder(gm)
    with torch.no_grad():
        recorder.run(x)
    values = recorder.values
    calls = {}
    for n in gm.graph.nodes:
        if n.op == "call_module":
            calls[n.target] = calls.get(n.target, 0) + 1
    scale = {}  # node -> per-channel divisor of the rescaled activation

    def is_tensor(v):
        return isinstance(v, torch.Tensor) and v.dim() >= 2

    def run_with(n, inputs):
        def sub(a):
            if isinstance(a, fx.Node):
                return inputs.get(a, values[a])
            if isinstance(a, (tuple, list)):
                return type(a)(sub(b) for b in a)
            if isinstance(a, dict):
                return {k: sub(b) for k, b in a.items()}
            return a

        args, kwargs = sub(n.args), sub(n.kwargs)
        if n.op == "call_module":
            return modules[n.target](*args, **kwargs)
        if n.op == "call_function":
            return n.target(*args, **kwargs)
        return getattr(args[0], n.target)(*args[1:], **kwargs)

    for n in gm.graph.nodes:
        value = values.get(n)
        if n.op == "placeholder":
            scale[n] = torch.ones(value.shape[1])
            continue
        if n.op == "output":
            s = scale[first(n.args[0])]
            if not bool(torch.all(s == s[0])):
                raise RuntimeError("the output's channels have different scales")
            return float(s[0])
        inputs = [a for a in flat_nodes((n.args, n.kwargs)) if a in scale and is_tensor(values[a])]
        if not is_tensor(value):
            continue  # shapes, constants: no activation
        if not inputs:
            scale[n] = torch.ones(value.shape[1])
            continue
        module = modules.get(n.target) if n.op == "call_module" else None
        if isinstance(module, (nn.Conv2d, nn.ConvTranspose2d)):
            if module.groups != 1 or calls[n.target] != 1:
                raise RuntimeError(f"{n.name}: grouped or shared convolution")
            s_in = scale[inputs[0]]
            peak = float(value.abs().max())
            s_out = 1.0 if peak <= TARGET else 2.0 ** math.ceil(math.log2(peak / TARGET))
            with torch.no_grad():
                axis = (1, -1, 1, 1) if isinstance(module, nn.Conv2d) else (-1, 1, 1, 1)
                module.weight.mul_((s_in / s_out).view(axis))
                if module.bias is not None:
                    module.bias.div_(s_out)
            scale[n] = torch.full((value.shape[1],), s_out)
            continue
        is_concat = (module is not None and "Concat" in type(module).__name__) or (
            n.op == "call_function" and n.target in (torch.cat, torch.concat)
        )
        if is_concat:
            dim = getattr(module, "axis", getattr(module, "dim", None)) if module is not None else (
                n.kwargs.get("dim", n.args[1] if len(n.args) > 1 else 0)
            )
            if dim not in (1, 1 - value.dim()):
                raise RuntimeError(f"{n.name}: concatenation along axis {dim}")
            scale[n] = torch.cat([scale[a] for a in inputs])
            continue
        if all(bool(torch.all(scale[a] == 1)) for a in inputs):
            scale[n] = torch.ones(value.shape[1])  # nothing rescaled reaches it
            continue
        if len(inputs) != 1:
            raise RuntimeError(f"{n.name}: several rescaled inputs ({n.op} {n.target})")
        a = inputs[0]
        s = scale[a]
        with torch.no_grad():
            y = run_with(n, {a: values[a] / broadcast(s, values[a])})
        if value.shape[1] == len(s):
            s_out = s
        elif bool(torch.all(s == s[0])):
            s_out = torch.full((value.shape[1],), float(s[0]))
        else:
            raise RuntimeError(f"{n.name}: changes the channels of a per-channel scale")
        err = float((y * broadcast(s_out, y) - value).abs().max())
        if err > 1e-5 * float(value.abs().max()) + 1e-20:
            raise RuntimeError(f"{n.name} ({n.op} {n.target}) does not commute with the scale")
        scale[n] = s_out
    raise RuntimeError("the graph has no output")


def peak_activation(gm, x):
    recorder = Recorder(gm)
    with torch.no_grad():
        recorder.run(x)
    peaks = [float(v.abs().max()) for v in recorder.values.values() if isinstance(v, torch.Tensor) and v.is_floating_point() and v.numel()]
    return max(peaks)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("onnx")
    parser.add_argument("out")
    parser.add_argument("--channels", type=int, required=True)
    parser.add_argument("--sizes", default="512", help="square input sides; the first is the default shape")
    parser.add_argument("--fp16-rescale", action="store_true")
    parser.add_argument("--fp32-tail", action="store_true")
    args = parser.parse_args()
    name = args.onnx.rsplit("/", 1)[-1]
    sizes = [int(s) for s in args.sizes.split(",")]
    # Calibrate at most at 512 px: the peaks do not depend on the tile size.
    x = torch.from_numpy(calibration(args.channels, min(sizes[0], 512)))

    gm = convert(onnx.load(args.onnx)).eval()
    with torch.no_grad():
        reference = first(gm(x)).clone()
    out_scale = 1.0
    if args.fp16_rescale:
        out_scale = rescale(gm, x)
        with torch.no_grad():
            err = relative_error(first(gm(x)) * out_scale, reference)
        if not err < 1e-5:
            sys.exit(f"[ coreml-convert.py ] - {name}: rescaled model differs from the original ({err:.3g})")
    peak = peak_activation(gm, x)
    print(f"[ coreml-convert.py ] - {name}: output scale {out_scale:g}, peak activation {peak:.4g}")
    if args.fp16_rescale and not peak < FP16_MAX / 32:
        sys.exit(f"[ coreml-convert.py ] - {name}: activations still too large for fp16 ({peak:.4g})")

    model = FirstOutput(gm).eval()
    example = torch.from_numpy(calibration(args.channels, sizes[0]))
    traced = torch.jit.trace(model, example)
    shapes = [(1, args.channels, s, s) for s in sizes]
    shape = ct.EnumeratedShapes(shapes=shapes, default=shapes[0]) if len(shapes) > 1 else shapes[0]

    def to_coreml(precision):
        return ct.convert(
            traced,
            inputs=[ct.TensorType(name="in0", shape=shape, dtype=np.float32)],
            outputs=[ct.TensorType(name="out0", dtype=np.float32)],
            convert_to="mlprogram",
            compute_precision=precision,
            minimum_deployment_target=ct.target.iOS17,
        )

    def error_of(mlmodel):
        """Worst Core ML vs fp32 error over the input sizes (macOS only)."""
        worst = 0.0
        for size in sizes:
            inp = calibration(args.channels, size)
            with torch.no_grad():
                ref = model(torch.from_numpy(inp)) * out_scale
            pred = torch.from_numpy(np.asarray(mlmodel.predict({"in0": inp})["out0"], dtype=np.float32))
            worst = max(worst, relative_error(pred * out_scale, ref))
        return worst

    mlmodel = to_coreml(ct.precision.FLOAT16)
    fp32_convs = 0
    if sys.platform == "darwin":
        err = error_of(mlmodel)
        print(f"[ coreml-convert.py ] - {name}: Core ML fp16 vs fp32 rel. error {err:.3g}")
        if not err < TOLERANCE:
            # Where the error comes from: conversion (fp32 Core ML) or
            # precision, the tile edges (padding) or the whole tile.
            inp = calibration(args.channels, sizes[0])
            with torch.no_grad():
                ref = model(torch.from_numpy(inp)) * out_scale
            pred = torch.from_numpy(np.asarray(mlmodel.predict({"in0": inp})["out0"], dtype=np.float32)) * out_scale
            m = ref.shape[-1] // 8
            print(f"[ coreml-convert.py ] - {name}: fp16 error without the outer {m} px "
                  f"{relative_error(pred[..., m:-m, m:-m], ref[..., m:-m, m:-m]):.3g}, "
                  f"output peak Core ML {float(pred.abs().max()):.4g} vs fp32 {float(ref.abs().max()):.4g}")
            ml32 = to_coreml(ct.precision.FLOAT32)
            p32 = torch.from_numpy(np.asarray(ml32.predict({"in0": inp})["out0"], dtype=np.float32)) * out_scale
            print(f"[ coreml-convert.py ] - {name}: Core ML fp32 vs torch rel. error {relative_error(p32, ref):.3g}")
            del ml32, p32
            gc.collect()
        if not err < TOLERANCE and args.fp32_tail:
            # Op names come from the traced graph: the same in every conversion.
            ops = list(to_coreml(ct.precision.FLOAT32)._mil_program.functions["main"].operations)
            convs = [i for i, op in enumerate(ops) if op.op_type in ("conv", "conv_transpose")]
            for tail in sorted({min(t, len(convs)) for t in (1, 2, 3, 4, 6, 8, 12, 16, len(convs))}):
                keep = frozenset(op.name for op in ops[convs[-tail]:])
                del mlmodel
                gc.collect()
                mlmodel = to_coreml(ct.transform.FP16ComputePrecision(op_selector=lambda op: op.name not in keep))
                err = error_of(mlmodel)
                print(f"[ coreml-convert.py ] - {name}: last {tail} of {len(convs)} convolutions in fp32, "
                      f"rel. error {err:.3g}")
                fp32_convs = tail
                if err < TOLERANCE:
                    break
        if not err < TOLERANCE:
            sys.exit(f"[ coreml-convert.py ] - {name}: Core ML result differs ({err:.3g} >= {TOLERANCE})")
    elif args.fp32_tail:
        print(f"[ coreml-convert.py ] - {name}: not on macOS, fp16 throughout (no Core ML to measure)")
    mlmodel.short_description = f"Photon AI model ({name}), fp16, last {fp32_convs} convolutions fp32"
    mlmodel.user_defined_metadata["photon.outputScale"] = repr(out_scale)
    mlmodel.save(args.out)


if __name__ == "__main__":
    main()
