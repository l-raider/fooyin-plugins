/*
 * Fooyin AudioChecksum Plugin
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

#include "audiochecksumresult.h"

#include <QList>
#include <QString>

namespace Fooyin::AudioChecksum {

//! RFC 4180 quoting: wraps fields holding a comma, quote or line break.
[[nodiscard]] QString csvEscape(const QString& value);
//! One header line and one line per result (CRLF), with full paths.
[[nodiscard]] QString resultsToCsv(const QList<ChecksumResult>& results);
//! Writes UTF-8 with a BOM, atomically. Returns an error message, empty on success.
[[nodiscard]] QString writeCsvFile(const QString& path, const QList<ChecksumResult>& results);

} // namespace Fooyin::AudioChecksum
