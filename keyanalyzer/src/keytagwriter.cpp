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

#include "keytagwriter.h"

#include <QCoreApplication>

namespace Fooyin::KeyAnalyzer {

PreparedWrite prepareWrite(const KeyResult& result, const Track& record, bool includeConversions)
{
    const auto failed = [&result](const char* error) {
        return PreparedWrite{
            .current = result.track, .track = {}, .error = QCoreApplication::translate("KeyAnalyzer", error)};
    };

    // A track that is only in a playlist has no record: the scanned one is all there is.
    Track current = result.track;
    if(result.track.isInDatabase()) {
        if(record.isValid()) {
            if(record.filepath() != result.track.filepath() || record.subsong() != result.track.subsong()
               || record.isBoundedSegment()) {
                return failed(QT_TRANSLATE_NOOP("KeyAnalyzer", "The library now has another file for this track. "
                                                               "Analyse it again."));
            }
            current = record;
        }
        else if(result.track.isInLibrary()) {
            return failed(QT_TRANSLATE_NOOP("KeyAnalyzer", "This track is no longer in the library."));
        }
    }
    if(!result.key || !result.writable) {
        return failed(QT_TRANSLATE_NOOP("KeyAnalyzer", "There is no key that can be saved to this track."));
    }

    const KeyChange change = keyChange(keyTagsOf(current), result.withKeyField, *result.key, result.keyText());
    if(change == KeyChange::None || (change == KeyChange::Notation && !includeConversions)) {
        return {.current = current, .track = {}, .error = {}};
    }

    if(keyFieldBlocksWriting(current)) {
        return failed(QT_TRANSLATE_NOOP("KeyAnalyzer", "This M4A file also has a KEY field, whose old value fooyin would "
                                                       "store instead of the new key. Remove KEY in the tag editor, then "
                                                       "save again."));
    }

    auto tagged = withKeyTags(current, result.withKeyField, result.keyText());
    if(!tagged) {
        return failed(QT_TRANSLATE_NOOP("KeyAnalyzer", "This key was removed earlier in this session. Use Reload tags "
                                                       "from files, then save again."));
    }
    return {.current = std::move(current), .track = std::move(tagged), .error = {}};
}

} // namespace Fooyin::KeyAnalyzer
