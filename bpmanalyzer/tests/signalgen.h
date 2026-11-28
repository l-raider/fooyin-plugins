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

// Test signals shared by the worker and detector tests.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <random>
#include <vector>

namespace Fooyin::BpmAnalyzer::TestSupport {

//! Appends `seconds` of decaying noise-burst clicks at `bpm` (mono float).
inline void appendClicks(std::vector<float>& out, int sampleRate, double seconds, double bpm, double jitterSec = 0.0,
                         unsigned seed = 1)
{
    std::mt19937 rng{seed};
    std::uniform_real_distribution<float> noise{-1.0F, 1.0F};
    std::uniform_real_distribution<double> jitter{-jitterSec, jitterSec};

    const auto start  = out.size();
    const auto frames = static_cast<size_t>(seconds * sampleRate);
    out.resize(start + frames, 0.0F);

    const double period    = 60.0 / bpm;
    const auto clickFrames = static_cast<size_t>(0.03 * sampleRate);
    for(double t = 0.0; t < seconds; t += period) {
        const double when = std::max(0.0, t + (jitterSec > 0.0 ? jitter(rng) : 0.0));
        const auto at     = static_cast<size_t>(when * sampleRate);
        for(size_t i = 0; i < clickFrames && at + i < frames; ++i) {
            const float env = std::exp(-static_cast<float>(i) / (0.005F * static_cast<float>(sampleRate)));
            out[start + at + i] += 0.8F * env * noise(rng);
        }
    }
}

//! `seconds` of clicks at `bpm`, mono.
inline std::vector<float> clicks(int sampleRate, double seconds, double bpm)
{
    std::vector<float> out;
    appendClicks(out, sampleRate, seconds, bpm);
    return out;
}

//! Copies a mono signal to `channels` interleaved channels, scaled per channel.
inline std::vector<float> interleave(const std::vector<float>& mono, int channels)
{
    std::vector<float> out(mono.size() * static_cast<size_t>(channels));
    for(size_t i{0}; i < mono.size(); ++i) {
        for(int c{0}; c < channels; ++c) {
            out[i * static_cast<size_t>(channels) + static_cast<size_t>(c)]
                = mono[i] * (1.0F - 0.1F * static_cast<float>(c % 4));
        }
    }
    return out;
}

} // namespace Fooyin::BpmAnalyzer::TestSupport
