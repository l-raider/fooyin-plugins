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

#include "analysis/analysistypes.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QString>

#include <optional>

namespace Fooyin::FakeBitrate {

//! StreamInfo for a file via ffprobe (bench/test helper, not used by the plugin).
inline std::optional<StreamInfo> probeStream(const QString& path)
{
    using namespace Qt::StringLiterals;

    QProcess probe;
    probe.start(u"ffprobe"_s, {u"-v"_s, u"error"_s, u"-select_streams"_s, u"a:0"_s, u"-show_entries"_s,
                               u"stream=codec_name,sample_rate,channels,bits_per_raw_sample,bits_per_sample,bit_rate:"
                               u"format=bit_rate,duration"_s,
                               u"-of"_s, u"json"_s, path});
    if(!probe.waitForFinished(-1) || probe.exitCode() != 0) {
        return {};
    }

    const QJsonObject root   = QJsonDocument::fromJson(probe.readAllStandardOutput()).object();
    const QJsonArray streams = root.value(u"streams"_s).toArray();
    if(streams.isEmpty()) {
        return {};
    }
    const QJsonObject s = streams.first().toObject();

    StreamInfo info;
    const QString codec = s.value(u"codec_name"_s).toString();
    info.sampleRate     = s.value(u"sample_rate"_s).toString().toInt();
    info.channels       = s.value(u"channels"_s).toInt();
    info.containerBits  = s.value(u"bits_per_raw_sample"_s).toString().toInt();
    if(info.containerBits == 0) {
        info.containerBits = s.value(u"bits_per_sample"_s).toInt();
    }
    info.lossyFamily = codecFamilyFromName(codec.toStdString());
    info.lossless    = !info.lossyFamily.has_value();
    if(!info.lossless) {
        info.containerBits = 0;
    }
    int bitRate = s.value(u"bit_rate"_s).toString().toInt();
    if(bitRate == 0) {
        bitRate = root.value(u"format"_s).toObject().value(u"bit_rate"_s).toString().toInt();
    }
    info.declaredKbps = bitRate / 1000;
    // Like the plugin, the length is only known to the millisecond.
    const auto durationMs
        = static_cast<uint64_t>(root.value(u"format"_s).toObject().value(u"duration"_s).toString().toDouble() * 1000.0);
    info.estimatedFrames = durationMs * static_cast<uint64_t>(info.sampleRate) / 1000;
    return info;
}

} // namespace Fooyin::FakeBitrate
