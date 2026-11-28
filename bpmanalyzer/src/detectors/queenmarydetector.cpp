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

// Ported from Mixxx (GPL-2.0-or-later): src/analyzer/plugins/
// analyzerqueenmarybeats.cpp, buffering_utils.cpp and src/track/beatutils.cpp.

#include "queenmarydetector.h"

#include <dsp/onsets/DetectionFunction.h>
#include <dsp/tempotracking/TempoTrackV2.h>
#include <maths/MathUtilities.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Fooyin::BpmAnalyzer {

namespace {

//! Detection function step, ~86 steps per second (512 frames at 44.1 kHz).
constexpr float StepSeconds = 0.01161F;
//! FFT bins of at most this width: 1024 frames at 44.1 and 48 kHz.
constexpr int MaximumBinSizeHz = 50;

/*!
 * TempoTrackV2::calculateBeatPeriod() runs its comb filter bank on 512-step
 * frames with a hop of 128 and needs two of them to decode a path; with
 * fewer it leaves every period at zero.
 */
constexpr std::size_t MinDetectionSteps = 512 + 128 + 1;

DFConfig detectionConfig(int stepSize, int windowSize)
{
    // The VAMP beat tracker's defaults, which Mixxx uses.
    DFConfig config;
    config.DFType              = DF_COMPLEXSD;
    config.stepSize            = stepSize;
    config.frameLength         = windowSize;
    config.dbRise              = 3;
    config.adaptiveWhitening   = false;
    config.whiteningRelaxCoeff = -1;
    config.whiteningFloor      = -1;
    return config;
}

// ---- BeatUtils (times in seconds) ----

//! Beat placement tolerance; > 2 detection steps.
constexpr double MaxPhaseError = 0.025;
//! Drift that ends a region, e.g. at an offset shift when the beat instrument changes.
constexpr double MaxPhaseErrorSum = 0.1;
constexpr int MaxOutliers         = 1;
constexpr int MinRegionBeatCount  = 16;

struct ConstRegion
{
    double firstBeat;
    double beatLength;
};

std::vector<ConstRegion> constRegions(const std::vector<double>& beats)
{
    const int count = static_cast<int>(beats.size());
    std::vector<ConstRegion> regions;
    int left  = 0;
    int right = count - 1;
    while(left < count - 1) {
        const double meanLength = (beats[right] - beats[left]) / (right - left);
        int outliers{0};
        double ironed{beats[left]};
        double errorSum{0.0};
        int i = left + 1;
        for(; i <= right; ++i) {
            ironed += meanLength;
            const double error = ironed - beats[i];
            errorSum += error;
            if(std::abs(error) > MaxPhaseError) {
                ++outliers;
                // The first beat must not be an outlier.
                if(outliers > MaxOutliers || i == left + 1) {
                    break;
                }
            }
            if(std::abs(errorSum) > MaxPhaseErrorSum) {
                break;
            }
        }
        if(i > right) {
            // The first and last intervals must not both be corrections in
            // the same direction, which would bend the mean.
            double borderError{0.0};
            if(right > left + 2) {
                const double firstLength = beats[left + 1] - beats[left];
                const double lastLength  = beats[right] - beats[right - 1];
                borderError              = std::abs(firstLength + lastLength - 2.0 * meanLength);
            }
            if(borderError < MaxPhaseError / 2.0) {
                regions.push_back({beats[left], meanLength});
                left  = right;
                right = count - 1;
                continue;
            }
        }
        --right;
    }
    // A final empty region marks the end.
    regions.push_back({beats.back(), 0.0});
    return regions;
}

std::optional<double> trySnap(double minBpm, double centerBpm, double maxBpm, double fraction)
{
    const double snapped = std::round(centerBpm * fraction) / fraction;
    if(snapped > minBpm && snapped < maxBpm) {
        return snapped;
    }
    return {};
}

double roundBpmWithinRange(double minBpm, double centerBpm, double maxBpm)
{
    if(auto bpm = trySnap(minBpm, centerBpm, maxBpm, 1.0)) {
        return *bpm;
    }
    // Half BPM only for slow tempos, where they can be a doubled tempo.
    if(centerBpm < 85.0) {
        if(auto bpm = trySnap(minBpm, centerBpm, maxBpm, 2.0)) {
            return *bpm;
        }
    }
    if(centerBpm > 127.0) {
        if(auto bpm = trySnap(minBpm, centerBpm, maxBpm, 2.0 / 3.0)) {
            return *bpm;
        }
    }
    // Thirds cover 3/2 and 3/4 multipliers, twelfths the other usual ones.
    if(auto bpm = trySnap(minBpm, centerBpm, maxBpm, 3.0)) {
        return *bpm;
    }
    if(auto bpm = trySnap(minBpm, centerBpm, maxBpm, 12.0)) {
        return *bpm;
    }
    return centerBpm;
}

std::optional<double> constBpm(const std::vector<ConstRegion>& regions)
{
    if(regions.size() < 2) {
        return {};
    }
    // The longest region, wherever it is, is taken to have the right tempo.
    std::size_t mid{0};
    double longestLength{0.0};
    double longestBeatLength{0.0};
    for(std::size_t i{0}; i + 1 < regions.size(); ++i) {
        const double length = regions[i + 1].firstBeat - regions[i].firstBeat;
        if(length > longestLength) {
            longestLength     = length;
            longestBeatLength = regions[i].beatLength;
            mid               = i;
        }
    }
    if(longestLength <= 0.0 || longestBeatLength <= 0.0) {
        return {};
    }

    int longestBeats     = static_cast<int>(longestLength / longestBeatLength + 0.5);
    double longestMin    = longestBeatLength - MaxPhaseError / longestBeats;
    double longestMax    = longestBeatLength + MaxPhaseError / longestBeats;
    std::size_t startIdx = mid;

    // Extend it back to an earlier region with a similar tempo and phase.
    for(std::size_t i{0}; i < mid; ++i) {
        const double length = regions[i + 1].firstBeat - regions[i].firstBeat;
        const int beats     = static_cast<int>(length / regions[i].beatLength + 0.5);
        if(beats < MinRegionBeatCount) {
            continue;
        }
        const double thisMin = regions[i].beatLength - MaxPhaseError / beats;
        const double thisMax = regions[i].beatLength + MaxPhaseError / beats;
        if(longestBeatLength > thisMin && longestBeatLength < thisMax) {
            const double newLength = regions[mid + 1].firstBeat - regions[i].firstBeat;
            const double minLength = std::max(longestMin, thisMin);
            const double maxLength = std::min(longestMax, thisMax);
            const int maxBeats     = static_cast<int>(std::round(newLength / minLength));
            const int minBeats     = static_cast<int>(std::round(newLength / maxLength));
            if(minBeats != maxBeats) {
                continue; // ambiguous beat count; try a closer region
            }
            const double newBeatLength = newLength / minBeats;
            if(newBeatLength > longestMin && newBeatLength < longestMax) {
                longestLength     = newLength;
                longestBeatLength = newBeatLength;
                longestBeats      = minBeats;
                longestMin        = longestBeatLength - MaxPhaseError / longestBeats;
                longestMax        = longestBeatLength + MaxPhaseError / longestBeats;
                startIdx          = i;
                break;
            }
        }
    }

    // And forward to a later one.
    for(std::size_t i = regions.size() - 2; i > mid; --i) {
        const double length = regions[i + 1].firstBeat - regions[i].firstBeat;
        const int beats     = static_cast<int>(length / regions[i].beatLength + 0.5);
        if(beats < MinRegionBeatCount) {
            continue;
        }
        const double thisMin = regions[i].beatLength - MaxPhaseError / beats;
        const double thisMax = regions[i].beatLength + MaxPhaseError / beats;
        if(longestBeatLength > thisMin && longestBeatLength < thisMax) {
            const double newLength = regions[i + 1].firstBeat - regions[startIdx].firstBeat;
            const double minLength = std::max(longestMin, thisMin);
            const double maxLength = std::min(longestMax, thisMax);
            const int maxBeats     = static_cast<int>(std::round(newLength / minLength));
            const int minBeats     = static_cast<int>(std::round(newLength / maxLength));
            if(minBeats != maxBeats) {
                continue;
            }
            const double newBeatLength = newLength / minBeats;
            if(newBeatLength > longestMin && newBeatLength < longestMax) {
                longestLength     = newLength;
                longestBeatLength = newBeatLength;
                longestBeats      = minBeats;
                break;
            }
        }
    }

    longestMin = longestBeatLength - MaxPhaseError / longestBeats;
    longestMax = longestBeatLength + MaxPhaseError / longestBeats;
    if(longestMin <= 0.0) {
        return {};
    }
    const double bpm = roundBpmWithinRange(60.0 / longestMax, 60.0 / longestBeatLength, 60.0 / longestMin);
    return std::isfinite(bpm) && bpm > 0.0 ? std::optional{bpm} : std::nullopt;
}

} // namespace

