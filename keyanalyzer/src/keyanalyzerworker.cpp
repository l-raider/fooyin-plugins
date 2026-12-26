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

#include "keyanalyzerworker.h"

#include "keyanalyzercancellation.h"
#include "keyanalyzerdefs.h"
#include "detectors/keydetector.h"

#include <core/constants.h>
#include <core/engine/audiobuffer.h>
#include <core/engine/audioconverter.h>
#include <core/engine/audioformat.h>
#include <core/engine/audioloader.h>
#include <core/engine/audioinput.h>
#include <utils/scopeguard.h>

#include <algorithm>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace Fooyin::KeyAnalyzer {

namespace {

// Converts one AudioBuffer to interleaved float samples at its own rate and
// channel count; each detector does its own mix-down and resampling.
// Returns an empty optional on conversion failure, an empty vector on
// zero-frame input.
std::optional<std::vector<float>> convertToFloatSamples(const AudioBuffer& buf)
{
    if(buf.frameCount() <= 0) {
        return std::vector<float>{};
    }

    AudioFormat targetFormat = buf.format();
    targetFormat.setSampleFormat(SampleFormat::F32);

    const AudioBuffer converted = Audio::convert(buf, targetFormat);
    if(!converted.isValid() || converted.byteCount() == 0) {
        return {};
    }

    const auto* data  = reinterpret_cast<const float*>(converted.data());
    const auto count  = static_cast<size_t>(converted.byteCount()) / sizeof(float);
    return std::vector<float>{data, data + count};
}

//! CUE sectors are 1/75 s at every sample rate (588 frames only at 44.1 kHz).
constexpr uint64_t SectorsPerSecond = 75;

std::optional<uint64_t> cueSectorProperty(const Track& track, const char* name)
{
    const auto properties   = track.extraProperties();
    const auto* const value = properties.find(QString::fromLatin1(name));
    if(!value) {
        return {};
    }

    bool ok{false};
    const uint64_t sector = value->toULongLong(&ok);
    return ok ? std::optional<uint64_t>{sector} : std::optional<uint64_t>{};
}

//! Frames in @p time units of 1/@p unitsPerSecond s, as fooyin's AudioVerifier converts them.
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

    const size_t offset = static_cast<size_t>(buffer.format().bytesForFrames(static_cast<int>(frames)));
    return {buffer.constData().subspan(offset), buffer.format(), buffer.startTime()};
}

} // namespace

// ---------------------------------------------------------------------------
// KeyAnalyzerWorker
// ---------------------------------------------------------------------------

KeyAnalyzerWorker::KeyAnalyzerWorker(std::shared_ptr<AudioLoader> audioLoader)
    : m_audioLoader{std::move(audioLoader)}
{ }

