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

#include "fakebitrateworker.h"

#include "fakebitratesettings.h"
#include "scan/cancellation.h"

#include <core/engine/audiobuffer.h>
#include <core/engine/audioconverter.h>
#include <core/engine/audioloader.h>

#include <QObject>

#include <span>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {

namespace {

template <typename T>
std::span<const T> samplesOf(const AudioBuffer& buffer)
{
    return {reinterpret_cast<const T*>(buffer.data()), static_cast<std::size_t>(buffer.byteCount()) / sizeof(T)};
}

QString formatRate(int sampleRate)
{
    const double khz = sampleRate / 1000.0;
    return sampleRate % 1000 == 0 ? QString::number(sampleRate / 1000) : QString::number(khz, 'f', 1);
}

bool isLosslessCodecName(const QString& codec)
{
    static const QStringList lossless{u"FLAC"_s,    u"ALAC"_s, u"PCM"_s, u"AIFF"_s, u"WavPack"_s,
                                      u"Monkey's Audio"_s, u"TTA"_s,  u"WAV"_s, u"APE"_s};
    return lossless.contains(codec, Qt::CaseInsensitive);
}

} // namespace

ScanOptions ScanOptions::fromSettings(const FakeBitrateSettings& settings)
{
    ScanOptions options;
    options.analysis.params     = DetectorParams::forSensitivity(settings.sensitivity);
    options.analysis.checkLossy = settings.checkLossy;
    options.analysis.checkHiRes = settings.checkHiRes;
    options.analysis.checkCodecGrid = settings.checkCodecGrid;
    options.analysis.useLossprint   = settings.useLossprint;
    options.analysis.useLossprintLossy = settings.useLossprintLossy;
    if(settings.mode == AnalysisMode::Sampled) {
        options.sampled = SampledReading{.windows       = FakeBitrateSettings::SampledWindows,
                                         .windowSeconds = FakeBitrateSettings::SampledWindowSecond};
    }
    options.skipTagged = settings.skipTagged;
    options.tagField   = settings.tagField;
    return options;
}

StreamInfo streamInfoFor(const Track& track, const AudioFormat& decoded)
{
    StreamInfo info;
    info.sampleRate   = decoded.sampleRate();
    info.channels     = decoded.channelCount();
    info.declaredKbps = std::max(0, track.bitrate());
    if(track.duration() > 0 && info.sampleRate > 0) {
        info.estimatedFrames = track.duration() * static_cast<uint64_t>(info.sampleRate) / 1000;
    }

    const QString codec    = track.codec();
    const QString encoding = track.encoding();
    info.lossyFamily       = codecFamilyFromName(codec.toStdString());

    if(encoding.compare(u"Lossless"_s, Qt::CaseInsensitive) == 0) {
        info.lossless = true;
    }
    else if(encoding.compare(u"Lossy"_s, Qt::CaseInsensitive) == 0) {
        info.lossless = false;
    }
    else {
        info.lossless = !info.lossyFamily && (codec.isEmpty() || isLosslessCodecName(codec));
    }

    if(info.lossless) {
        info.lossyFamily.reset();
        info.containerBits = track.bitDepth() > 0 ? track.bitDepth() : decoded.bitsPerSample();
    }
    return info;
}

QString describeFormat(const Track& track, const StreamInfo& stream)
{
    const QString codec = track.codec().isEmpty() ? QObject::tr("Unknown") : track.codec();
    if(stream.lossless) {
        const QString bits = stream.containerBits > 0 ? QString::number(stream.containerBits) : u"?"_s;
        return u"%1 %2/%3"_s.arg(codec, bits, formatRate(stream.sampleRate));
    }
    if(stream.declaredKbps > 0) {
        return u"%1 · %2 kbps"_s.arg(codec).arg(stream.declaredKbps);
    }
    return codec;
}

bool feedBuffer(TrackAnalyzer& analyzer, const AudioBuffer& buffer)
{
    if(!buffer.isValid() || buffer.frameCount() == 0) {
        return true;
    }

    switch(buffer.format().sampleFormat()) {
        case SampleFormat::S16:
            analyzer.addS16(samplesOf<int16_t>(buffer));
            break;
        case SampleFormat::S24In32:
        case SampleFormat::S32:
            analyzer.addLeftAligned(samplesOf<int32_t>(buffer));
            break;
        case SampleFormat::F32:
            analyzer.addFloat(samplesOf<float>(buffer));
            return true;
        case SampleFormat::Unknown:
        case SampleFormat::U8:
        case SampleFormat::F64:
            break;
    }

    AudioFormat floatFormat = buffer.format();
    floatFormat.setSampleFormat(SampleFormat::F32);
    const AudioBuffer converted = Audio::convert(buffer, floatFormat);
    if(!converted.isValid()) {
        return false;
    }
    analyzer.addFloat(samplesOf<float>(converted));
    return true;
}

FakeBitrateWorker::FakeBitrateWorker(std::shared_ptr<AudioLoader> audioLoader)
    : m_audioLoader{std::move(audioLoader)}
{ }

TrackResult FakeBitrateWorker::analyse(const Track& track, const ScanOptions& options, CancellationToken& token) const
{
    TrackResult result;
    result.track = track;

    // Segment results describe only part of the source. Inherited tags describe
    // the whole source, and a metadata write may edit that shared source.
    const bool wholeTrack = !track.isBoundedSegment();
    result.writable = wholeTrack && !track.isRemote() && track.isMetadataEditable(m_audioLoader->canWriteMetadata(track));
    if(wholeTrack && !options.tagField.isEmpty()) {
        const QStringList stored = track.extraTag(options.tagField);
        if(!stored.isEmpty()) {
            result.storedTag = stored.constFirst();
        }
    }
    if(options.skipTagged && !result.storedTag.isEmpty()) {
        result.status = TrackResult::Status::Skipped;
        return result;
    }

    TrackPcmReader reader{m_audioLoader, token};
    const auto format = reader.open(track);
    if(!format) {
        result.status = format.error().cancelled ? TrackResult::Status::Cancelled : TrackResult::Status::Error;
        result.error  = format.error().message;
        return result;
    }

    result.stream            = streamInfoFor(track, *format);
    result.formatDescription = describeFormat(track, result.stream);

    if(!result.stream.lossless && !options.analysis.checkLossy) {
        result.analysis.verdict = LosslessVerdict::NotChecked;
        result.status           = TrackResult::Status::Analysed;
        return result;
    }

    TrackAnalyzer analyzer{result.stream, options.analysis};
    if(!analyzer.isValid()) {
        result.error = QObject::tr("Unsupported audio format");
        return result;
    }

    bool conversionFailed{false};
    const auto read = reader.read([&](const AudioBuffer& buffer) { conversionFailed |= !feedBuffer(analyzer, buffer); },
                                  [&analyzer]() { analyzer.markDiscontinuity(); }, options.sampled);
    if(!read) {
        result.status = read.error().cancelled ? TrackResult::Status::Cancelled : TrackResult::Status::Error;
        result.error  = read.error().message;
        return result;
    }
    if(conversionFailed) {
        result.error = QObject::tr("Audio format conversion failed");
        return result;
    }

    result.analysis = analyzer.finish();
    result.status   = TrackResult::Status::Analysed;
    return result;
}

} // namespace Fooyin::FakeBitrate
