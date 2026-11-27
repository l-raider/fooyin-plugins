/*
 * Fooyin Fake Bitrate Detector Plugin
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

// Deterministic synthetic test signals.
//
// Noise is shaped in the frequency domain (block FFT, zeroed/scaled bins,
// inverse FFT) and overlap-added with a Hann crossfade, which yields a true
// brick wall: nothing above the cutoff except float rounding.

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <functional>
#include <numbers>
#include <random>
#include <ranges>
#include <vector>

namespace Fooyin::FakeBitrate::Gen {

//! In-place iterative radix-2 FFT (size must be a power of two).
inline void fft(std::vector<std::complex<double>>& data, bool inverse)
{
    const std::size_t n = data.size();
    for(std::size_t i{1}, j{0}; i < n; ++i) {
        std::size_t bit = n >> 1U;
        for(; (j & bit) != 0; bit >>= 1U) {
            j ^= bit;
        }
        j ^= bit;
        if(i < j) {
            std::swap(data[i], data[j]);
        }
    }
    for(std::size_t len{2}; len <= n; len <<= 1U) {
        const double angle = 2.0 * std::numbers::pi / static_cast<double>(len) * (inverse ? 1.0 : -1.0);
        const std::complex<double> step{std::cos(angle), std::sin(angle)};
        for(std::size_t i{0}; i < n; i += len) {
            std::complex<double> w{1.0, 0.0};
            for(std::size_t k{0}; k < len / 2; ++k) {
                const auto u = data[i + k];
                const auto v = data[i + k + len / 2] * w;
                data[i + k]           = u + v;
                data[i + k + len / 2] = u - v;
                w *= step;
            }
        }
    }
    if(inverse) {
        for(auto& value : data) {
            value /= static_cast<double>(n);
        }
    }
}

//! Magnitude response as a function of frequency (Hz).
using Shape = std::function<double(double)>;

/*!
 * Mono noise of @p seconds at @p sampleRate, spectrally shaped by @p shape.
 * The result is normalised to @p peak.
 */
inline std::vector<float> shapedNoise(int sampleRate, double seconds, const Shape& shape, uint32_t seed = 1,
                                      double peak = 0.5)
{
    constexpr std::size_t Block = 16384;
    constexpr std::size_t Hop   = Block / 2;
    const auto total            = static_cast<std::size_t>(seconds * sampleRate);

    std::vector<double> out(total + Block, 0.0);
    std::mt19937 rng{seed};
    std::normal_distribution<double> normal{0.0, 1.0};
    std::vector<std::complex<double>> buffer(Block);

    std::vector<double> gains(Block / 2 + 1);
    for(std::size_t k{0}; k <= Block / 2; ++k) {
        gains[k] = shape(static_cast<double>(k) * sampleRate / static_cast<double>(Block));
    }

    for(std::size_t start{0}; start < total; start += Hop) {
        for(auto& value : buffer) {
            value = {normal(rng), 0.0};
        }
        fft(buffer, false);
        for(std::size_t k{0}; k <= Block / 2; ++k) {
            buffer[k] *= gains[k];
            if(k > 0 && k < Block / 2) {
                buffer[Block - k] = std::conj(buffer[k]);
            }
        }
        fft(buffer, true);
        for(std::size_t i{0}; i < Block; ++i) {
            const double hann = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(i) / Block);
            out[start + i] += buffer[i].real() * hann;
        }
    }

    out.resize(total);
    const double maxAbs = std::ranges::max(out | std::views::transform([](double v) { return std::abs(v); }));
    std::vector<float> result(total);
    std::ranges::transform(out, result.begin(), [&](double v) { return static_cast<float>(v / maxAbs * peak); });
    return result;
}

//! Gentle "music-like" tilt: flat to 200 Hz, then -3 dB/octave (pink-ish).
inline double pinkTilt(double hz)
{
    return hz < 20.0 ? 0.0 : 1.0 / std::sqrt(std::max(hz, 200.0) / 200.0);
}

//! Pink-ish noise with a brick wall at @p cutoffHz.
inline Shape brickwall(double cutoffHz)
{
    return [cutoffHz](double hz) { return hz <= cutoffHz ? pinkTilt(hz) : 0.0; };
}

//! Pink-ish noise up to Nyquist (genuine full-band material).
inline Shape fullBand()
{
    return [](double hz) { return pinkTilt(hz); };
}

//! Natural mastering roll-off: extra -dbPerOctave above kneeHz, no wall.
inline Shape rolloff(double kneeHz, double dbPerOctave)
{
    return [=](double hz) {
        const double extra = hz > kneeHz ? std::pow(10.0, -dbPerOctave * std::log2(hz / kneeHz) / 20.0) : 1.0;
        return pinkTilt(hz) * extra;
    };
}

//! Brick wall with a flat hiss floor @p hissDb below the band edge level above it.
inline Shape brickwallWithHiss(double cutoffHz, double hissDb)
{
    return [=](double hz) {
        const double floor = pinkTilt(cutoffHz) * std::pow(10.0, hissDb / 20.0);
        return hz <= cutoffHz ? pinkTilt(hz) : floor;
    };
}

//! Duplicates a mono signal into interleaved stereo.
inline std::vector<float> toStereo(const std::vector<float>& mono)
{
    std::vector<float> stereo(mono.size() * 2);
    for(std::size_t i{0}; i < mono.size(); ++i) {
        stereo[2 * i]     = mono[i];
        stereo[2 * i + 1] = mono[i];
    }
    return stereo;
}

//! Concatenates signals.
inline std::vector<float> concat(std::vector<float> first, const std::vector<float>& second)
{
    first.insert(first.end(), second.begin(), second.end());
    return first;
}

//! Full-scale sine.
inline std::vector<float> sine(int sampleRate, double seconds, double hz, double amplitude = 1.0)
{
    std::vector<float> out(static_cast<std::size_t>(seconds * sampleRate));
    for(std::size_t i{0}; i < out.size(); ++i) {
        out[i] = static_cast<float>(amplitude * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / sampleRate));
    }
    return out;
}

//! Quantise float samples to left-aligned 32-bit integers with @p bits of resolution.
inline std::vector<int32_t> quantiseLeftAligned(const std::vector<float>& samples, int bits)
{
    std::vector<int32_t> out(samples.size());
    const double scale = std::ldexp(1.0, bits - 1);
    std::ranges::transform(samples, out.begin(), [&](float s) {
        const double q = std::clamp(std::round(s * scale), -scale, scale - 1.0);
        return static_cast<int32_t>(q) * (1 << (32 - bits));
    });
    return out;
}

} // namespace Fooyin::FakeBitrate::Gen
