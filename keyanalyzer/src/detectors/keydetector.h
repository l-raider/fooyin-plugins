/*
 * Fooyin Key Analyzer Plugin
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

#include "musicalkey.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace Fooyin::KeyAnalyzer {

//! Key detection algorithm. The values are stored in the settings.
enum class KeyAlgorithm : int
{
    KeyFinder = 0,
    QueenMary = 1,
};

/*!
 * One key analysis of one track. Created per track, used on one thread;
 * different instances may run on different threads at the same time.
 */
class KeyDetector
{
public:
    //! Returns true when the analysis should stop; an empty function never stops.
    using CancelCheck = std::function<bool()>;

    virtual ~KeyDetector() = default;

    /*!
     * Interleaved float samples at the rate and channel count the detector
     * was made for. Only whole frames are used; non-finite samples count as
     * silence.
     */
    virtual void addSamples(std::span<const float> interleaved) = 0;

    /*!
     * The key, or nullopt when less than MinAudibleSeconds were louder than
     * SilenceDbfs or @p cancelled returned true. Anything louder gets a key,
     * also noise and drums. May throw std::exception.
     */
    [[nodiscard]] virtual std::optional<MusicalKey> finish(const CancelCheck& cancelled = {}) = 0;
};

//! Audio below this level (RMS of the mono mix) is silence: both algorithms name a key for it too.
constexpr double SilenceDbfs = -70.0;
//! Shortest audible time a key is reported for.
constexpr int MinAudibleSeconds = 1;

//! True when the RMS of @p mono is above SilenceDbfs.
[[nodiscard]] bool isAudible(std::span<const double> mono);

//! Measures how much of a signal is audible, in blocks of about 0.7 s.
class AudibleTime
{
public:
    explicit AudibleTime(int sampleRate);

    void add(std::span<const double> mono);
    //! Counts the last, partial block. No samples may be added after this.
    void finish();
    //! True after at least MinAudibleSeconds of audible blocks.
    [[nodiscard]] bool isEnough() const;

private:
    void endBlock();

    uint64_t m_blockFrames;
    uint64_t m_neededFrames;
    double m_energy{0.0};
    uint64_t m_frames{0};
    uint64_t m_audibleFrames{0};
};

//! Lowest sample rate @p algorithm accepts.
[[nodiscard]] int minimumSampleRate(KeyAlgorithm algorithm);

/*!
 * A detector for @p sampleRate and @p channels. Throws std::invalid_argument
 * for a rate below minimumSampleRate() or a channel count below one.
 */
[[nodiscard]] std::unique_ptr<KeyDetector> makeDetector(KeyAlgorithm algorithm, int sampleRate, int channels);

/*!
 * Appends the channel average of each whole frame in @p interleaved to
 * @p mono; non-finite samples count as zero.
 */
void appendMonoMix(std::span<const float> interleaved, int channels, std::vector<double>& mono);

} // namespace Fooyin::KeyAnalyzer
