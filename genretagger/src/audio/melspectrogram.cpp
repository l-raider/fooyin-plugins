/*
 * Fooyin Genre Tagger Plugin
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

#include "melspectrogram.h"

#include "resampler.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Fooyin::GenreTagger {

namespace {

// Slaney's mel scale: linear below 1 kHz, logarithmic above.
constexpr double LinearStep = 200.0 / 3.0;
constexpr double BreakHz    = 1000.0;
constexpr double BreakMel   = BreakHz / LinearStep;
const double LogStep        = std::log(6.4) / 27.0;

double hzToMel(double hz)
{
    return hz < BreakHz ? hz / LinearStep : BreakMel + std::log(hz / BreakHz) / LogStep;
}

double melToHz(double mel)
{
    return mel < BreakMel ? mel * LinearStep : BreakHz * std::exp((mel - BreakMel) * LogStep);
}

//! Plain complex product; operator* also handles infinities and is much slower.
std::complex<float> times(std::complex<float> a, std::complex<float> b)
{
    return {a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real()};
}

} // namespace

MelSpectrogram::MelSpectrogram()
    // The first frame is centred on the first sample.
    : m_pending(FrameSize / 2, 0.0F)
{
    constexpr double Pi = std::numbers::pi;
    for(std::size_t i{0}; i < FrameSize; ++i) {
        const auto position = static_cast<double>(i);
        m_window[i]         = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * Pi * position / (FrameSize - 1)));
        m_twiddles[i]       = std::complex<float>{std::polar(1.0, -2.0 * Pi * position / FrameSize)};
    }
    for(std::size_t i{1}; i < m_bitReversed.size(); ++i) {
        m_bitReversed[i] = m_bitReversed[i / 2] / 2 + (i % 2) * m_bitReversed.size() / 2;
    }

    const double highest = hzToMel(ModelSampleRate / 2.0);
    const auto edge      = [highest](std::size_t i) { return melToHz(highest * static_cast<double>(i) / (MelBands + 1)); };
    for(std::size_t b{0}; b < MelBands; ++b) {
        const double low    = edge(b);
        const double centre = edge(b + 1);
        const double high   = edge(b + 2);
        for(std::size_t bin{0}; bin < BinCount; ++bin) {
            const double hz = static_cast<double>(bin) * ModelSampleRate / FrameSize;
            if(hz <= low || hz >= high) {
                continue;
            }
            const double weight = hz <= centre ? (hz - low) / (centre - low) : (high - hz) / (high - centre);
            if(m_bands[b].weights.empty()) {
                m_bands[b].firstBin = bin;
            }
            m_bands[b].weights.push_back(static_cast<float>(weight / ((high - low) / 2.0)));
        }
    }
}

void MelSpectrogram::add(std::span<const float> samples, const Sink& sink)
{
    m_samples += samples.size();
    m_pending.insert(m_pending.end(), samples.begin(), samples.end());
    std::size_t start{0};
    for(; start + FrameSize <= m_pending.size(); start += HopSize) {
        computeFrame(start, sink);
    }
    m_pending.erase(m_pending.begin(), m_pending.begin() + static_cast<std::ptrdiff_t>(start));
}

void MelSpectrogram::finish(const Sink& sink)
{
    const uint64_t total = m_samples == 0 ? 0 : 1 + (m_samples + HopSize - 1) / HopSize;
    for(std::size_t start{0}; m_frames < total; start += HopSize) {
        computeFrame(start, sink);
    }
    m_pending.clear();
}

void MelSpectrogram::computeFrame(std::size_t start, const Sink& sink)
{
    for(std::size_t i{0}; i < FrameSize; ++i) {
        m_input[i] = start + i < m_pending.size() ? m_pending[start + i] * m_window[i] : 0.0F;
    }
    computePowerSpectrum();

    Frame frame{};
    for(std::size_t b{0}; b < MelBands; ++b) {
        const Band& band = m_bands[b];
        float energy{0.0F};
        for(std::size_t i{0}; i < band.weights.size(); ++i) {
            energy += band.weights[i] * m_power[band.firstBin + i];
        }
        // Not with log10f(), which recent toolchains take from glibc 2.43.
        frame[b] = static_cast<float>(std::log(1.0 + 10000.0 * static_cast<double>(energy)) * std::numbers::log10e);
    }
    ++m_frames;
    sink(frame);
}

// A real transform of 512 samples through a complex one of 256: even samples
// are the real parts, odd samples the imaginary ones.
void MelSpectrogram::computePowerSpectrum()
{
    constexpr std::size_t Half = FrameSize / 2;
    for(std::size_t i{0}; i < Half; ++i) {
        m_fft[m_bitReversed[i]] = {m_input[2 * i], m_input[2 * i + 1]};
    }
    for(std::size_t size{2}; size <= Half; size *= 2) {
        const std::size_t stride = FrameSize / size;
        for(std::size_t block{0}; block < Half; block += size) {
            for(std::size_t i{0}; i < size / 2; ++i) {
                const auto even             = m_fft[block + i];
                const auto odd              = times(m_fft[block + i + size / 2], m_twiddles[i * stride]);
                m_fft[block + i]            = even + odd;
                m_fft[block + i + size / 2] = even - odd;
            }
        }
    }
    for(std::size_t bin{0}; bin <= Half; ++bin) {
        const auto a    = m_fft[bin % Half];
        const auto b    = std::conj(m_fft[(Half - bin) % Half]);
        const auto even = (a + b) * 0.5F;
        const auto odd  = times((a - b) * 0.5F, {0.0F, -1.0F});
        m_power[bin]    = std::norm(even + times(odd, bin == Half ? std::complex<float>{-1.0F} : m_twiddles[bin]));
    }
}

} // namespace Fooyin::GenreTagger
