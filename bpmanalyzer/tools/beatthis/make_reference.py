#!/usr/bin/env python3
# Fooyin BPM Analyzer Plugin - development tool (not part of the plugin).
# SPDX-License-Identifier: GPL-3.0-or-later
"""Reference outputs of the official beat_this package for the C++ port tests.

    make_reference.py --checkpoint small0.ckpt OUTDIR [--debug-dir DIR]

Writes small tensor files (see write_tensor) to OUTDIR, normally
bpmanalyzer/tests/data/beatthis. Signals come from synth.py, which the tests
regenerate bit for bit, so only outputs are stored:

  frontend_synth120.bt   log-mel (frames, 128) of 3 s of the loop at 120 BPM,
                         torchaudio LogMelSpect as beat_this runs it
  resample48k.bt         soxr.resample (beat_this's resampler) of 1 s of the
                         loop at 48 kHz to 22050 Hz
  attention.in/.out.bt   main transformer layer 0 Attention (no residual) on
                         random input (40, 128)
  partial.in/.out.bt     frontend block 0 PartialFTTransformer on random
                         input (32 channels, 32 bins, 8 frames)
  model_spec.bt          log-mel (300, 128) of the loop at 120 BPM
  model_logits.bt        (2, 300) beat and downbeat logits of one model pass
  e2e_<name>.logits.bt   (2, frames) logits after beat_this's chunking
  e2e_<name>.beats.bt    beat times in seconds (minimal postprocessor)
  e2e_<name>.downbeats.bt

With --debug-dir, intermediate activations of the model_spec pass are saved
there too (not used by the tests).

Needs the development venv: torch, torchaudio, soxr, beat_this, numpy.
"""

import argparse
import pathlib
import struct

import numpy as np
import soxr
import torch

from beat_this.inference import Spect2Frames, load_model
from beat_this.model.postprocessor import Postprocessor
from beat_this.preprocessing import LogMelSpect

import synth

# (name, bpm×100, seconds or exact frame count of the spectrogram)
E2E_CASES = [
    ("synth120_40s", 12000, 40.0, None),  # two chunks, the second shifted to the end
    ("synth97_35s", 9700, 35.0, None),
    ("synth128_10s", 12800, 10.0, None),  # one short chunk
    ("synth140_1490", 14000, None, 1490),  # between chunk_size - 2·border and chunk_size - border
]


def write_tensor(path, array):
    """b"BTT1", uint32 ndim, uint32 dims[ndim], float32 little-endian data."""
    array = np.ascontiguousarray(array, dtype="<f4")
    with open(path, "wb") as f:
        f.write(b"BTT1")
        f.write(struct.pack("<I", array.ndim))
        f.write(struct.pack(f"<{array.ndim}I", *array.shape))
        f.write(array.tobytes())


def loop(rate, frames, bpm_x100):
    # load_audio() reads float64; int16 / 32768 is exact in both.
    return np.asarray(synth.synth_loop(rate, frames, bpm_x100), dtype=np.float64) / 32768.0


def logmel(signal):
    with torch.inference_mode():
        return LogMelSpect()(torch.tensor(signal, dtype=torch.float32))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--checkpoint", required=True)
    parser.add_argument("--debug-dir")
    parser.add_argument("out")
    args = parser.parse_args()
    out = pathlib.Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    torch.manual_seed(0)
    rng = np.random.default_rng(0)

    # ---- Frontend and resampler ----
    write_tensor(out / "frontend_synth120.bt", logmel(loop(22050, 3 * 22050, 12000)).numpy())
    resampled = soxr.resample(loop(48000, 48000, 12000), in_rate=48000, out_rate=22050)
    write_tensor(out / "resample48k.bt", resampled.astype(np.float32))

    model = load_model(args.checkpoint, "cpu")

    with torch.inference_mode():
        # ---- One attention layer, one partial transformer ----
        x = torch.tensor(rng.standard_normal((1, 40, 128)), dtype=torch.float32)
        write_tensor(out / "attention.in.bt", x[0].numpy())
        write_tensor(out / "attention.out.bt", model.transformer_blocks.layers[0][0](x)[0].numpy())

        x = torch.tensor(rng.standard_normal((1, 32, 32, 8)), dtype=torch.float32)
        write_tensor(out / "partial.in.bt", x[0].numpy())
        write_tensor(out / "partial.out.bt", model.frontend.blocks[0].partial(x)[0].numpy())

        # ---- One model pass ----
        spect = logmel(loop(22050, 6 * 22050, 12000))[:300]
        write_tensor(out / "model_spec.bt", spect.numpy())
        logits = model(spect[None])
        write_tensor(out / "model_logits.bt", torch.stack([logits["beat"][0], logits["downbeat"][0]]).numpy())

        if args.debug_dir:
            debug = pathlib.Path(args.debug_dir)
            debug.mkdir(parents=True, exist_ok=True)
            h = model.frontend.stem(spect[None])
            write_tensor(debug / "stem.bt", h[0].numpy())
            for i, block in enumerate(model.frontend.blocks):
                h = block.partial(h)
                write_tensor(debug / f"block{i}.partial.bt", h[0].numpy())
                h = block.activation(block.norm(block.conv2d(h)))
                write_tensor(debug / f"block{i}.bt", h[0].numpy())
            h = model.frontend.linear(model.frontend.concat(h))
            write_tensor(debug / "frontend.bt", h[0].numpy())
            for i, (attn, ff) in enumerate(model.transformer_blocks.layers):
                h = attn(h) + h
                h = ff(h) + h
                write_tensor(debug / f"layer{i}.bt", h[0].numpy())

    # ---- End to end with beat_this's chunking and postprocessor ----
    frames2logits = Spect2Frames(args.checkpoint, "cpu")
    post = Postprocessor(type="minimal")
    for name, bpm_x100, seconds, frames in E2E_CASES:
        samples = int(seconds * 22050) if seconds else (frames - 1) * 441
        spect = logmel(loop(22050, samples, bpm_x100))
        assert frames is None or len(spect) == frames
        beat, downbeat = frames2logits(spect)
        beats, downbeats = post(beat, downbeat)
        write_tensor(out / f"e2e_{name}.logits.bt", torch.stack([beat, downbeat]).numpy())
        write_tensor(out / f"e2e_{name}.beats.bt", np.asarray(beats))
        write_tensor(out / f"e2e_{name}.downbeats.bt", np.asarray(downbeats))
        ibi = np.median(np.diff(beats)) if len(beats) > 1 else float("nan")
        print(f"{name}: {len(spect)} frames, {len(beats)} beats, median IBI tempo {60 / ibi:.2f} BPM")

    total = sum(p.stat().st_size for p in out.glob("*.bt"))
    print(f"{out}: {total} bytes")


if __name__ == "__main__":
    main()
