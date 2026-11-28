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

// Integer-only drum and bass loop, bit-identical to synth_loop() in
// tools/beatthis/synth.py, which generated the Beat This! reference data.
// Only non-negative values are divided (Python floors, C++ truncates).

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace Fooyin::BpmAnalyzer::TestSupport {

namespace SynthDetail {
inline int64_t mulDiv(int64_t value, int64_t mul, int64_t div)
{
    const int64_t q = (std::abs(value) * mul) / div;
    return value < 0 ? -q : q;
}

inline int64_t triangle(uint32_t phase)
{
    const int64_t p = phase >> 16;
    return p < 32768 ? p - 16384 : 49151 - p;
}
} // namespace SynthDetail

inline std::vector<int16_t> synthLoop(int sampleRate, int64_t frames, int64_t bpmX100, uint32_t seed = 1)
{
    using namespace SynthDetail;
    const int64_t rate     = sampleRate;
    const int64_t period   = rate * 6000 / bpmX100;
    const int64_t kickLen  = rate / 8;
    const int64_t snareLen = rate / 10;
    const int64_t hatLen   = rate / 50;
    const int64_t half     = period / 2;
    constexpr int64_t Notes[4]{55, 55, 73, 65};

    uint32_t state{seed};
    uint32_t kickPhase{0};
    uint32_t bassPhase{0};
    std::vector<int16_t> out;
    out.reserve(static_cast<std::size_t>(frames));
    for(int64_t n{0}; n < frames; ++n) {
        const int64_t beat    = n / period;
        const int64_t pos     = n % period;
        const int64_t barBeat = beat % 4;
        state                 = state * 1664525U + 1013904223U;
        const int64_t noise   = static_cast<int64_t>((state >> 16) & 0xFFFFU) - 32768;
        int64_t s{0};
        if(pos == 0) {
            kickPhase = 0;
        }
        if((barBeat == 0 || barBeat == 2) && pos < kickLen) {
            const int64_t env = (kickLen - pos) * 1024 / kickLen;
            const auto inc    = static_cast<uint64_t>((60 * 1024 + env * 120) << 32) / static_cast<uint64_t>(1024 * rate);
            kickPhase += static_cast<uint32_t>(inc);
            s += mulDiv(triangle(kickPhase), env, 1024);
        }
        if((barBeat == 1 || barBeat == 3) && pos < snareLen) {
            const int64_t env = (snareLen - pos) * 1024 / snareLen;
            s += mulDiv(noise, env, 4096);
        }
        const int64_t hatPos = pos < half ? pos : pos - half;
        if(hatPos < hatLen) {
            const int64_t env = (hatLen - hatPos) * 1024 / hatLen;
            s += mulDiv(noise, env, 16384);
        }
        const int64_t note = Notes[(beat / 4) % 4];
        bassPhase += static_cast<uint32_t>(static_cast<uint64_t>(note << 32) / static_cast<uint64_t>(rate));
        s += mulDiv(triangle(bassPhase), 1, 4);
        out.push_back(static_cast<int16_t>(std::clamp<int64_t>(s, -32768, 32767)));
    }
    return out;
}

//! The loop as float samples (int16 / 32768, exact).
inline std::vector<float> synthLoopFloat(int sampleRate, int64_t frames, int64_t bpmX100, uint32_t seed = 1)
{
    const auto pcm = synthLoop(sampleRate, frames, bpmX100, seed);
    std::vector<float> out(pcm.size());
    std::ranges::transform(pcm, out.begin(), [](int16_t s) { return static_cast<float>(s) / 32768.0F; });
    return out;
}

} // namespace Fooyin::BpmAnalyzer::TestSupport
