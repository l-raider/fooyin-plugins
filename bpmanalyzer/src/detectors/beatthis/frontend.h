/*
 * Fooyin BPM Analyzer Plugin
 * Copyright © 2026
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace Fooyin::BpmAnalyzer::BeatThis {

constexpr int SampleRate = 22050;
constexpr int FftSize    = 1024;
constexpr int HopSize    = 441; // 50 frames per second
constexpr int MelBands   = 128;

/*!
 * Frames of the log-mel spectrogram of @p samples mono samples: one per hop,
 * centred (1 + samples / 441), or 0 when the input is too short for the
 * reflect padding (512 samples or fewer, as torch.stft requires).
 */
[[nodiscard]] std::size_t frameCount(std::size_t samples);

/*!
 * beat_this's LogMelSpect on mono 22050 Hz samples: torchaudio
 * MelSpectrogram (periodic Hann, n_fft 1024, hop 441, centred with reflect
 * padding, magnitude normalised by 1/sqrt(n_fft), 128 Slaney-scale bands
 * from 30 Hz to 11 kHz without area normalisation), then log1p(1000·x).
 * Row-major (frame, band).
 */
[[nodiscard]] std::vector<float> logMelSpectrogram(std::span<const float> samples);

} // namespace Fooyin::BpmAnalyzer::BeatThis
