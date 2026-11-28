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

#include "bpmanalyzerworker.h"

#include "bpmanalyzercancellation.h"
#include "bpmanalyzerdefs.h"

#include <core/constants.h>
#include <core/engine/audiobuffer.h>
#include <core/engine/audioconverter.h>
#include <core/engine/audioformat.h>
#include <core/engine/audioloader.h>
#include <core/engine/audioinput.h>
#include <utils/scopeguard.h>

#include <BPMDetect.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace Fooyin::BpmAnalyzer {

namespace {

// ---------------------------------------------------------------------------
// SoundTouch sample type
// BPMDetect::inputSamples expects interleaved samples of SoundTouch's
// SAMPLETYPE: float with the default float build, 16-bit signed when built
// with SOUNDTOUCH_INTEGER_SAMPLES. We match that at compile time.
// ---------------------------------------------------------------------------
#ifdef SOUNDTOUCH_INTEGER_SAMPLES
constexpr SampleFormat kSoundTouchSampleFormat = SampleFormat::S16;
using SoundTouchSample = short;
#else
constexpr SampleFormat kSoundTouchSampleFormat = SampleFormat::F32;
using SoundTouchSample = float;
#endif

// Converts one AudioBuffer to interleaved SoundTouch samples, preserving the
// input channel count: BPMDetect performs the mono mix-down itself when fed
// multi-channel samples. Returns empty optional on conversion failure, empty
// vector on zero-frame input.
std::optional<std::vector<SoundTouchSample>>
convertToSoundTouchSamples(const AudioBuffer& buf)
{
    const int inFrames = buf.frameCount();
    if(inFrames <= 0)
        return std::vector<SoundTouchSample>{};

    AudioFormat targetFormat = buf.format();
    targetFormat.setSampleFormat(kSoundTouchSampleFormat);

    const AudioBuffer converted = Audio::convert(buf, targetFormat);
    if(!converted.isValid() || converted.byteCount() == 0)
        return {};

    const auto* data = reinterpret_cast<const SoundTouchSample*>(converted.data());
    const auto count
        = static_cast<size_t>(converted.byteCount()) / sizeof(SoundTouchSample);
    return std::vector<SoundTouchSample>{data, data + count};
}

// Tempo range reported as a result; outside it detection failed.
constexpr float kMinBpm = 45.0f;
constexpr float kMaxBpm = 190.0f;

//! CUE sectors are 1/75 s at every sample rate (588 frames only at 44.1 kHz).
constexpr uint64_t SectorsPerSecond = 75;

//! BPMDetect throws below this rate.
constexpr int MinSampleRate = 8000;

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
// BpmAnalyzerWorker
// ---------------------------------------------------------------------------

BpmAnalyzerWorker::BpmAnalyzerWorker(std::shared_ptr<AudioLoader> audioLoader)
    : m_audioLoader{std::move(audioLoader)}
{ }

BpmResult BpmAnalyzerWorker::computeBpm(const Track& track,
                                        CancellationToken& token) const
{
    // ---- Read settings ----
    const BpmAnalyzerSettings settings = BpmAnalyzerSettings::load();
    const int sampleLength  = settings.sampleLength;
    const bool skipExisting = settings.skipExisting;
    const int precision     = settings.bpmPrecision;

    // ---- Build result stub ----
    BpmResult result;
    result.track = track;

    if(track.isRemote()) {
        result.status      = BpmResult::Status::Error;
        result.errorString = QObject::tr("Remote streams cannot be analyzed");
        return result;
    }

    // CUE tracks and chapters share one container file: writing would put
    // every segment's BPM (and its title and number) into the same tags.
    // isMetadataEditable() only rejects CUE tracks.
    result.writable = !track.isBoundedSegment() && track.isMetadataEditable(m_audioLoader->canWriteMetadata(track));

    // A segment inherits the container's tags (fooyin copies them into every
    // CUE track and chapter), so a BPM there belongs to the whole file.
    const QStringList existingBpm = track.extraTag(QLatin1String{BpmTagField});
    if(!existingBpm.isEmpty() && !track.isBoundedSegment())
        result.storedBpm = existingBpm.first();

    if(skipExisting && !result.storedBpm.isEmpty()) {
        result.status = BpmResult::Status::Skipped;
        return result;
    }

    // ---- Open decoder ----
    // ForConversion selects the offline source policy and NoLooping disables
    // all loop/repeat behaviour for the single pass.
    const auto loaded = m_audioLoader->loadDecoderForTrack(
        track,
        AudioDecoder::NoLooping | AudioDecoder::ForConversion);

    if(!loaded.decoder || !loaded.format) {
        result.status      = BpmResult::Status::Error;
        result.errorString = QObject::tr("No decoder available");
        return result;
    }

    const AudioFormat fmt = *loaded.format;
    if(!fmt.isValid()) {
        result.status      = BpmResult::Status::Error;
        result.errorString = QObject::tr("Could not determine audio format");
        return result;
    }

    const int sampleRate = fmt.sampleRate();
    const int inputChans = fmt.channelCount();
    if(sampleRate <= 0 || inputChans <= 0) {
        result.status      = BpmResult::Status::Error;
        result.errorString = QObject::tr("Invalid audio format (zero rate or channels)");
        return result;
    }

    const auto cueStartSector = cueSectorProperty(track, Constants::CueIndex01Sector);
    const auto cueEndSector   = cueSectorProperty(track, Constants::CueEndSector);

    if(cueStartSector && cueEndSector && *cueEndSector <= *cueStartSector) {
        result.status      = BpmResult::Status::Error;
        result.errorString = QObject::tr("Invalid CUE track boundaries");
        return result;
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
            result.status      = BpmResult::Status::Error;
            result.errorString = QObject::tr("Decoder cannot seek to the track segment");
            return result;
        }
        decoder->seek(track.offset());
    }

