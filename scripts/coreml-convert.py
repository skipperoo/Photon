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

fp16 rounding still costs RawNIND Bayer 7e-3 (the fp32 Core ML conversion
matches torch to 2e-7; the error is spread over the tile and does not come
from the last layers). --fp32-search keeps the fewest first layers in fp32
(Core ML runs them on the GPU, the rest on the Neural Engine) that bring the
error under the tolerance, measured with Core ML on macOS.

Fatal checks: the rescaled fp32 model reproduces the original; no rescaled
activation passes 1/32 of fp16's range on the calibration tile; on macOS,
Core ML's prediction matches the fp32 model within 5e-3 (the app's
on-device tolerance, AiDenoiser.cpp).

usage: coreml-convert.py model.onnx out.mlpackage --channels C
       [--sizes 512,256] [--fp16-rescale] [--fp32-search] [--fp32 head:N]
"""
import argparse
import gc
import math
import subprocess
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
    parser.add_argument("--fp32-search", action="store_true",
                        help="keep the fewest first layers in fp32 that meet the tolerance")
    parser.add_argument("--fp32", default="", help="head:N or tail:N layers in fp32")
    parser.add_argument("--measure", action="store_true", help=argparse.SUPPRESS)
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

    def fp32_ops(spec):
        """Op names kept in fp32 for "head:N" (the input up to the Nth
        convolution) or "tail:N" (the last N convolutions on)."""
        # Op names come from the traced graph: the same in every conversion.
        ops = list(to_coreml(ct.precision.FLOAT32)._mil_program.functions["main"].operations)
        convs = [i for i, op in enumerate(ops) if op.op_type in ("conv", "conv_transpose")]
        side, count = spec.split(":")
        count = min(int(count), len(convs))
        chosen = ops[: convs[count - 1] + 1] if side == "head" else ops[convs[-count]:]
        return frozenset(op.name for op in chosen)

    def convert_with(spec):
        if not spec:
            return to_coreml(ct.precision.FLOAT16)
        keep = fp32_ops(spec)
        return to_coreml(ct.transform.FP16ComputePrecision(op_selector=lambda op: op.name not in keep))

    if args.measure:  # child of the search below: print the error only
        print(f"ERROR {error_of(convert_with(args.fp32)):.6g}")
        return

    spec = args.fp32
    mlmodel = convert_with(spec)
    if sys.platform == "darwin":
        err = error_of(mlmodel)
        print(f"[ coreml-convert.py ] - {name}: Core ML ({spec or 'fp16'}) vs fp32 rel. error {err:.3g}")
        if not err < TOLERANCE and args.fp32_search and not spec:
            # Each try in its own process: coremltools crashes after a few
            # conversions in one. fp16 error starts at the input (the first
            # layers cancel large terms); the tail does not matter.
            for candidate in ("head:1", "head:2", "head:3", "head:4", "head:6", "head:8", "head:12"):
                child = subprocess.run(
                    [sys.executable, "-u", "-X", "faulthandler", *sys.argv, "--fp32", candidate, "--measure"],
                    capture_output=True, text=True)
                found = [l for l in child.stdout.splitlines() if l.startswith("ERROR ")]
                if child.returncode != 0 or not found:
                    sys.exit(f"[ coreml-convert.py ] - {name}: try {candidate} failed:\n{child.stdout[-2000:]}\n{child.stderr[-4000:]}")
                err = float(found[-1].split()[1])
                print(f"[ coreml-convert.py ] - {name}: {candidate} in fp32, rel. error {err:.3g}")
                if err < TOLERANCE:
                    spec = candidate
                    break
            if spec:
                del mlmodel
                gc.collect()
                mlmodel = convert_with(spec)
        if not err < TOLERANCE:
            sys.exit(f"[ coreml-convert.py ] - {name}: Core ML result differs ({err:.3g} >= {TOLERANCE})")
    elif args.fp32_search:
        print(f"[ coreml-convert.py ] - {name}: not on macOS, fp16 throughout (no Core ML to measure)")
    mlmodel.short_description = f"Photon AI model ({name}), fp16" + (f", {spec} in fp32" if spec else "")
    mlmodel.user_defined_metadata["photon.outputScale"] = repr(out_scale)
    mlmodel.save(args.out)


if __name__ == "__main__":
    main()
