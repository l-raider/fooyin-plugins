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

#include <core/track.h>

#include <QString>

#include <cstdint>

namespace Fooyin::FakeBitrate {

//! Outcome of scanning one track.
struct TrackResult
{
    enum class Status : uint8_t
    {
        Analysed = 0,
        Skipped,   ///< Already tagged and "skip tagged" is on
        Error,
        Cancelled,
    };

    Track track;
    Status status{Status::Error};
    QString error;
    StreamInfo stream;
    AnalysisResult analysis;
    QString formatDescription;  ///< e.g. "FLAC 16/44.1" or "MP3 · 320 kbps"
    QString storedTag;          ///< Existing value of the verdict tag
    bool writable{true};        ///< Metadata can be written back
    bool savedTag{false};       ///< Verdict written to the tag in this session
};

} // namespace Fooyin::FakeBitrate

Q_DECLARE_METATYPE(Fooyin::FakeBitrate::TrackResult)
