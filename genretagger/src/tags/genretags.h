/*
 * Fooyin Genre Tagger Plugin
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

#include "rules/fieldchange.h"

#include <core/track.h>

#include <QString>

namespace Fooyin::GenreTagger {

//! Extra tags; the genre is one of fooyin's own fields.
constexpr auto StyleTag = "STYLE";
constexpr auto MoodTag  = "MOOD";

//! Identifies the audio of @p track: equal for a second copy of it in a playlist or an updated library record.
[[nodiscard]] QString trackIdentity(const Track& track);

/*!
 * The genre, style and mood of @p track. Empty for CUE tracks and chapters:
 * fooyin copies the container's tags into them, so they belong to the whole file.
 */
[[nodiscard]] PerField<QStringList> storedTags(const Track& track);
//! False for the style in WMA files, which fooyin does not write.
[[nodiscard]] bool canStore(const Track& track, Field field);

/*!
 * True when saving @p record would undo nothing in its file, given as @p file.
 *
 * Fooyin writes all tags of a record, so what another program changed since
 * fooyin read the file would be lost. Rating, play count and the order of
 * values are ignored, and so are ReplayGain values that only the record has.
 */
[[nodiscard]] bool sameTags(const Track& file, const Track& record);

} // namespace Fooyin::GenreTagger
