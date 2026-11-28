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

#include "frontend.h"

#include <dsp/transforms/FFT.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace Fooyin::BpmAnalyzer::BeatThis {

namespace {

constexpr int Bins      = FftSize / 2 + 1;
constexpr int Padding   = FftSize / 2;
constexpr float MinHz   = 30.0F;
constexpr float MaxHz   = 11000.0F;
constexpr float LogGain = 1000.0F;

// torchaudio's Slaney mel scale (functional._hz_to_mel / _mel_to_hz).
constexpr double SlaneySpacing = 200.0 / 3.0;
constexpr double MinLogHz      = 1000.0;
constexpr double MinLogMel     = MinLogHz / SlaneySpacing;
const double LogStep           = std::log(6.4) / 27.0;

double hzToMel(double hz)
{
    return hz >= MinLogHz ? MinLogMel + std::log(hz / MinLogHz) / LogStep : hz / SlaneySpacing;
}

float melToHz(float mel)
{
    // In float32, as torchaudio computes the band edges.
    if(mel >= static_cast<float>(MinLogMel)) {
        return static_cast<float>(MinLogHz)
             * std::exp(static_cast<float>(LogStep) * (mel - static_cast<float>(MinLogMel)));
    }
    return static_cast<float>(SlaneySpacing) * mel;
}

//! torch.linspace in float32: the first half counts up from start, the second down from end.
std::vector<float> linspace(float start, float end, int steps)
{
    std::vector<float> values(static_cast<std::size_t>(steps));
    const float step = (end - start) / static_cast<float>(steps - 1);
    const int half   = steps / 2;
    for(int i{0}; i < steps; ++i) {
        values[static_cast<std::size_t>(i)]
            = i < half ? start + step * static_cast<float>(i) : end - step * static_cast<float>(steps - 1 - i);
    }
    return values;
}

struct MelBank
{
    //! For each band, its first bin and weights.
    std::array<int, MelBands> first{};
    std::array<std::vector<float>, MelBands> weights;
};

/*!
 * torchaudio.functional.melscale_fbanks(513, 30, 11000, 128, 22050,
 * norm=None, mel_scale="slaney"): triangles between band edges equally
 * spaced in mel, evaluated at the bin frequencies, no area normalisation.
 */
MelBank makeMelBank()
{
    const std::vector<float> freqs = linspace(0.0F, static_cast<float>(SampleRate / 2), Bins);
    const std::vector<float> mels
        = linspace(static_cast<float>(hzToMel(MinHz)), static_cast<float>(hzToMel(MaxHz)), MelBands + 2);
    std::vector<float> edges(mels.size());
    std::ranges::transform(mels, edges.begin(), melToHz);

    MelBank bank;
    for(int m{0}; m < MelBands; ++m) {
        const auto i      = static_cast<std::size_t>(m);
        const float lower = edges[i];
        const float centre = edges[i + 1];
        const float upper = edges[i + 2];
        std::vector<float> row;
        int first{-1};
        for(int k{0}; k < Bins; ++k) {
            const float f    = freqs[static_cast<std::size_t>(k)];
            const float down = (f - lower) / (centre - lower); // -slope[m] / f_diff[m]
            const float up   = (upper - f) / (upper - centre);
            const float w    = std::max(0.0F, std::min(down, up));
            if(w > 0.0F) {
                if(first < 0) {
                    first = k;
                }
                row.resize(static_cast<std::size_t>(k - first + 1), 0.0F);
                row.back() = w;
            }
        }
        bank.first[i]   = std::max(first, 0);
        bank.weights[i] = std::move(row);
    }
    return bank;
}

const MelBank& melBank()
{
    static const MelBank bank = makeMelBank();
    return bank;
}

std::vector<double> hannWindow()
{
    // torch.hann_window(1024) is periodic.
    std::vector<double> window(FftSize);
    for(int i{0}; i < FftSize; ++i) {
        window[static_cast<std::size_t>(i)] = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / FftSize);
    }
    return window;
}

} // namespace

std::size_t frameCount(std::size_t samples)
{
    return samples > static_cast<std::size_t>(Padding) ? 1 + samples / HopSize : 0;
}

std::vector<float> logMelSpectrogram(std::span<const float> samples)
{
    const std::size_t frames = frameCount(samples.size());
    std::vector<float> out(frames * MelBands);
    if(frames == 0) {
        return out;
    }

    static const std::vector<double> window = hannWindow();
    const MelBank& bank                     = melBank();
    // torch.stft(normalized=True), which "frame_length" selects, scales by
    // 1/sqrt(n_fft).
    const double scale = 1.0 / std::sqrt(static_cast<double>(FftSize));

    FFTReal fft{FftSize};
    std::vector<double> frame(FftSize);
    std::vector<double> re(FftSize);
    std::vector<double> im(FftSize);
    std::vector<double> magnitude(Bins);
    const auto n = static_cast<std::ptrdiff_t>(samples.size());

    for(std::size_t f{0}; f < frames; ++f) {
        const auto centre = static_cast<std::ptrdiff_t>(f * HopSize);
        for(int i{0}; i < FftSize; ++i) {
            // Reflect padding (no edge repeat): -1 → 1, n → n - 2.
            std::ptrdiff_t at = centre - Padding + i;
            if(at < 0) {
                at = -at;
            }
            else if(at >= n) {
                at = 2 * (n - 1) - at;
            }
            frame[static_cast<std::size_t>(i)] = static_cast<double>(samples[static_cast<std::size_t>(at)])
                                               * window[static_cast<std::size_t>(i)];
        }
        fft.forward(frame.data(), re.data(), im.data());
        for(std::size_t k{0}; k < static_cast<std::size_t>(Bins); ++k) {
            // Not std::hypot, which glibc 2.35 versioned (the Flatpak has 2.32).
            magnitude[k] = std::sqrt(re[k] * re[k] + im[k] * im[k]) * scale;
        }
        float* row = out.data() + f * MelBands;
        for(std::size_t m{0}; m < static_cast<std::size_t>(MelBands); ++m) {
            const auto& weights = bank.weights[m];
            const double* bins  = magnitude.data() + bank.first[m];
            double sum{0.0};
            for(std::size_t k{0}; k < weights.size(); ++k) {
                sum += weights[k] * bins[k];
            }
            row[m] = static_cast<float>(std::log1p(LogGain * sum));
        }
    }
    return out;
}

} // namespace Fooyin::BpmAnalyzer::BeatThis
