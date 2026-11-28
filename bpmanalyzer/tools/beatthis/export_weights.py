#!/usr/bin/env python3
# Fooyin BPM Analyzer Plugin - development tool (not part of the plugin).
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exports the Beat This! small0 weights for the plugin.

Downloads (or reads) the official small0 checkpoint (MIT licence, CPJKU),
checks its SHA-256 and writes its float32 tensors as the initializers of an
otherwise empty ONNX graph, the format the plugin's weight reader parses:

    export_weights.py [--checkpoint small0.ckpt] OUT.onnx

Tensor names are the BeatThis state-dict keys without the "model." prefix.
The rotary embedding frequencies are shared by every attention layer and
written once, as "rotary_embed.freqs". BatchNorm running statistics are kept;
num_batches_tracked (int64) is dropped.

Needs: torch, onnx (run with the development venv, not part of the build).
"""

import argparse
import hashlib
import pathlib
import urllib.request

import numpy as np
import onnx
import torch
from onnx import helper, numpy_helper

URL = "https://cloud.cp.jku.at/public.php/dav/files/7ik4RrBKTS273gp/small0.ckpt"
CHECKPOINT_SHA256 = "6074be2c4d490c5f6101fcc374a1ec72ae93456e23bb6019783b849f5dc7d47b"


def load_checkpoint(path):
    if path is None:
        data = urllib.request.urlopen(URL).read()
    else:
        data = pathlib.Path(path).read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if digest != CHECKPOINT_SHA256:
        raise SystemExit(f"unexpected checkpoint SHA-256 {digest}")
    import io

    return torch.load(io.BytesIO(data), map_location="cpu", weights_only=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--checkpoint", help="local small0.ckpt (default: download)")
    parser.add_argument("out", help="output .onnx file")
    args = parser.parse_args()

    checkpoint = load_checkpoint(args.checkpoint)
    hparams = checkpoint["hyper_parameters"]
    expected = {"spect_dim": 128, "transformer_dim": 128, "ff_mult": 4, "n_layers": 6, "stem_dim": 32,
                "head_dim": 32, "sum_head": True, "partial_transformers": True}
    for key, value in expected.items():
        if hparams.get(key) != value:
            raise SystemExit(f"unexpected hyperparameter {key}={hparams.get(key)}")

    initializers = []
    freqs = None
    for key, value in checkpoint["state_dict"].items():
        if value.dtype != torch.float32:
            continue  # num_batches_tracked
        name = key.removeprefix("model.")
        if name.endswith("rotary_embed.freqs"):
            if freqs is None:
                freqs = value
                initializers.append(numpy_helper.from_array(value.numpy().astype(np.float32), "rotary_embed.freqs"))
            elif not torch.equal(freqs, value):
                raise SystemExit(f"rotary frequencies differ in {name}")
            continue
        initializers.append(numpy_helper.from_array(np.ascontiguousarray(value.numpy(), dtype=np.float32), name))

    graph = helper.make_graph([], "beat_this_small0", [], [], initializer=initializers)
    model = helper.make_model(graph, producer_name="bpmanalyzer/tools/beatthis/export_weights.py")
    onnx.save(model, args.out)
    data = pathlib.Path(args.out).read_bytes()
    print(f"{args.out}: {len(initializers)} tensors, {len(data)} bytes, SHA-256 {hashlib.sha256(data).hexdigest()}")


if __name__ == "__main__":
    main()
