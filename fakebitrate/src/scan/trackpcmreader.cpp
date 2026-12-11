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

#include "trackpcmreader.h"

#include "scan/cancellation.h"

#include <core/constants.h>
#include <core/engine/audiobuffer.h>
#include <core/engine/audioinput.h>

#include <QObject>

#include <algorithm>
#include <limits>
#include <utility>

namespace Fooyin::FakeBitrate {

namespace {

//! CUE sheet positions are CD sectors: 1/75 s at every sample rate.
constexpr uint64_t SectorsPerSecond = 75;
constexpr size_t ChunkBytes        = 65536;
//! Sampled reading needs this much more audio than the windows cover.
constexpr double SampledMinCoverage = 1.5;

std::optional<uint64_t> cueSectorProperty(const Track& track, const char* name)
{
    const auto properties   = track.extraProperties();
    const auto* const value = properties.find(QString::fromLatin1(name));
    if(!value) {
        return {};
    }
    bool ok{false};
    const uint64_t sector = value->toULongLong(&ok);
    return ok ? std::optional<uint64_t>{sector} : std::nullopt;
}

//! Frames in @p time units of 1/@p unitsPerSecond s, rounded down (as fooyin's AudioVerifier).
uint64_t framesForTime(uint64_t time, int sampleRate, uint64_t unitsPerSecond)
{
    if(sampleRate <= 0) {
        return 0;
    }
    const auto rate = static_cast<uint64_t>(sampleRate);
    if(time > std::numeric_limits<uint64_t>::max() / rate) {
        return std::numeric_limits<uint64_t>::max();
    }
    return time * rate / unitsPerSecond;
}

uint64_t framesForDuration(uint64_t durationMs, int sampleRate)
{
    return framesForTime(durationMs, sampleRate, 1000);
}

AudioBuffer trimBuffer(const AudioBuffer& buffer, uint64_t frames)
{
    if(!buffer.isValid() || std::cmp_greater_equal(frames, buffer.frameCount())) {
        return buffer;
    }
    const auto bytes = static_cast<size_t>(buffer.format().bytesForFrames(static_cast<int>(frames)));
    return {buffer.constData().first(bytes), buffer.format(), buffer.startTime()};
}

AudioBuffer removeLeadingFrames(const AudioBuffer& buffer, uint64_t frames)
{
    if(!buffer.isValid() || frames == 0) {
        return buffer;
    }
    if(std::cmp_greater_equal(frames, buffer.frameCount())) {
        return {};
    }
    const auto offset = static_cast<size_t>(buffer.format().bytesForFrames(static_cast<int>(frames)));
    return {buffer.constData().subspan(offset), buffer.format(), buffer.startTime()};
}

ReadFailure failure(const QString& message)
{
    return {.cancelled = false, .message = message};
}

} // namespace

struct TrackPcmReader::Private
{
    std::shared_ptr<AudioLoader> audioLoader;
    CancellationToken& token;

    Track track;
    LoadedDecoder loaded;
    AudioFormat format;
    bool registered{false};
    bool usedSampling{false};

    std::optional<uint64_t> cueStart;
    std::optional<uint64_t> cueEnd;

    Private(std::shared_ptr<AudioLoader> loader, CancellationToken& cancelToken)
        : audioLoader{std::move(loader)}
        , token{cancelToken}
    { }

    ~Private()
    {
        if(loaded.decoder) {
            if(registered) {
                token.unregisterDecoder(loaded.decoder.get());
            }
            loaded.decoder->stop();
        }
    }

    [[nodiscard]] ReadFailure cancelledFailure() const
    {
        return {.cancelled = true, .message = QObject::tr("Cancelled")};
    }

