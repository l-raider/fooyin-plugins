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

#include "scan/trackresult.h"

#include <QList>
#include <QString>

namespace Fooyin::FakeBitrate {

//! RFC 4180 field quoting (quotes fields containing comma, quote, CR or LF).
[[nodiscard]] QString csvEscape(const QString& value);

/*!
 * CSV document (CRLF line endings, no BOM) with one row per result:
 * Verdict, Hi-res, Confidence, Path, Format, Cutoff (Hz), Wall (dB),
 * Floor (dB), Estimated source, Effective bits, Reasons.
 */
[[nodiscard]] QString resultsToCsv(const QList<TrackResult>& results);

//! Atomically writes UTF-8 with BOM (for spreadsheet apps). Returns an error message or empty.
[[nodiscard]] QString writeCsvFile(const QString& path, const QList<TrackResult>& results);

} // namespace Fooyin::FakeBitrate
