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

#include <cstdint>
#include <span>
#include <vector>

namespace Fooyin::BpmAnalyzer::BeatThis {

/*!
 * Streaming windowed-sinc resampler between any two rates, matched to
 * soxr's default (HQ) quality as beat_this uses it: zero delay, flat to
 * 91% of the lower Nyquist frequency, ~100 dB stopband from that Nyquist
 * frequency, and floor(n·out/in + ½) output samples for n input samples.
 * Equal rates pass the samples through unchanged.
 */
class Resampler
{
public:
    Resampler(int inRate, int outRate);

    //! Appends the output samples that @p input completes to @p output.
    void process(std::span<const float> input, std::vector<float>& output);
    //! Appends the remaining output samples (the input ends in silence).
    void finish(std::vector<float>& output);

    //! Output samples for @p inputFrames input samples.
    [[nodiscard]] int64_t outputLength(int64_t inputFrames) const;

private:
    int64_t m_up{1};
    int64_t m_down{1};
};

} // namespace Fooyin::BpmAnalyzer::BeatThis
