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

#include <memory>

namespace soundtouch {
class BPMDetect;
} // namespace soundtouch

namespace Fooyin::BpmAnalyzer {

/*!
 * SoundTouch's BPMDetect: autocorrelation of the decimated beat envelope.
 * Reports getBpm(); its beat list is not used (it includes weak spurious
 * beats about 120 ms apart).
 */
class SoundTouchDetector : public TempoDetector
{
public:
    //! BPMDetect throws below this rate.
    static constexpr int MinSampleRate = 8000;

    SoundTouchDetector(int sampleRate, int channels);
    ~SoundTouchDetector() override;

    void addSamples(std::span<const float> interleaved) override;
    [[nodiscard]] std::optional<double> finish(const CancelCheck& cancelled) override;

private:
    int m_channels;
    std::unique_ptr<soundtouch::BPMDetect> m_detect;
    std::vector<float> m_scratch;
};

} // namespace Fooyin::BpmAnalyzer
