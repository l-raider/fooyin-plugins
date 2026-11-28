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

#include "tempodetector.h"

class DetectionFunction;

namespace Fooyin::BpmAnalyzer {

/*!
 * Queen Mary qm-dsp beat tracker, run as Mixxx's AnalyzerQueenMaryBeats
 * does (GPL-2.0-or-later): a complex spectral difference onset function at
 * ~86 steps per second on the mono mix at the native rate, TempoTrackV2's
 * comb filter bank and Viterbi decoding for the beat period, its dynamic
 * programme for the beats, and Mixxx's BeatUtils for one tempo from them.
 */
class QueenMaryDetector : public TempoDetector
{
public:
    static constexpr int MinSampleRate = 8000;

    QueenMaryDetector(int sampleRate, int channels);
    ~QueenMaryDetector() override;

    QueenMaryDetector(const QueenMaryDetector&)            = delete;
    QueenMaryDetector& operator=(const QueenMaryDetector&) = delete;

    void addSamples(std::span<const float> interleaved) override;
    [[nodiscard]] std::optional<double> finish(const CancelCheck& cancelled) override;
    [[nodiscard]] std::vector<double> beats() const override;

    /*!
     * Tempo of beat times in seconds, as Mixxx's BeatUtils::calculateBpm():
     * the longest region of near-constant beat spacing, extended by regions
     * of the same tempo and phase, rounded to a plausible value within the
     * tolerance. Fewer than 16 beats give the average spacing.
     */
    [[nodiscard]] static std::optional<double> bpmFromBeats(const std::vector<double>& beats);

private:
    void process(const float* mono, std::size_t frames);

    int m_sampleRate;
    int m_channels;
    int m_stepSize;
    int m_windowSize;
    std::unique_ptr<DetectionFunction> m_function;
    std::vector<double> m_window;
    std::size_t m_writePosition;
    std::vector<double> m_detection;
    std::vector<float> m_mono;
    std::vector<double> m_beats;
    bool m_finished{false};
};

} // namespace Fooyin::BpmAnalyzer
