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

namespace Fooyin::BpmAnalyzer {

/*!
 * Queen Mary qm-dsp beat tracker, as Mixxx runs it.
 */
class QueenMaryDetector : public TempoDetector
{
public:
    static constexpr int MinSampleRate = 8000;

    QueenMaryDetector(int sampleRate, int channels);
    ~QueenMaryDetector() override;

    void addSamples(std::span<const float> interleaved) override;
    [[nodiscard]] std::optional<double> finish(const CancelCheck& cancelled) override;
    [[nodiscard]] std::vector<double> beats() const override;

    //! Tempo of beat times in seconds (Mixxx's BeatUtils::calculateBpm()).
    [[nodiscard]] static std::optional<double> bpmFromBeats(const std::vector<double>& beats);
};

} // namespace Fooyin::BpmAnalyzer
