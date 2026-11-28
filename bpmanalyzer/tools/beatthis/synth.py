# Fooyin BPM Analyzer Plugin - development tool (not part of the plugin).
# SPDX-License-Identifier: GPL-3.0-or-later
"""Integer-only synthetic drum and bass loop.

Bit-identical to synthLoop() in bpmanalyzer/tests/synth.h, so reference
outputs for long signals need no stored audio. Only non-negative values are
divided, because Python floors and C++ truncates negative quotients.
"""

MASK32 = 0xFFFFFFFF


def _mul_div(value, mul, div):
    """value * mul / div rounded towards zero, for non-negative mul and div."""
    q = (abs(value) * mul) // div
    return -q if value < 0 else q


def _triangle(phase):
    p = phase >> 16  # 0..65535
    return p - 16384 if p < 32768 else 49151 - p  # -16384..16383


def synth_loop(sample_rate, frames, bpm_x100, seed=1):
    """int16 samples (as Python ints) of a 4/4 kick/snare/hi-hat/bass loop."""
    period = sample_rate * 6000 // bpm_x100
    kick_len = sample_rate // 8
    snare_len = sample_rate // 10
    hat_len = sample_rate // 50
    half = period // 2
    notes = (55, 55, 73, 65)
    state = seed & MASK32
    kick_phase = 0
    bass_phase = 0
    out = []
    for n in range(frames):
        beat = n // period
        pos = n % period
        bar_beat = beat % 4
        state = (state * 1664525 + 1013904223) & MASK32
        noise = ((state >> 16) & 0xFFFF) - 32768
        s = 0
        if pos == 0:
            kick_phase = 0
        if bar_beat in (0, 2) and pos < kick_len:
            env = (kick_len - pos) * 1024 // kick_len
            inc = ((60 * 1024 + env * 120) << 32) // (1024 * sample_rate)
            kick_phase = (kick_phase + inc) & MASK32
            s += _mul_div(_triangle(kick_phase), env, 1024)
        if bar_beat in (1, 3) and pos < snare_len:
            env = (snare_len - pos) * 1024 // snare_len
            s += _mul_div(noise, env, 4096)
        hat_pos = pos if pos < half else pos - half
        if hat_pos < hat_len:
            env = (hat_len - hat_pos) * 1024 // hat_len
            s += _mul_div(noise, env, 16384)
        note = notes[(beat // 4) % 4]
        bass_phase = (bass_phase + (note << 32) // sample_rate) & MASK32
        s += _mul_div(_triangle(bass_phase), 1, 4)
        out.append(max(-32768, min(32767, s)))
    return out
