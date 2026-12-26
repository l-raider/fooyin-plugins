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

#include <cstdint>
#include <optional>

namespace Fooyin::GenreTagger {

//! One track of a scan.
struct GenreResult
{
    enum class Status : uint8_t
    {
        Analysed, ///< suggestions are set
        Skipped,  ///< Nothing to fill in
        Error     ///< Decoding or analysis failure
    };

    Track track;
    Status status{Status::Analysed};
    PerField<ScoredNames> suggestions;           ///< Ranked, including unclear ones
    PerField<std::optional<QStringList>> edits;  ///< Set where the user changed the values; empty for "do not write"
    PerField<QStringList> stored;                ///< What the file has now
    PerField<bool> usable;                       ///< False when switched off, without its model, or not storable
    PerField<bool> saved;                        ///< The stored values were written in this session
    PerField<bool> added;                        ///< Suggestions were added and saved; the empty edit is not the user's
    PerField<ExistingTags> existingTags;         ///< From the scan, or the switches in the window
    PerField<int> limits;
    QString errorString;                         ///< Populated when status == Error
    QString saveError;                           ///< Why the last attempt to save failed
    QString saveNote;                            ///< What the last save had to leave out
    bool writable{true};                         ///< False when the source cannot store metadata
    PerField<FieldChange> changes;               ///< What saving would do; kept up to date by the results model
};

//! What saving @p result would do to @p field of a file with the @p stored values.
[[nodiscard]] FieldChange changeOf(const GenreResult& result, Field field, const QStringList& stored);

} // namespace Fooyin::GenreTagger
