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

#include "keytags.h"

#include <QFile>
#include <QMimeDatabase>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer {

QString trackIdentity(const Track& track)
{
    // uniqueFilepath() tells CUE tracks and chapters apart, but not subsongs.
    return track.uniqueFilepath() + u'|' + QString::number(track.subsong());
}

KeyTags keyTagsOf(const Track& track)
{
    if(track.isBoundedSegment()) {
        return {};
    }
    return {.initialKey = track.extraTag(QLatin1String{InitialKeyField}),
            .key        = track.extraTag(QLatin1String{KeyField})};
}

std::optional<MusicalKey> storedKey(const KeyTags& tags)
{
    const auto key = parseFirstKey(tags.initialKey);
    return key ? key : parseFirstKey(tags.key);
}

QString storedKeyText(const KeyTags& tags)
{
    for(const QStringList& values : {tags.initialKey, tags.key}) {
        for(const QString& value : values) {
            if(parseKey(value)) {
                return value;
            }
        }
    }
    return (tags.initialKey.isEmpty() ? tags.key : tags.initialKey).join(u"; "_s);
}

bool updatesKeyField(const QString& filepath)
{
    // As audioFileFormat() and detectAudioFileFormat() in fooyin's taglibparser.cpp.
    const QMimeDatabase database;
    QString type = database.mimeTypeForFile(filepath).name();
    if(type == "audio/ogg"_L1 || type == "audio/x-vorbis+ogg"_L1) {
        QFile file{filepath};
        if(file.open(QIODevice::ReadOnly)) {
            type = database.mimeTypeForData(&file).name();
        }
    }
    static constexpr std::array Types{
        "audio/flac"_L1,   "audio/x-flac"_L1,    "audio/ogg"_L1,  "audio/x-vorbis+ogg"_L1,
        "audio/vorbis"_L1, "application/ogg"_L1, "audio/opus"_L1, "audio/x-opus+ogg"_L1,
    };
    return std::ranges::contains(Types, type);
}

bool keyFieldBlocksWriting(const Track& track)
{
    if(!track.hasExtraTag(QLatin1String{KeyField})) {
        return false;
    }
    const QString type = QMimeDatabase{}.mimeTypeForFile(track.filepath()).name();
    static constexpr std::array Types{"audio/mp4"_L1, "video/mp4"_L1, "audio/vnd.audible.aax"_L1};
    return std::ranges::contains(Types, type);
}

KeyChange keyChange(const KeyTags& tags, bool withKeyField, MusicalKey key, const QString& text)
{
    if(tags.isEmpty()) {
        return KeyChange::Add;
    }

    const bool hasKeyField = withKeyField && !tags.key.isEmpty();
    const auto exact       = [&text](const QStringList& values) { return values == QStringList{text}; };
    if(exact(tags.initialKey) && (!hasKeyField || exact(tags.key))) {
        return KeyChange::None;
    }

    // Every value has to name the key: "8A" beside "9A" is more than notation.
    const auto sameKey = [key](const QStringList& values) {
        return !values.isEmpty() && std::ranges::all_of(values, [key](const QString& value) { return parseKey(value) == key; });
    };
    if(sameKey(tags.initialKey) && (!hasKeyField || sameKey(tags.key))) {
        return KeyChange::Notation;
    }
    return KeyChange::Replace;
}

std::optional<Track> withKeyTags(Track track, bool withKeyField, const QString& text)
{
    QStringList fields{QString::fromLatin1(InitialKeyField)};
    if(withKeyField && track.hasExtraTag(QLatin1String{KeyField})) {
        fields.append(QString::fromLatin1(KeyField));
    }
    const QStringList removed = track.removedTags();
    for(const QString& field : std::as_const(fields)) {
        if(removed.contains(field, Qt::CaseInsensitive)) {
            return {};
        }
        track.replaceExtraTag(field, text);
    }
    return track;
}

} // namespace Fooyin::KeyAnalyzer