QueenMaryDetector::QueenMaryDetector(int sampleRate, int channels)
    : m_sampleRate{sampleRate}
    , m_channels{channels}
    , m_stepSize{static_cast<int>(static_cast<float>(sampleRate) * StepSeconds)}
    , m_windowSize{MathUtilities::nextPowerOfTwo(sampleRate / MaximumBinSizeHz)}
    , m_window(static_cast<std::size_t>(m_windowSize), 0.0)
    // The first frame is centred in the first window.
    , m_writePosition{static_cast<std::size_t>(m_windowSize) / 2}
{
    if(sampleRate < MinSampleRate || channels < 1 || m_stepSize < 1 || m_stepSize > m_windowSize) {
        throw std::invalid_argument{"unsupported audio format for the Queen Mary detector"};
    }
    m_function = std::make_unique<DetectionFunction>(detectionConfig(m_stepSize, m_windowSize));
}

QueenMaryDetector::~QueenMaryDetector() = default;

void QueenMaryDetector::addSamples(std::span<const float> interleaved)
{
    if(m_finished) {
        return;
    }
    m_mono.clear();
    appendMonoMix(interleaved, m_channels, m_mono);
    process(m_mono.data(), m_mono.size());
}

void QueenMaryDetector::process(const float* mono, std::size_t frames)
{
    const auto window = static_cast<std::size_t>(m_windowSize);
    const auto step   = static_cast<std::size_t>(m_stepSize);
    std::size_t read{0};
    while(read < frames) {
        const std::size_t count = std::min(frames - read, window - m_writePosition);
        for(std::size_t i{0}; i < count; ++i) {
            m_window[m_writePosition + i] = mono ? static_cast<double>(mono[read + i]) : 0.0;
        }
        m_writePosition += count;
        read += count;
        if(m_writePosition == window) {
            m_detection.push_back(m_function->processTimeDomain(m_window.data()));
            std::copy(m_window.begin() + static_cast<std::ptrdiff_t>(step), m_window.end(), m_window.begin());
            m_writePosition -= step;
        }
    }
}

