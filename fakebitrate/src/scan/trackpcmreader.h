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

#include <core/engine/audioformat.h>
#include <core/engine/audioloader.h>
#include <core/track.h>

#include <QString>

#include <expected>
#include <functional>
#include <memory>
#include <optional>

namespace Fooyin {
class AudioBuffer;
} // namespace Fooyin

namespace Fooyin::FakeBitrate {

class CancellationToken;

//! Why reading stopped early.
struct ReadFailure
{
    bool cancelled{false};
    QString message;
};

//! Evenly spaced windows instead of the whole track.
struct SampledReading
{
    int windows{8};
    int windowSeconds{10};
};

/*!
 * Decodes one track to PCM buffers for analysis.
 *
 * Handles everything track-specific: decoder selection through fooyin's
 * AudioLoader (offline/no-looping policy), CUE sector bounds, segment offsets
 * and durations, optional sampled reading via seeks, and prompt cancellation
 * (the decoder is registered with the token so blocking reads abort).
 *
 * One instance per worker thread; not thread-safe.
 */
class TrackPcmReader
{
public:
    using BufferSink        = std::function<void(const AudioBuffer&)>;
    using DiscontinuitySink = std::function<void()>;

    TrackPcmReader(std::shared_ptr<AudioLoader> audioLoader, CancellationToken& token);
    ~TrackPcmReader();

    TrackPcmReader(const TrackPcmReader&)            = delete;
    TrackPcmReader& operator=(const TrackPcmReader&) = delete;

    //! Opens a decoder for @p track. Must be called once before read().
    [[nodiscard]] std::expected<AudioFormat, ReadFailure> open(const Track& track);

    /*!
     * Decodes the track (or the sampled windows) and passes every buffer to
     * @p onBuffer. @p onDiscontinuity is called between sampled windows.
     * Falls back to reading everything when sampling is impossible (decoder
     * not seekable, CUE track, or the track too short for the windows).
     */
    [[nodiscard]] std::expected<void, ReadFailure> read(const BufferSink& onBuffer,
                                                        const DiscontinuitySink& onDiscontinuity = {},
                                                        std::optional<SampledReading> sampled = {});

    //! True when the last read() used sampled windows.
    [[nodiscard]] bool usedSampling() const;

private:
    struct Private;
    std::unique_ptr<Private> p;
};

} // namespace Fooyin::FakeBitrate
