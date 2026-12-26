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

#include "genretaggerresult.h"

namespace Fooyin::GenreTagger {

FieldChange changeOf(const GenreResult& result, Field field, const QStringList& stored)
{
    if(!result.usable[field] || result.status != GenreResult::Status::Analysed) {
        return {.shown = {}, .value = stored, .writes = false};
    }
    return fieldChange(field, result.suggestions[field], result.edits[field], stored, result.existingTags[field],
                       result.limits[field]);
}

} // namespace Fooyin::GenreTagger
