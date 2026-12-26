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

#include "genretaggerresult.h"

#include <core/library/musiclibrary.h>
#include <core/track.h>

#include <QString>

#include <functional>
#include <optional>

namespace Fooyin::GenreTagger {

//! What the results window needs of the library.
struct TagAccess
{
    //! Writes the metadata of a track to its file.
    std::function<WriteRequest(const Track&)> write;
    //! The library's present record of a track, invalid when there is none.
    std::function<Track(const Track&)> currentRecord;
    //! Reads the tags of a track's file into a new track; invalid when that fails.
    std::function<Track(const Track&)> readFile;
};

//! The next step for one file that is to be saved. With neither a track nor an error it needs no writing any more.
struct PreparedWrite
{
    Track current;                               ///< The record the decision was based on
    std::optional<Track> track;                  ///< What to write
    PerField<std::optional<QStringList>> values; ///< The new values of the fields that change
    QString error;                               ///< Why it cannot be written
    QString note;                                ///< What has to be left out
};

/*!
 * Prepares saving @p result.
 *
 * Fooyin writes a full metadata snapshot, so the new values are applied to the
 * library's present record, and what to do with existing tags is decided again
 * for what that has: a genre typed after the scan is kept. The file is read
 * too, and left alone when another program has changed its tags.
 */
[[nodiscard]] PreparedWrite prepareWrite(const GenreResult& result, const TagAccess& tags);

} // namespace Fooyin::GenreTagger
