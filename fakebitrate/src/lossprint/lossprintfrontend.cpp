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

#include "lossprintfrontend.h"

#include "floatmath.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace Fooyin::FakeBitrate::Lossprint {

int fftSize(uint32_t sampleRate)
{
    if(sampleRate <= 50'000) {
        return 2048;
    }
    if(sampleRate <= 100'000) {
        return 4096;
    }
    return 8192;
}

std::size_t framesIn(std::size_t samples, int nFft)
{
    const auto n = static_cast<std::size_t>(nFft);
    return samples < n ? 0 : (samples - n) / (n / 4) + 1;
}

std::vector<float> periodicHann(int length)
{
    // 0.5 - 0.5·cos(2π·i / len), every step in f32 as in the reference.
    constexpr float Pi = std::numbers::pi_v<float>;
    std::vector<float> window(static_cast<std::size_t>(length));
    for(int i{0}; i < length; ++i) {
        const float angle                   = 2.0F * Pi * static_cast<float>(i) / static_cast<float>(length);
        window[static_cast<std::size_t>(i)] = 0.5F - 0.5F * std::cos(angle);  // cosf, like Rust's f32::cos
    }
    return window;
}

float logMagnitude(float magnitude)
{
    return std::clamp(20.0F * FloatMath::log10(magnitude + 1e-7F), -100.0F, 40.0F) / 50.0F;
}

Transform::Transform(uint32_t sampleRate)
    : m_hop{fftSize(sampleRate) / 4}
    , m_longWindow{periodicHann(fftSize(sampleRate))}
    , m_shortWindow{periodicHann(fftSize(sampleRate) / 4)}
    , m_longFft{fftSize(sampleRate)}
    , m_shortFft{fftSize(sampleRate) / 4}
{ }

SpectrogramWindow Transform::write(std::span<const std::span<const float>> channels) const
{
    SpectrogramWindow window;
    if(channels.empty() || channels.size() > 2) {
        return window;
    }
    const std::size_t samples = std::ranges::min(channels, {}, &std::span<const float>::size).size();
    const std::size_t frames  = framesIn(samples, static_cast<int>(m_longWindow.size()));
    if(frames == 0) {
        return window;
    }
    const std::size_t plane = static_cast<std::size_t>(Bins) * frames;
    window.frames           = frames;
    window.values.assign(Channels * plane, Silence);
    const std::span<float> out{window.values};

    if(channels.size() == 1) {
        const auto mono = channels[0].first(samples);
        writePlane(false, mono, out.subspan(0, plane), frames);
        writePlane(true, mono, out.subspan(2 * plane, plane), frames);
        // A mono file has an all-zero side channel, which is Silence.
        return window;
    }

    std::vector<float> mid(samples);
    std::vector<float> side(samples);
    for(std::size_t i{0}; i < samples; ++i) {
        const float left  = channels[0][i];
        const float right = channels[1][i];
        mid[i]            = (left + right) * 0.5F;
        side[i]           = (left - right) * 0.5F;
    }
    writePlane(false, mid, out.subspan(0, plane), frames);
    writePlane(false, side, out.subspan(plane, plane), frames);
    writePlane(true, mid, out.subspan(2 * plane, plane), frames);
    writePlane(true, side, out.subspan(3 * plane, plane), frames);
    return window;
}

void Transform::writePlane(bool isShort, std::span<const float> signal, std::span<float> output,
                           std::size_t frames) const
{
    // The short window shares the long window's hop and frame starts; each
    // of its bins is repeated four times so bin k sits at the frequency of
    // long-window bin k.
    const auto& fft    = isShort ? m_shortFft : m_longFft;
    const auto& window = isShort ? m_shortWindow : m_longWindow;
    const int bins     = isShort ? ShortBins : Bins;
    const int repeat   = isShort ? Bins / ShortBins : 1;

    std::vector<std::complex<float>> buffer(window.size());
    for(std::size_t frame{0}; frame < frames; ++frame) {
        const std::size_t start = frame * static_cast<std::size_t>(m_hop);
        for(std::size_t i{0}; i < window.size(); ++i) {
            buffer[i] = {signal[start + i] * window[i], 0.0F};
        }
        fft.transform(buffer);
        for(int bin{0}; bin < bins; ++bin) {
            const auto& value = buffer[static_cast<std::size_t>(bin)];
            const float level = logMagnitude(FloatMath::hypot(value.real(), value.imag()));
            for(int row{bin * repeat}; row < (bin + 1) * repeat; ++row) {
                output[static_cast<std::size_t>(row) * frames + frame] = level;
            }
        }
    }
}

} // namespace Fooyin::FakeBitrate::Lossprint
