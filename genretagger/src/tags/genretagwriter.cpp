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

#include "genretagwriter.h"

#include "genretags.h"

#include <core/coresettings.h>

#include <QCoreApplication>
#include <QMimeDatabase>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

namespace {

bool hasOnlyId3v1(const Track& file)
{
    return file.tagTypes() == QStringList{u"ID3v1"_s};
}

//! True when fooyin is going to write ID3v2.3 to the MP3 @p file.
bool writesId3v23(const Track& file)
{
    // Fooyin's advanced setting "ID3v2 version"; 4 is its default.
    if(FySettings{}.value("Tagging/Id3v2WriteVersion"_L1, 4).toInt() != 3) {
        return false;
    }
    const QStringList types = file.tagTypes();
    return QMimeDatabase{}.mimeTypeForFile(file.filepath()).name() == "audio/mpeg"_L1
        && (types.isEmpty()
            || std::ranges::any_of(types, [](const QString& type) { return type.startsWith("ID3v2"_L1); }));
}

} // namespace

PreparedWrite prepareWrite(const GenreResult& result, const TagAccess& tags)
{
    const auto failed = [&result](const char* error) {
        PreparedWrite prepared;
        prepared.current = result.track;
        prepared.error   = QCoreApplication::translate("GenreTagger", error);
        return prepared;
    };

    // A track that is only in a playlist has no record: the scanned one is all there is.
    PreparedWrite prepared;
    prepared.current = result.track;
    if(result.track.isInDatabase()) {
        const Track record = tags.currentRecord(result.track);
        if(record.isValid()) {
            if(record.filepath() != result.track.filepath() || record.subsong() != result.track.subsong()
               || record.isBoundedSegment()) {
                return failed(QT_TRANSLATE_NOOP("GenreTagger", "The library now has another file for this track. "
                                                               "Analyse it again."));
            }
            prepared.current = record;
        }
        else if(result.track.isInLibrary()) {
            return failed(QT_TRANSLATE_NOOP("GenreTagger", "This track is no longer in the library."));
        }
    }
    if(!result.writable) {
        return failed(QT_TRANSLATE_NOOP("GenreTagger", "Fooyin cannot write tags to this track."));
    }

    const auto stored = storedTags(prepared.current);
    bool changes{false};
    for(const Field field : AllFields) {
        if(const FieldChange change = changeOf(result, field, stored[field]); change.writes) {
            prepared.values[field] = change.value;
            changes                = true;
        }
    }
    if(!changes) {
        return prepared;
    }

    const Track file = tags.readFile(prepared.current);
    if(!file.isValid()) {
        return failed(QT_TRANSLATE_NOOP("GenreTagger", "Fooyin could not read the tags of this file."));
    }
    if(!sameTags(file, prepared.current)) {
        return failed(QT_TRANSLATE_NOOP("GenreTagger", "The tags were changed in another program, or an earlier save is "
                                                       "still waiting. Use Reload tags from files, then save again."));
    }
    if(hasOnlyId3v1(file)) {
        return failed(QT_TRANSLATE_NOOP("GenreTagger", "This file only has an ID3v1 tag, which knows only a fixed list of "
                                                       "genres: the old genre could be erased. Add an ID3v2 tag with "
                                                       "another program, then use Reload tags from files."));
    }

    if(writesId3v23(file)) {
        auto& genres   = prepared.values[Field::Genre];
        auto& moods    = prepared.values[Field::Mood];
        const bool cut = moods || (genres && genres->size() > 1);
        moods.reset();
        if(genres) {
            genres = QStringList{genres->first()};
            if(*genres == stored[Field::Genre]) {
                genres.reset();
            }
        }
        if(!genres && !prepared.values[Field::Style]) {
            return failed(QT_TRANSLATE_NOOP("GenreTagger", "Fooyin is set to write ID3v2.3 tags, which have room for one "
                                                           "genre and no mood."));
        }
        if(cut) {
            prepared.note = QCoreApplication::translate("GenreTagger", "Saved without mood and further genres: fooyin is "
                                                                       "set to write ID3v2.3 tags, which have no room "
                                                                       "for them.");
        }
    }

    // Removing a tag leaves a marker in Track::removedTags() that outlives the
    // write and that setting the tag again does not clear. Fooyin's tag writer
    // applies removals after new values, so it would erase the new value and
    // still report success. Only reloading the track from its file drops it.
    Track tagged              = prepared.current;
    const QStringList removed = tagged.removedTags();
    for(const auto& [field, tag] : {std::pair{Field::Style, StyleTag}, std::pair{Field::Mood, MoodTag}}) {
        if(!prepared.values[field]) {
            continue;
        }
        const QString name = QString::fromLatin1(tag);
        if(removed.contains(name, Qt::CaseInsensitive)) {
            return failed(QT_TRANSLATE_NOOP("GenreTagger", "The style or mood was removed earlier in this session. Use "
                                                           "Reload tags from files, then save again."));
        }
        tagged.replaceExtraTag(name, *prepared.values[field]);
    }
    if(prepared.values[Field::Genre]) {
        tagged.setGenres(*prepared.values[Field::Genre]);
    }
    prepared.track = std::move(tagged);
    return prepared;
}

} // namespace Fooyin::GenreTagger
