/*
 * Fooyin Fake Bitrate Detector Plugin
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

#include "analysis/trackanalyzer.h"
#include "scan/trackpcmreader.h"
#include "scan/trackresult.h"

#include <core/engine/audioformat.h>
#include <core/track.h>

#include <memory>
#include <optional>

namespace Fooyin {
class AudioBuffer;
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::FakeBitrate {

class CancellationToken;
struct FakeBitrateSettings;

struct ScanOptions
{
    AnalysisOptions analysis;
    std::optional<SampledReading> sampled;  ///< nullopt = full track
    bool skipTagged{false};
    QString tagField;

    [[nodiscard]] static ScanOptions fromSettings(const FakeBitrateSettings& settings);
};

//! What the container claims, from fooyin's track metadata plus the decoded format.
[[nodiscard]] StreamInfo streamInfoFor(const Track& track, const AudioFormat& decoded);

//! Short format label for the results table, e.g. "FLAC 24/96" or "MP3 · 320 kbps".
[[nodiscard]] QString describeFormat(const Track& track, const StreamInfo& stream);

/*!
 * Feeds one decoded buffer to the analyzer: integer formats also go to the
 * bit-depth check, everything is converted to float for the spectrum.
 * Returns false when the format cannot be converted.
 */
bool feedBuffer(TrackAnalyzer& analyzer, const AudioBuffer& buffer);

/*!
 * Analyses one track. Thread-safe: every call owns its decoder and analysis
 * state; the only shared object is the (thread-safe) AudioLoader.
 */
class FakeBitrateWorker
{
public:
    explicit FakeBitrateWorker(std::shared_ptr<AudioLoader> audioLoader);

    [[nodiscard]] TrackResult analyse(const Track& track, const ScanOptions& options, CancellationToken& token) const;

private:
    std::shared_ptr<AudioLoader> m_audioLoader;
};

} // namespace Fooyin::FakeBitrate