    uint64_t framesToSkip = framesForTime(cueStartSector.value_or(0), sampleRate, SectorsPerSecond);
    std::optional<uint64_t> framesRemaining;
    // Chapter bounds are rounded to the nearest millisecond, so a chapter can
    // end up to one ms after the audio does (fooyin's AudioVerifier allows
    // the same). CUE sectors are exact.
    uint64_t endTolerance{0};

    if(cueStartSector && cueEndSector) {
        framesRemaining = framesForTime(*cueEndSector, sampleRate, SectorsPerSecond) - framesToSkip;

        // BPM analysis tolerates approximate alignment, so avoid decoding and
        // discarding the whole file prefix for every CUE track by seeking to
        // the segment start when the decoder supports it.
        if(decoder->isSeekable()) {
            decoder->seek(*cueStartSector * 1000 / SectorsPerSecond);
            framesToSkip = 0;
        }
    }
    else if(track.isBoundedSegment() && track.duration() > 0 && !cueStartSector) {
        framesRemaining = framesForDuration(track.duration(), sampleRate);
        endTolerance    = (static_cast<uint64_t>(sampleRate) + 999) / 1000;
    }

    if(sampleRate < MinSampleRate) {
        result.status      = BpmResult::Status::Error;
        result.errorString = QObject::tr("Sample rate too low for BPM detection (below 8 kHz)");
        return result;
    }

    // SoundTouch reports bad input by throwing; an exception escaping this
    // function would reach QtConcurrent and terminate fooyin from the
    // scanner's destructor.
    float bpm{0.0F};
    try {
        // ---- Initialise BPMDetect ----
        // Feed the full interleaved channel data; BPMDetect mixes down to mono
        // internally via its decimator, so no separate mono conversion is needed.
        soundtouch::BPMDetect detector(inputChans, sampleRate);

        // ---- Decode and feed samples ----
        const qint64 maxFrames       = static_cast<qint64>(sampleLength) * sampleRate;
        qint64       framesProcessed = 0;

        constexpr size_t ChunkBytes = 65536;
        while(!token.isCancelled() && framesProcessed < maxFrames) {
            auto read = decoder->readAudio(ChunkBytes);

            if(read.status == AudioDecoder::ReadStatus::NeedMoreInput) {
                continue;
            }

            if(read.status == AudioDecoder::ReadStatus::Error) {
                result.status      = BpmResult::Status::Error;
                result.errorString = read.error.isEmpty() ? QObject::tr("Decoder error") : read.error;
                return result;
            }

            if(read.status == AudioDecoder::ReadStatus::EndOfStream) {
                const bool withinTolerance = framesRemaining && framesProcessed > 0 && *framesRemaining <= endTolerance;
                if(framesToSkip > 0 || (framesRemaining && *framesRemaining > 0 && !withinTolerance)) {
                    result.status      = BpmResult::Status::Error;
                    result.errorString = QObject::tr("Decoder ended before the track segment was complete");
                    return result;
                }
                break;
            }

            AudioBuffer buf = std::move(read.buffer);
            if(!buf.isValid()) {
                result.status      = BpmResult::Status::Error;
                result.errorString = QObject::tr("Decoder returned invalid audio");
                return result;
            }

            if(framesToSkip > 0) {
                const uint64_t skipped
                    = std::min<uint64_t>(framesToSkip, static_cast<uint64_t>(buf.frameCount()));
                buf = removeLeadingFrames(buf, skipped);
                framesToSkip -= skipped;
                if(!buf.isValid()) {
                    continue;
                }
            }

            if(framesRemaining) {
                buf = trimBuffer(buf, *framesRemaining);
                *framesRemaining -= static_cast<uint64_t>(buf.frameCount());
            }

            auto samples = convertToSoundTouchSamples(buf);
            if(!samples) {
                result.status      = BpmResult::Status::Error;
                result.errorString = QObject::tr("Audio format conversion failed");
                return result;
            }

            if(!samples->empty()) {
                // inputSamples' count is in *frames*; each frame holds `inputChans`
                // interleaved values. Passing the sample count would make SoundTouch
                // read `channels` values per frame and walk past the buffer.
                const auto frameCount = static_cast<int>(samples->size() / inputChans);
                detector.inputSamples(samples->data(), frameCount);
            }

            framesProcessed += buf.frameCount();

            if(framesRemaining && *framesRemaining == 0) {
                break;
            }
        }

        if(token.isCancelled()) {
            result.status      = BpmResult::Status::Error;
            result.errorString = QObject::tr("Cancelled");
            return result;
        }

        // ---- Extract BPM ----
        // getBpm() is SoundTouch's autocorrelation tempo, 0 when it finds
        // none. The beat list (getBeats()) is not used: it includes weak
        // spurious beats about 120 ms apart, and tempos taken from the
        // intervals between them came out at 135-185 BPM for most music.
        bpm = detector.getBpm();
    }
    catch(const std::exception& error) {
        result.status      = BpmResult::Status::Error;
        result.errorString = QObject::tr("BPM detection failed: %1").arg(QString::fromLocal8Bit(error.what()));
        return result;
    }

    if(bpm < kMinBpm || bpm > kMaxBpm) {
        // Detection failed — track may be too short or have no clear beat
        result.status      = BpmResult::Status::Error;
        result.errorString = QObject::tr("BPM detection failed (no clear beat found)");
        return result;
    }

    result.analyzedBpm = formatBpmValue(bpm, precision);
    result.status = result.storedBpm.isEmpty() ? BpmResult::Status::New
                                               : BpmResult::Status::Updated;
    return result;
}

} // namespace Fooyin::BpmAnalyzer