KeyResult KeyAnalyzerWorker::detectKey(const Track& track, const KeyAnalyzerSettings& settings,
                                       CancellationToken& token) const
{
    KeyResult result;
    result.track    = track;
    result.notation = settings.notation;

    const auto failed = [&result](const QString& error) {
        result.status      = KeyResult::Status::Error;
        result.errorString = error;
        return result;
    };

    if(track.isRemote()) {
        result.writable = false;
        return failed(QObject::tr("Remote streams cannot be analyzed"));
    }

    // CUE tracks and chapters share one container file: writing would put
    // every segment's key (and its title and number) into the same tags.
    // isMetadataEditable() only rejects CUE tracks.
    result.writable = !track.isBoundedSegment() && track.isMetadataEditable(m_audioLoader->canWriteMetadata(track));
    result.withKeyField = updatesKeyField(track.filepath());
    result.stored       = keyTagsOf(track);

    if(settings.skipExisting && storedKey(result.stored)) {
        result.status = KeyResult::Status::Skipped;
        return result;
    }

    // ---- Open decoder ----
    // ForConversion selects the offline source policy and NoLooping disables
    // all loop/repeat behaviour for the single pass.
    const auto loaded = m_audioLoader->loadDecoderForTrack(track, AudioDecoder::NoLooping | AudioDecoder::ForConversion);
    if(!loaded.decoder || !loaded.format) {
        return failed(QObject::tr("No decoder available"));
    }

    const AudioFormat format = *loaded.format;
    if(!format.isValid()) {
        return failed(QObject::tr("Could not determine audio format"));
    }

    const int sampleRate = format.sampleRate();
    const int channels   = format.channelCount();
    if(sampleRate <= 0 || channels <= 0) {
        return failed(QObject::tr("Invalid audio format (zero rate or channels)"));
    }
    if(const int minimum = minimumSampleRate(settings.algorithm); sampleRate < minimum) {
        return failed(QObject::tr("Sample rate too low for %1 (below %2 kHz)")
                          .arg(algorithmName(settings.algorithm))
                          .arg(minimum / 1000.0));
    }

    const auto cueStartSector = cueSectorProperty(track, Constants::CueIndex01Sector);
    const auto cueEndSector   = cueSectorProperty(track, Constants::CueEndSector);
    if(cueStartSector && cueEndSector && *cueEndSector <= *cueStartSector) {
        return failed(QObject::tr("Invalid CUE track boundaries"));
    }

    AudioDecoder* const decoder = loaded.decoder.get();
    decoder->start();
    token.registerDecoder(decoder);
    const auto stopDecoder = scopeGuard([&token, decoder] {
        token.unregisterDecoder(decoder);
        decoder->stop();
    });

    // Honour segment boundaries: seek to the segment offset unless the track
    // is CUE-bounded, in which case the sector properties define the region.
    if(track.offset() > 0 && !cueStartSector) {
        if(!decoder->isSeekable()) {
            return failed(QObject::tr("Decoder cannot seek to the track segment"));
        }
        decoder->seek(track.offset());
    }

    uint64_t framesToSkip = framesForTime(cueStartSector.value_or(0), sampleRate, SectorsPerSecond);
    std::optional<uint64_t> segmentFramesLeft;
    // Chapter bounds are rounded to the nearest millisecond, so a chapter can
    // end up to one ms after the audio does (fooyin's AudioVerifier allows
    // the same). CUE sectors are exact.
    uint64_t endTolerance{0};

    if(cueStartSector) {
        // Without an end sector this is the last CUE track, up to the end of the file.
        if(cueEndSector) {
            segmentFramesLeft = framesForTime(*cueEndSector, sampleRate, SectorsPerSecond) - framesToSkip;
        }
        // Key detection tolerates approximate alignment, so seek instead of
        // decoding and discarding everything before the track.
        if(decoder->isSeekable()) {
            decoder->seek(*cueStartSector * 1000 / SectorsPerSecond);
            framesToSkip = 0;
        }
    }
    else if(track.isBoundedSegment() && track.duration() > 0) {
        segmentFramesLeft = framesForDuration(track.duration(), sampleRate);
        endTolerance      = (static_cast<uint64_t>(sampleRate) + 999) / 1000;
    }

    // Unset: up to the end of the stream or segment.
    std::optional<uint64_t> analysisFramesLeft;
    if(settings.sampleLength > 0) {
        analysisFramesLeft = static_cast<uint64_t>(settings.sampleLength) * static_cast<uint64_t>(sampleRate);
    }

    result.algorithm = settings.algorithm;

    // Detectors report bad input by throwing; an exception escaping this
    // function would reach QtConcurrent and terminate fooyin from the
    // scanner's destructor. Anything else thrown is caught too.
    uint64_t framesAnalysed{0};
    try {
        const auto detector = makeDetector(settings.algorithm, sampleRate, channels);

        constexpr size_t ChunkBytes = 65536;
        while(!token.isCancelled() && analysisFramesLeft != 0 && segmentFramesLeft != 0) {
            auto read = decoder->readAudio(ChunkBytes);

            if(read.status == AudioDecoder::ReadStatus::NeedMoreInput) {
                continue;
            }
            if(token.isCancelled()) {
                break; // an aborted read can also end in an error
            }
            if(read.status == AudioDecoder::ReadStatus::Error) {
                return failed(read.error.isEmpty() ? QObject::tr("Decoder error") : read.error);
            }
            if(read.status == AudioDecoder::ReadStatus::EndOfStream) {
                const bool complete = !segmentFramesLeft || (framesAnalysed > 0 && *segmentFramesLeft <= endTolerance);
                if(framesToSkip > 0 || !complete) {
                    return failed(QObject::tr("Decoder ended before the track segment was complete"));
                }
                break;
            }

            AudioBuffer buffer = std::move(read.buffer);
            if(!buffer.isValid()) {
                return failed(QObject::tr("Decoder returned invalid audio"));
            }

            if(framesToSkip > 0) {
                const uint64_t skipped = std::min(framesToSkip, static_cast<uint64_t>(buffer.frameCount()));
                buffer                 = removeLeadingFrames(buffer, skipped);
                framesToSkip -= skipped;
                if(!buffer.isValid()) {
                    continue;
                }
            }
            for(auto* const left : {&analysisFramesLeft, &segmentFramesLeft}) {
                if(*left) {
                    buffer = trimBuffer(buffer, **left);
                }
            }
            const auto frames = static_cast<uint64_t>(buffer.frameCount());

            const auto samples = convertToFloatSamples(buffer);
            if(!samples) {
                return failed(QObject::tr("Audio format conversion failed"));
            }
            detector->addSamples(*samples);

            framesAnalysed += frames;
            for(auto* const left : {&analysisFramesLeft, &segmentFramesLeft}) {
                if(*left) {
                    **left -= frames;
                }
            }
        }

        if(!token.isCancelled()) {
            result.key = detector->finish([&token] { return token.isCancelled(); });
        }
    }
    catch(const std::exception& error) {
        return failed(QObject::tr("Key detection failed: %1").arg(QString::fromLocal8Bit(error.what())));
    }
    catch(...) {
        return failed(QObject::tr("Key detection failed"));
    }

    if(token.isCancelled()) {
        result.key.reset();
        return failed(QObject::tr("Cancelled"));
    }
    if(framesAnalysed < static_cast<uint64_t>(sampleRate) * MinAudibleSeconds) {
        result.key.reset();
        return failed(QObject::tr("Too short for key detection (less than 1 s)"));
    }
    if(!result.key) {
        return failed(QObject::tr("No key found (the audio is silent)"));
    }
    return result;
}

} // namespace Fooyin::KeyAnalyzer
