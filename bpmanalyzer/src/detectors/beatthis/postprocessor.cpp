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

// beat_this/model/postprocessor.py (minimal), MIT licence, CPJKU.

#include "postprocessor.h"

#include <algorithm>
#include <cmath>

namespace Fooyin::BpmAnalyzer::BeatThis {

namespace {

//! max_pool1d(kernel 7, stride 1, padding 3) neighbourhood.
constexpr std::size_t PoolRadius = 3;
//! Intervals this far from the median are missed or extra beats.
constexpr double IntervalTolerance = 0.1;
constexpr std::size_t MinBeats     = 4;

std::vector<std::size_t> peakFrames(std::span<const float> logits)
{
    std::vector<std::size_t> peaks;
    const std::size_t n = logits.size();
    for(std::size_t t{0}; t < n; ++t) {
        const std::size_t first = t >= PoolRadius ? t - PoolRadius : 0;
        const std::size_t last  = std::min(n - 1, t + PoolRadius);
        const float top         = *std::max_element(logits.begin() + static_cast<std::ptrdiff_t>(first),
                                                    logits.begin() + static_cast<std::ptrdiff_t>(last) + 1);
        // Frames below their neighbourhood's maximum are masked to -1000, then
        // only logits above 0 (probability above 0.5) remain.
        if(logits[t] == top && logits[t] > 0.0F) {
            peaks.push_back(t);
        }
    }
    return peaks;
}

std::vector<double> toSeconds(std::vector<double> frames)
{
    for(double& frame : frames) {
        frame /= FramesPerSecond;
    }
    return frames;
}

} // namespace

std::vector<double> deduplicatePeaks(std::span<const std::size_t> peaks)
{
    std::vector<double> result;
    if(peaks.empty()) {
        return result;
    }
    double mean = static_cast<double>(peaks.front());
    double count{1.0};
    for(const std::size_t peak : peaks.subspan(1)) {
        const auto frame = static_cast<double>(peak);
        if(frame - mean <= 1.0) {
            count += 1.0;
            mean += (frame - mean) / count;
        }
        else {
            result.push_back(mean);
            mean  = frame;
            count = 1.0;
        }
    }
    result.push_back(mean);
    return result;
}

BeatTimes postprocess(std::span<const float> logits, std::size_t frames)
{
    BeatTimes times;
    if(frames == 0 || logits.size() < 2 * frames) {
        return times;
    }
    times.beats     = toSeconds(deduplicatePeaks(peakFrames(logits.first(frames))));
    times.downbeats = toSeconds(deduplicatePeaks(peakFrames(logits.subspan(frames, frames))));

    // Each downbeat moves to its nearest beat (the first of two equally near).
    if(!times.beats.empty()) {
        for(double& downbeat : times.downbeats) {
            const auto nearest = std::ranges::min_element(
                times.beats, {}, [downbeat](double beat) { return std::abs(beat - downbeat); });
            downbeat = *nearest;
        }
    }
    std::ranges::sort(times.downbeats);
    const auto [first, last] = std::ranges::unique(times.downbeats);
    times.downbeats.erase(first, last);
    return times;
}

std::optional<double> tempoFromBeats(std::span<const double> beats)
{
    if(beats.size() < MinBeats) {
        return {};
    }
    std::vector<double> intervals(beats.size() - 1);
    for(std::size_t i{0}; i + 1 < beats.size(); ++i) {
        intervals[i] = beats[i + 1] - beats[i];
    }
    std::vector<double> sorted = intervals;
    std::ranges::sort(sorted);
    const std::size_t mid = sorted.size() / 2;
    const double median   = sorted.size() % 2 == 1 ? sorted[mid] : (sorted[mid - 1] + sorted[mid]) / 2.0;
    if(!(median > 0.0)) {
        return {};
    }

    double sum{0.0};
    std::size_t count{0};
    for(const double interval : intervals) {
        if(std::abs(interval - median) <= IntervalTolerance * median) {
            sum += interval;
            ++count;
        }
    }
    if(count + 1 < MinBeats) {
        return {};
    }
    const double tempo = 60.0 * static_cast<double>(count) / sum;
    return std::isfinite(tempo) ? std::optional{tempo} : std::nullopt;
}

} // namespace Fooyin::BpmAnalyzer::BeatThis
