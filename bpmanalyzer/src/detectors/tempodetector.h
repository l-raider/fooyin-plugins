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

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace Fooyin::BpmAnalyzer {

//! Tempo detection algorithm. The values are stored in the settings.
enum class BpmAlgorithm : int
{
    SoundTouch = 0,
    QueenMary  = 1,
    BeatThis   = 2,
};

/*!
 * One tempo analysis of one track. Created per track, used on one thread;
 * different instances may run on different threads at the same time.
 */
class TempoDetector
{
public:
    //! Returns true when the analysis should stop; an empty function never stops.
    using CancelCheck = std::function<bool()>;

    virtual ~TempoDetector() = default;

    /*!
     * Interleaved float samples at the rate and channel count the detector
     * was made for. Only whole frames are used; non-finite samples count as
     * silence.
     */
    virtual void addSamples(std::span<const float> interleaved) = 0;

    /*!
     * Tempo in BPM, or nullopt when none was found or @p cancelled returned
     * true. May throw std::exception; the worker catches it.
     */
    [[nodiscard]] virtual std::optional<double> finish(const CancelCheck& cancelled = {}) = 0;

    //! Beat times in seconds after finish(), for detectors that track beats.
    [[nodiscard]] virtual std::vector<double> beats() const
    {
        return {};
    }
};

//! Lowest sample rate @p algorithm accepts.
[[nodiscard]] int minimumSampleRate(BpmAlgorithm algorithm);

/*!
 * A detector for @p sampleRate and @p channels. Throws std::invalid_argument
 * for a rate below minimumSampleRate() or a channel count below one.
 */
[[nodiscard]] std::unique_ptr<TempoDetector> makeDetector(BpmAlgorithm algorithm, int sampleRate, int channels);

/*!
 * Appends the channel average of each whole frame in @p interleaved to
 * @p mono; non-finite samples count as zero.
 */
void appendMonoMix(std::span<const float> interleaved, int channels, std::vector<float>& mono);

} // namespace Fooyin::BpmAnalyzer
