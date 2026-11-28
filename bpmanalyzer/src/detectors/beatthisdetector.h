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

#include "beatthis/resampler.h"

namespace Fooyin::BpmAnalyzer {

/*!
 * Beat This! (small0; Foscarin, Schlüter, Widmer, ISMIR 2024): the mono mix
 * resampled to 22050 Hz, a log-mel spectrogram, the neural beat tracker in
 * passes of 30 s, the minimal postprocessor, and the tempo of the beats.
 */
class BeatThisDetector : public TempoDetector
{
public:
    static constexpr int MinSampleRate = 8000;

    BeatThisDetector(int sampleRate, int channels);

    void addSamples(std::span<const float> interleaved) override;
    [[nodiscard]] std::optional<double> finish(const CancelCheck& cancelled) override;
    [[nodiscard]] std::vector<double> beats() const override;

    /*!
     * Spectrogram frames analysed of @p frames: whole, unless the last model
     * pass would add at most 7.4 s (372 frames) to the others, which are then
     * analysed alone (60 s takes two passes instead of three).
     */
    [[nodiscard]] static std::size_t analysedFrames(std::size_t frames);

private:
    int m_channels;
    BeatThis::Resampler m_resampler;
    std::vector<float> m_mono;
    std::vector<float> m_samples; //!< 22050 Hz
    std::vector<double> m_beats;
    bool m_finished{false};
};

} // namespace Fooyin::BpmAnalyzer
