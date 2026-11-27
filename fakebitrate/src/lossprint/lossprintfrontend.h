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

#include "rustfftport.h"

#include <cstdint>
#include <span>
#include <vector>

/*!
 * Port of lossprint's spectrogram frontend (src/spectrogram.rs, lossprint 1.1):
 * native-rate dual-resolution mid/side log-magnitude spectrograms.
 */
namespace Fooyin::FakeBitrate::Lossprint {

//! Input planes: mid and side at the long window, then at the short window.
constexpr int Channels = 4;
constexpr int Bins     = 1024;
constexpr int ShortBins = Bins / 4;
//! clamp(20·log10(0 + 1e-7), -100, 40) / 50: the value of a silent bin.
constexpr float Silence = -2.0F;

//! The model's FFT size for a sample-rate family (2048 / 4096 / 8192).
[[nodiscard]] int fftSize(uint32_t sampleRate);
//! STFT frames in @p samples without centering; zero below one FFT.
[[nodiscard]] std::size_t framesIn(std::size_t samples, int nFft);
//! Periodic Hann window, computed in float like the reference.
[[nodiscard]] std::vector<float> periodicHann(int length);
//! clamp(20·log10(|X| + 1e-7), -100, 40) / 50.
[[nodiscard]] float logMagnitude(float magnitude);

//! One [Channels, Bins, frames] window in row-major order.
struct SpectrogramWindow
{
    std::vector<float> values;
    std::size_t frames{0};
};

class Transform
{
public:
    explicit Transform(uint32_t sampleRate);

    [[nodiscard]] int hop() const
    {
        return m_hop;
    }

    /*!
     * One window from one (mono) or two (left, right) planar channels. Every
     * channel must hold at least one FFT of samples; extra samples in a longer
     * channel are ignored.
     */
    [[nodiscard]] SpectrogramWindow write(std::span<const std::span<const float>> channels) const;

private:
    void writePlane(bool isShort, std::span<const float> signal, std::span<float> output,
                    std::size_t frames) const;

    int m_hop;
    std::vector<float> m_longWindow;
    std::vector<float> m_shortWindow;
    RustFft m_longFft;
    RustFft m_shortFft;
};

} // namespace Fooyin::FakeBitrate::Lossprint
