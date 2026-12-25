/*
 * Fooyin Key Analyzer Plugin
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

#include "keyanalyzerresult.h"

#include <core/library/musiclibrary.h>
#include <core/track.h>

#include <QString>

#include <functional>
#include <optional>

namespace Fooyin::KeyAnalyzer {

//! What the results window needs of the library.
struct TagAccess
{
    //! Writes the metadata of a track to its file.
    std::function<WriteRequest(const Track&)> write;
    //! The library's present record of a track, invalid when there is none.
    std::function<Track(const Track&)> currentRecord;
};

//! The next step for one file that is to be saved. With neither a track nor an error it needs no writing any more.
struct PreparedWrite
{
    Track current;              ///< The record the decision was based on
    std::optional<Track> track; ///< What to write
    QString error;              ///< Why it cannot be written
};

/*!
 * Prepares saving @p result based on @p record, the library's present record.
 *
 * Fooyin writes a full metadata snapshot, so the key is applied to the present
 * record: edits made after the scan are preserved, and a KEY field added or
 * removed since then is treated correctly.
 */
[[nodiscard]] PreparedWrite prepareWrite(const KeyResult& result, const Track& record, bool includeConversions);

} // namespace Fooyin::KeyAnalyzer
