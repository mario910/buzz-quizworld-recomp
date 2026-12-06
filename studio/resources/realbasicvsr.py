"""Inference adapter for the pinned OpenMMLab RealBasicVSR network."""

import ast
from pathlib import Path
import sys

import numpy as np
from PIL import Image
import torch
from torch import Tensor, nn
from torch.nn import functional as F


def load_declarations(path, names, namespace):
    # Load only the pinned network definitions, without the MMagic training registry.
    tree = ast.parse(path.read_text(encoding="utf-8"), filename=str(path))
    body = [node for node in tree.body
            if isinstance(node, (ast.ClassDef, ast.FunctionDef)) and node.name in names]
    if {node.name for node in body} != set(names):
        raise ValueError(f"Missing network definitions in {path.name}")
    for node in body:
        node.decorator_list = []
    exec(compile(ast.Module(body=body, type_ignores=[]), str(path), "exec"), namespace)


class ConvModule(nn.Module):
    """The subset of MMCV ConvModule used by SPyNet."""

    def __init__(self, in_channels, out_channels, kernel_size, stride, padding, norm_cfg, act_cfg):
        super().__init__()
        if norm_cfg is not None or act_cfg not in (None, {"type": "ReLU"}):
            raise ValueError("Unsupported SPyNet convolution")
        self.conv = nn.Conv2d(in_channels, out_channels, kernel_size, stride, padding)
        self.activate = nn.ReLU(inplace=True) if act_cfg else nn.Identity()

    def forward(self, inputs):
        return self.activate(self.conv(inputs))


def make_layer(block, count, **kwargs):
    return nn.Sequential(*(block(**kwargs) for _ in range(count)))


def default_init_weights(*args, **kwargs):
    # The strict checkpoint load below overwrites every initialized weight.
    pass


def load_model(root, device):
    namespace = {"torch": torch, "nn": nn, "F": F, "Tensor": Tensor, "BaseModule": nn.Module,
                 "ConvModule": ConvModule, "make_layer": make_layer,
                 "default_init_weights": default_init_weights}
    for name, declarations in (
        ("flow_warp.py", ("flow_warp",)),
        ("upsample.py", ("PixelShufflePack",)),
        ("sr_backbone.py", ("ResidualBlockNoBN",)),
        ("basicvsr_net.py", ("BasicVSRNet", "ResidualBlocksWithInputConv", "SPyNet", "SPyNetBasicModule")),
        ("real_basicvsr_net.py", ("RealBasicVSRNet",)),
    ):
        load_declarations(root / name, declarations, namespace)
    model = namespace["RealBasicVSRNet"](mid_channels=64, num_propagation_blocks=20,
                                         num_cleaning_blocks=20, dynamic_refine_thres=255,
                                         is_sequential_cleaning=False)
    weights = torch.load(root / "realbasicvsr.pth", map_location="cpu", weights_only=True)["state_dict"]
    prefix = "generator_ema."
    model.load_state_dict({key[len(prefix):]: value for key, value in weights.items()
                           if key.startswith(prefix)}, strict=True)
    return model.eval().to(device)


def pixels(path):
    with Image.open(path) as frame:
        return np.asarray(frame.convert("RGB"))


def restore(root, source, output):
    frames = sorted(source.glob("*.png"))
    if not frames:
        raise ValueError("No input frames")
    device = "cuda" if torch.cuda.is_available() else "cpu"
    torch.set_num_threads(min(torch.get_num_threads(), 6))
    model = load_model(root, device)
    height, width = pixels(frames[0]).shape[:2]
    step, margin = (12, 4) if width * height <= 320 * 256 else (6, 2)
    with torch.inference_mode():
        begin = 0
        while begin < len(frames):
            end = min(len(frames), begin + step)
            first, last = max(0, begin - margin), min(len(frames), end + margin)
            context = frames[first:last]
            if len(context) == 1:
                context = context * 2
            inputs = torch.from_numpy(np.stack([pixels(path) for path in context]))
            inputs = inputs.permute(0, 3, 1, 2).to(device=device, dtype=torch.float32).div_(255)
            try:
                result = model(inputs.unsqueeze(0))[0, begin - first:end - first]
            except torch.cuda.OutOfMemoryError:
                # Retry the same frames with a smaller temporal window.
                if step <= 1:
                    raise
                step, margin = step // 2, min(margin, 1)
            else:
                if not bool(torch.isfinite(result).all()):
                    raise ValueError("The model returned non-finite pixels")
                rgb = result.clamp_(0, 1).mul_(255).round_().to(torch.uint8).permute(0, 2, 3, 1).cpu()
                for path, frame in zip(frames[begin:end], rgb.numpy()):
                    Image.fromarray(frame).save(output / path.name, compress_level=1)
                del result, rgb
                begin = end
                continue
            del inputs
            torch.cuda.empty_cache()


if __name__ == "__main__":
    restore(*map(Path, sys.argv[1:]))
