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

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace Fooyin::BpmAnalyzer::BeatThis {

constexpr double FramesPerSecond = 50.0;

/*!
 * beat_this's deduplicate_peaks(width=1): runs of peak frames each at most
 * one frame from the running mean of the run become that mean.
 */
[[nodiscard]] std::vector<double> deduplicatePeaks(std::span<const std::size_t> peaks);

struct BeatTimes
{
    std::vector<double> beats;     //!< seconds
    std::vector<double> downbeats; //!< seconds, each on its nearest beat
};

/*!
 * beat_this's minimal postprocessor on Model::logits() output (beat logits,
 * then downbeat logits): frames that are the maximum of their 7-frame
 * neighbourhood with a logit above 0, deduplicated, at 50 frames per second.
 */
[[nodiscard]] BeatTimes postprocess(std::span<const float> logits, std::size_t frames);

/*!
 * Tempo of beat times: 60 over the mean of the intervals within 10% of the
 * median interval (the mean undoes the 20 ms frame quantisation; the gate
 * drops missed and extra beats). Needs four beats.
 */
[[nodiscard]] std::optional<double> tempoFromBeats(std::span<const double> beats);

} // namespace Fooyin::BpmAnalyzer::BeatThis
