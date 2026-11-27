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
#include "scan/trackresult.h"

#include <QColor>
#include <QIcon>
#include <QString>
#include <QStringList>

namespace Fooyin::FakeBitrate {

//! Visual severity of a verdict (drives colour and icon).
enum class Severity : uint8_t
{
    Good = 0,
    Warning,
    Serious,
    Critical,
    Neutral,
};

//! File name with extension (Track::filename() drops the extension).
[[nodiscard]] QString displayFileName(const Track& track);

[[nodiscard]] QString verdictText(LosslessVerdict verdict);
[[nodiscard]] QString hiresText(HiResVerdict verdict);
[[nodiscard]] Severity verdictSeverity(LosslessVerdict verdict, HiResVerdict hires);
[[nodiscard]] QColor severityColour(Severity severity);
//! Small round status icon with a glyph (✔ ? ↑ ✖ –), cached per severity.
[[nodiscard]] QIcon severityIcon(Severity severity);

//! Combined verdict for display, e.g. "Likely transcode" or "Genuine · Upsampled".
[[nodiscard]] QString combinedVerdictText(const TrackResult& result);

//! One translated sentence per reason.
[[nodiscard]] QString reasonText(const Reason& reason);
[[nodiscard]] QStringList reasonTexts(const AnalysisResult& analysis);

//! Rich-text tooltip: verdict headline, confidence and evidence bullets.
[[nodiscard]] QString verdictTooltip(const TrackResult& result);

//! Overlay label for the spectrogram cutoff line.
[[nodiscard]] QString cutoffLabel(const AnalysisResult& analysis);

/*!
 * Expands the tag format. Tokens: %verdict%, %cutoff%, %source%,
 * %confidence%, %hires%, %summary% (verdict with details, e.g.
 * "Likely transcode (19.64 kHz, ≈MP3 256k)").
 */
[[nodiscard]] QString formatTagValue(const QString& format, const TrackResult& result);

} // namespace Fooyin::FakeBitrate
