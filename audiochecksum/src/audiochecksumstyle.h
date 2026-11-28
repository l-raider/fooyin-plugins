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

#include <core/track.h>

#include <QColor>
#include <QIcon>
#include <QString>

#include <cstdint>

namespace Fooyin::AudioChecksum {

//! How a result is shown: the same scale and colours as the other plugins.
enum class Severity : uint8_t
{
    Good = 0,
    Warning,
    Serious,
    Critical,
    Neutral,
};

[[nodiscard]] QColor severityColour(Severity severity);
//! A filled circle in the severity colour with a glyph (✔ ? ↑ ✖ –).
[[nodiscard]] QIcon severityIcon(Severity severity);
//! Sort rank: higher is more severe.
[[nodiscard]] int severityRank(Severity severity);
//! File name with extension (Track::filename() drops the extension).
[[nodiscard]] QString displayFileName(const Track& track);

} // namespace Fooyin::AudioChecksum
