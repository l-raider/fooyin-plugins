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

#include "resampler.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace Fooyin::BpmAnalyzer::BeatThis {

namespace {

// Kaiser-windowed sinc with soxr's HQ specification, relative to the lower
// of the two Nyquist frequencies: passband to 0.913, stopband from 1.0,
// 20-bit precision (~125 dB). For 48 → 22.05 kHz soxr measures −0.008 dB at
// 10 kHz, −3.7 dB at 10.5 kHz and −104 dB at 11 kHz; this kernel matches its
// output on the test loop at 62 dB SNR.
constexpr double CutoffFraction     = (0.913 + 1.0) / 2.0;
constexpr double TransitionFraction = 1.0 - 0.913;
constexpr double StopbandDb         = 125.0;

//! Phases tabulated at most; other phases interpolate linearly between two rows.
constexpr int64_t MaxPhases = 1024;

//! Input samples dropped from the buffer at once.
constexpr int64_t CompactThreshold = 65536;

double besselI0(double x)
{
    double sum{1.0};
    double term{1.0};
    const double half = x / 2.0;
    for(int k{1}; k < 64; ++k) {
        term *= (half / k) * (half / k);
        sum += term;
        if(term < sum * 1e-17) {
            break;
        }
    }
    return sum;
}

#if defined(__GNUC__)
using V8 = float __attribute__((vector_size(32)));
#if defined(__x86_64__) && !defined(__clang__)
#define BEATTHIS_RESAMPLER_KERNEL __attribute__((target_clones("arch=x86-64-v3", "default")))
#else
#define BEATTHIS_RESAMPLER_KERNEL
#endif

//! Σ a[i]·b[i] for i < n (n a multiple of 8).
BEATTHIS_RESAMPLER_KERNEL float dot(const float* a, const float* b, std::size_t n)
{
    V8 acc0{};
    V8 acc1{};
    std::size_t i{0};
    for(; i + 16 <= n; i += 16) {
        V8 a0;
        V8 a1;
        V8 b0;
        V8 b1;
        std::memcpy(&a0, a + i, sizeof(V8));
        std::memcpy(&a1, a + i + 8, sizeof(V8));
        std::memcpy(&b0, b + i, sizeof(V8));
        std::memcpy(&b1, b + i + 8, sizeof(V8));
        acc0 += a0 * b0;
        acc1 += a1 * b1;
    }
    for(; i < n; i += 8) {
        V8 a0;
        V8 b0;
        std::memcpy(&a0, a + i, sizeof(V8));
        std::memcpy(&b0, b + i, sizeof(V8));
        acc0 += a0 * b0;
    }
    const V8 acc = acc0 + acc1;
    float sum{0.0F};
    for(int k{0}; k < 8; ++k) {
        sum += acc[k];
    }
    return sum;
}
#else
float dot(const float* a, const float* b, std::size_t n)
{
    float sum{0.0F};
    for(std::size_t i{0}; i < n; ++i) {
        sum += a[i] * b[i];
    }
    return sum;
}
#endif

} // namespace

Resampler::Resampler(int inRate, int outRate)
{
    if(inRate <= 0 || outRate <= 0) {
        throw std::invalid_argument{"invalid resampler rates"};
    }
    const int64_t divisor = std::gcd(inRate, outRate);
    m_up                  = outRate / divisor;
    m_down                = inRate / divisor;
    if(m_up == m_down) {
        return;
    }

    const double lower      = std::min(inRate, outRate);
    const double cutoffHz   = CutoffFraction * lower / 2.0;
    const double deltaOmega = 2.0 * std::numbers::pi * (TransitionFraction / 2.0);
    const double beta       = 0.1102 * (StopbandDb - 8.7);
    const double length     = (StopbandDb - 8.0) / (2.285 * deltaOmega); // taps at the lower rate
    // Half the kernel, in input samples.
    const double halfWidth = length / 2.0 * inRate / lower;

    m_half     = static_cast<int64_t>(std::ceil(halfWidth)) + 1;
    const auto taps = static_cast<std::size_t>(2 * m_half);
    // Padded to whole vectors; the extra coefficients are zero.
    m_taps     = (taps + 7) / 8 * 8;
    m_phases   = std::min(m_up, MaxPhases);
    m_table.assign(static_cast<std::size_t>(m_phases + 1) * m_taps, 0.0F);

    const double scale = 2.0 * cutoffHz / inRate; // sinc bandwidth per input sample
    const double norm  = besselI0(beta);
    for(int64_t p{0}; p <= m_phases; ++p) {
        const double fraction = static_cast<double>(p) / static_cast<double>(m_phases);
        float* row            = m_table.data() + static_cast<std::size_t>(p) * m_taps;
        for(std::size_t t{0}; t < taps; ++t) {
            // Tap t reads input base - half + 1 + t for the output at base + fraction.
            const double d = static_cast<double>(t) - static_cast<double>(m_half - 1) - fraction;
            const double u = d / halfWidth;
            if(std::abs(u) >= 1.0) {
                continue;
            }
            const double x    = scale * d;
            const double sinc = x == 0.0 ? 1.0 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
            row[t]            = static_cast<float>(scale * sinc * besselI0(beta * std::sqrt(1.0 - u * u)) / norm);
        }
    }

    // Silence before the first sample.
    m_bufferStart = -m_half;
    m_buffer.assign(static_cast<std::size_t>(m_half), 0.0F);
    m_coefficients.resize(m_taps);
}