    /*!
     * Reads buffers until @p framesRemaining is exhausted (if set) or the
     * stream ends. @p framesToSkip leading frames are discarded first.
     */
    std::expected<void, ReadFailure> readSpan(const BufferSink& onBuffer, uint64_t framesToSkip,
                                              std::optional<uint64_t> framesRemaining, bool endIsError,
                                              uint64_t endTolerance = 0)
    {
        AudioDecoder* decoder = loaded.decoder.get();
        bool readFrames{false};
        while(!token.isCancelled()) {
            auto read = decoder->readAudio(ChunkBytes);

            if(read.status == AudioDecoder::ReadStatus::NeedMoreInput) {
                continue;
            }
            if(read.status == AudioDecoder::ReadStatus::Error) {
                return std::unexpected{
                    failure(read.error.isEmpty() ? QObject::tr("Decoder error") : read.error)};
            }
            if(read.status == AudioDecoder::ReadStatus::EndOfStream) {
                const uint64_t tolerance = readFrames ? endTolerance : 0;
                if(endIsError && (framesToSkip > 0 || framesRemaining.value_or(0) > tolerance)) {
                    return std::unexpected{failure(QObject::tr("Decoder ended before the track segment was complete"))};
                }
                return {};
            }

            AudioBuffer buffer = std::move(read.buffer);
            if(!buffer.isValid()) {
                return std::unexpected{failure(QObject::tr("Decoder returned invalid audio"))};
            }

            if(framesToSkip > 0) {
                const uint64_t skipped = std::min<uint64_t>(framesToSkip, static_cast<uint64_t>(buffer.frameCount()));
                buffer                 = removeLeadingFrames(buffer, skipped);
                framesToSkip -= skipped;
                if(!buffer.isValid()) {
                    continue;
                }
            }

            if(framesRemaining) {
                buffer = trimBuffer(buffer, *framesRemaining);
                *framesRemaining -= static_cast<uint64_t>(buffer.frameCount());
            }

            readFrames |= buffer.frameCount() > 0;
            onBuffer(buffer);

            if(framesRemaining && *framesRemaining == 0) {
                return {};
            }
        }
        return std::unexpected{cancelledFailure()};
    }
};

TrackPcmReader::TrackPcmReader(std::shared_ptr<AudioLoader> audioLoader, CancellationToken& token)
    : p{std::make_unique<Private>(std::move(audioLoader), token)}
{ }

TrackPcmReader::~TrackPcmReader() = default;

std::expected<AudioFormat, ReadFailure> TrackPcmReader::open(const Track& track)
{
    p->track = track;

    if(track.isRemote()) {
        return std::unexpected{failure(QObject::tr("Remote streams cannot be analysed"))};
    }
    if(p->token.isCancelled()) {
        return std::unexpected{p->cancelledFailure()};
    }

    p->loaded = p->audioLoader->loadDecoderForTrack(track, AudioDecoder::NoLooping | AudioDecoder::ForConversion);
    if(!p->loaded.decoder || !p->loaded.format) {
        return std::unexpected{failure(QObject::tr("No decoder available"))};
    }

    p->format = *p->loaded.format;
    if(!p->format.isValid() || p->format.sampleRate() <= 0 || p->format.channelCount() <= 0) {
        return std::unexpected{failure(QObject::tr("Invalid audio format"))};
    }

    p->cueStart = cueSectorProperty(track, Constants::CueIndex01Sector);
    p->cueEnd   = cueSectorProperty(track, Constants::CueEndSector);
    if(p->cueStart && p->cueEnd && *p->cueEnd <= *p->cueStart) {
        return std::unexpected{failure(QObject::tr("Invalid CUE track boundaries"))};
    }

    p->loaded.decoder->start();
    p->token.registerDecoder(p->loaded.decoder.get());
    p->registered = true;
    return p->format;
}

std::expected<void, ReadFailure> TrackPcmReader::read(const BufferSink& onBuffer,
                                                      const DiscontinuitySink& onDiscontinuity,
                                                      std::optional<SampledReading> sampled)
{
    if(!p->loaded.decoder || !p->registered) {
        return std::unexpected{failure(QObject::tr("Track is not open"))};
    }

    AudioDecoder* decoder  = p->loaded.decoder.get();
    const int sampleRate   = p->format.sampleRate();
    const Track& track     = p->track;
    const uint64_t baseMs  = p->cueStart ? 0 : track.offset();
    const uint64_t totalMs = track.duration();

    // ---- Sampled windows ----
    const bool canSample = sampled && sampled->windows > 0 && sampled->windowSeconds > 0 && decoder->isSeekable()
                        && !p->cueStart && totalMs > 0
                        && static_cast<double>(totalMs)
                               >= sampled->windows * sampled->windowSeconds * 1000.0 * SampledMinCoverage;
    p->usedSampling = canSample;

    if(canSample) {
        const uint64_t windowMs = static_cast<uint64_t>(sampled->windowSeconds) * 1000;
        const uint64_t windowFrames = framesForDuration(windowMs, sampleRate);
        for(int i{0}; i < sampled->windows; ++i) {
            const uint64_t centre = totalMs * (2 * static_cast<uint64_t>(i) + 1) / (2 * static_cast<uint64_t>(sampled->windows));
            const uint64_t start  = centre > windowMs / 2 ? centre - windowMs / 2 : 0;
            decoder->seek(baseMs + start);
            if(auto result = p->readSpan(onBuffer, 0, windowFrames, false); !result) {
                return result;
            }
            if(onDiscontinuity) {
                onDiscontinuity();
            }
        }
        return {};
    }

    // ---- Whole track / segment ----
    if(baseMs > 0) {
        if(!decoder->isSeekable()) {
            return std::unexpected{failure(QObject::tr("Decoder cannot seek to the track segment"))};
        }
        decoder->seek(baseMs);
    }

    const uint64_t cueStartFrame = framesForTime(p->cueStart.value_or(0), sampleRate, SectorsPerSecond);
    uint64_t framesToSkip        = cueStartFrame;
    std::optional<uint64_t> framesRemaining;
    uint64_t endTolerance{0};

    if(p->cueStart && p->cueEnd) {
        framesRemaining = framesForTime(*p->cueEnd, sampleRate, SectorsPerSecond) - cueStartFrame;
        if(decoder->isSeekable()) {
            // Seek to the millisecond at or before the index, then skip the remainder.
            const uint64_t seekMs = cueStartFrame * 1000 / static_cast<uint64_t>(sampleRate);
            decoder->seek(seekMs);
            framesToSkip = cueStartFrame - framesForDuration(seekMs, sampleRate);
        }
    }
    else if((track.isBoundedSegment() || baseMs > 0) && totalMs > 0 && !p->cueStart) {
        framesRemaining = framesForDuration(totalMs, sampleRate);
        if(track.segmentType() == Track::SegmentType::Chapter) {
            // Chapter endpoints are rounded to milliseconds by fooyin.
            endTolerance = (static_cast<uint64_t>(sampleRate) + 999) / 1000;
        }
    }

    return p->readSpan(onBuffer, framesToSkip, framesRemaining, true, endTolerance);
}

bool TrackPcmReader::usedSampling() const
{
    return p->usedSampling;
}

} // namespace Fooyin::FakeBitrate
