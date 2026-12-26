/*
 * Fooyin Key Analyzer Plugin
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

// Test signals shared by the detector, worker and dialog tests.

#include "musicalkey.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <vector>

namespace Fooyin::KeyAnalyzer::TestSupport {

/*!
 * A mono I-IV-V-I cadence in @p key, repeated for @p seconds: two seconds per
 * chord, with the root doubled in the bass and three harmonics per note.
 */
inline std::vector<float> cadence(MusicalKey key, int sampleRate, double seconds)
{
    constexpr double ChordSeconds = 2.0;
    const auto frames             = static_cast<std::size_t>(seconds * sampleRate);
    const auto chordFrames        = static_cast<std::size_t>(ChordSeconds * sampleRate);
    std::vector<float> out(frames);
    std::vector<double> fade(chordFrames);
    for(std::size_t i{0}; i < chordFrames; ++i) {
        fade[i] = std::exp(-1.5 * static_cast<double>(i) / sampleRate);
    }
    for(std::size_t start{0}; start < frames; start += chordFrames) {
        static constexpr std::array Roots{0, 5, 7, 0};
        const std::size_t step = start / chordFrames % Roots.size();
        // The dominant is a major chord in minor keys too.
        const int third         = key.isMajor() || step == 2 ? 4 : 3;
        const int root          = 48 + key.tonic() + Roots.at(step);
        const std::size_t count = std::min(chordFrames, frames - start);
        for(const int note : {root - 12, root, root + third, root + 7}) {
            for(int harmonic{1}; harmonic <= 3; ++harmonic) {
                const double frequency = 440.0 * std::pow(2.0, (note - 69) / 12.0) * harmonic;
                const double phaseStep = 2.0 * std::numbers::pi * frequency / sampleRate;
                // sin(n·x) from its two predecessors: much faster than calling sin().
                const double factor = 2.0 * std::cos(phaseStep);
                double previous     = -std::sin(phaseStep);
                double current{0.0};
                for(std::size_t i{0}; i < count; ++i) {
                    out[start + i] += static_cast<float>(0.1 / harmonic * fade[i] * current);
                    const double next = factor * current - previous;
                    previous          = current;
                    current           = next;
                }
            }
        }
    }
    return out;
}

inline std::vector<float> silence(int sampleRate, double seconds)
{
    return std::vector<float>(static_cast<std::size_t>(seconds * sampleRate), 0.0F);
}

//! White noise with an RMS of @p dbfs.
inline std::vector<float> noise(int sampleRate, double seconds, double dbfs)
{
    // Uniform noise between -a and a has an RMS of a / sqrt(3).
    const double amplitude = std::sqrt(3.0) * std::pow(10.0, dbfs / 20.0);
    std::vector<float> out(static_cast<std::size_t>(seconds * sampleRate));
    uint32_t state{1};
    for(float& sample : out) {
        state  = state * 1664525U + 1013904223U;
        sample = static_cast<float>(amplitude * (static_cast<double>(state) / 2147483648.0 - 1.0));
    }
    return out;
}

inline std::vector<float> joined(std::vector<float> first, const std::vector<float>& second)
{
    first.insert(first.end(), second.begin(), second.end());
    return first;
}

//! Copies a mono signal to @p channels interleaved channels, scaled per channel.
inline std::vector<float> interleave(const std::vector<float>& mono, int channels)
{
    std::vector<float> out;
    out.reserve(mono.size() * static_cast<std::size_t>(channels));
    for(const float sample : mono) {
        for(int c{0}; c < channels; ++c) {
            out.push_back(sample * (1.0F - 0.1F * static_cast<float>(c % 4)));
        }
    }
    return out;
}

} // namespace Fooyin::KeyAnalyzer::TestSupport