int64_t Resampler::outputLength(int64_t inputFrames) const
{
    // floor(n·up/down + 1/2), as soxr.
    return (2 * inputFrames * m_up + m_down) / (2 * m_down);
}

void Resampler::process(std::span<const float> input, std::vector<float>& output)
{
    m_inputFrames += static_cast<int64_t>(input.size());
    if(m_up == m_down) {
        output.insert(output.end(), input.begin(), input.end());
        return;
    }
    m_buffer.insert(m_buffer.end(), input.begin(), input.end());
    produce(output, std::numeric_limits<int64_t>::max());
}

void Resampler::finish(std::vector<float>& output)
{
    if(m_up == m_down || m_finished) {
        return;
    }
    m_finished = true;
    // Silence after the last sample, enough for the last output's (padded) taps.
    const int64_t total = outputLength(m_inputFrames);
    const int64_t lastBase = (total > 0 ? (total - 1) * m_down / m_up : 0);
    const int64_t needed   = lastBase - m_half + 1 + static_cast<int64_t>(m_taps)
                         - (m_bufferStart + static_cast<int64_t>(m_buffer.size()));
    if(needed > 0) {
        m_buffer.insert(m_buffer.end(), static_cast<std::size_t>(needed), 0.0F);
    }
    produce(output, total);
}

void Resampler::produce(std::vector<float>& output, int64_t limit)
{
    const int64_t available = m_bufferStart + static_cast<int64_t>(m_buffer.size());
    const auto taps         = static_cast<int64_t>(m_taps);
    // Output m_produced lies at input position m_base + m_phase / up. Its
    // taps, including the zero padding taps, must all be buffered: the same
    // arithmetic for every output, whatever the block sizes.
    while(m_produced < limit && m_base - m_half + 1 + taps <= available) {
        const float* in = m_buffer.data() + (m_base - m_half + 1 - m_bufferStart);
        const float* coefficients{nullptr};
        if(m_phases == m_up) {
            coefficients = m_table.data() + static_cast<std::size_t>(m_phase) * m_taps;
        }
        else {
            // Linear interpolation between the two nearest tabulated phases.
            const double position = static_cast<double>(m_phase) * static_cast<double>(m_phases) / m_up;
            const auto row        = static_cast<std::size_t>(position);
            const auto weight     = static_cast<float>(position - static_cast<double>(row));
            const float* a        = m_table.data() + row * m_taps;
            const float* b        = a + m_taps;
            for(std::size_t t{0}; t < m_taps; ++t) {
                m_coefficients[t] = a[t] + weight * (b[t] - a[t]);
            }
            coefficients = m_coefficients.data();
        }
        output.push_back(dot(coefficients, in, m_taps));

        ++m_produced;
        m_phase += m_down;
        m_base += m_phase / m_up;
        m_phase %= m_up;
    }

    // Drop input no later output reads.
    const int64_t oldest = m_base - m_half + 1;
    if(oldest - m_bufferStart > CompactThreshold) {
        const int64_t drop = oldest - m_bufferStart;
        m_buffer.erase(m_buffer.begin(), m_buffer.begin() + static_cast<std::ptrdiff_t>(drop));
        m_bufferStart += drop;
    }
}

} // namespace Fooyin::BpmAnalyzer::BeatThis