std::optional<double> QueenMaryDetector::finish(const CancelCheck& cancelled)
{
    if(m_finished) {
        return bpmFromBeats(m_beats);
    }
    m_finished = true;
    if(cancelled && cancelled()) {
        return {};
    }

    // Silence after the last frame, enough to analyse the final samples.
    const auto window = static_cast<std::size_t>(m_windowSize);
    process(nullptr, std::max(window - m_writePosition, window / 2 - 1));

    // Trailing silence has no onsets; the first two steps may hold noise
    // detected as an onset (as in the VAMP plugin).
    std::size_t nonZero = m_detection.size();
    while(nonZero > 0 && !(m_detection[nonZero - 1] > 0.0)) {
        --nonZero;
    }
    if(nonZero < 2 + MinDetectionSteps) {
        return {};
    }
    const std::vector<double> df(m_detection.begin() + 2, m_detection.begin() + static_cast<std::ptrdiff_t>(nonZero));
    m_detection = {};

    TempoTrackV2 tracker(static_cast<float>(m_sampleRate), m_stepSize);
    std::vector<double> periods(df.size());
    std::vector<double> tempi;
    tracker.calculateBeatPeriod(df, periods, tempi, 120.0, false);
    if(cancelled && cancelled()) {
        return {};
    }

    std::vector<double> steps;
    tracker.calculateBeats(df, periods, steps, 0.9, 4.0);

    // Detection value k is centred on frame k·step; the first two were
    // dropped above. The complex spectral difference reacts about one step
    // before an onset reaches the window centre (measured on click tracks),
    // and a beat lies between two steps.
    m_beats.reserve(steps.size());
    for(const double beat : steps) {
        m_beats.push_back(((beat + 1.0) * m_stepSize + m_stepSize / 2) / static_cast<double>(m_sampleRate));
    }
    return bpmFromBeats(m_beats);
}

std::vector<double> QueenMaryDetector::beats() const
{
    return m_beats;
}

std::optional<double> QueenMaryDetector::bpmFromBeats(const std::vector<double>& beats)
{
    if(beats.size() < 2 || !std::ranges::is_sorted(beats) || beats.front() >= beats.back()) {
        return {};
    }
    if(std::ranges::adjacent_find(beats) != beats.end()) {
        return {}; // regions need strictly increasing beats
    }
    if(beats.size() < static_cast<std::size_t>(MinRegionBeatCount)) {
        return 60.0 * static_cast<double>(beats.size() - 1) / (beats.back() - beats.front());
    }
    return constBpm(constRegions(beats));
}

} // namespace Fooyin::BpmAnalyzer
