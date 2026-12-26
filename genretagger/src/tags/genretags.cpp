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

#include "genretags.h"

#include <core/constants.h>

#include <QFileInfo>

#include <algorithm>
#include <cmath>
#include <map>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

namespace {

/*!
 * The extra tags without rating and play count, and without the track and disc
 * number, which are compared on their own. In M4A files fooyin can read what
 * it wrote itself back as such extra tags.
 */
std::map<QString, QStringList> comparedExtraTags(const Track& track)
{
    static const QStringList Ignored{u"FMPS_RATING"_s, u"RATING"_s, u"FMPS_PLAYCOUNT"_s, u"PLAYCOUNT"_s,
                                     u"TRACK"_s,       u"DISC"_s};
    std::map<QString, QStringList> tags;
    for(const auto& [name, values] : track.extraTags()) {
        if(!Ignored.contains(name)) {
            tags[name] = values;
        }
    }
    return tags;
}

bool sameExtraTags(const Track& file, const Track& record)
{
    return std::ranges::equal(comparedExtraTags(file), comparedExtraTags(record), [](const auto& a, const auto& b) {
        return a.first == b.first && sameValues(a.second, b.second);
    });
}

//! Fooyin rounds the values when it writes them.
bool sameReplayGain(bool inFile, float file, float record)
{
    return !inFile || std::abs(file - record) < 0.011F;
}

//! Fooyin joins several performers into one value when it writes M4A files.
QStringList performersOf(const Track& track)
{
    return track.performer().split(QLatin1String{Constants::UnitSeparator});
}

} // namespace

QString trackIdentity(const Track& track)
{
    // uniqueFilepath() tells CUE tracks and chapters apart, but not subsongs.
    return track.uniqueFilepath() + u'|' + QString::number(track.subsong());
}

PerField<QStringList> storedTags(const Track& track)
{
    if(track.isBoundedSegment()) {
        return {};
    }
    return {track.genres(), track.extraTag(QLatin1String{StyleTag}), track.extraTag(QLatin1String{MoodTag})};
}

bool canStore(const Track& track, Field field)
{
    if(field != Field::Style) {
        return true;
    }
    const QString suffix = QFileInfo{track.filepath()}.suffix().toLower();
    return suffix != "wma"_L1 && suffix != "asf"_L1;
}

bool sameTags(const Track& file, const Track& record)
{
    return file.title() == record.title() && file.album() == record.album() && file.comment() == record.comment()
        && file.date() == record.date() && file.trackNumber() == record.trackNumber()
        && file.trackTotal() == record.trackTotal() && file.discNumber() == record.discNumber()
        && file.discTotal() == record.discTotal() && sameValues(file.artists(), record.artists())
        && sameValues(file.albumArtists(), record.albumArtists()) && sameValues(file.genres(), record.genres())
        && sameValues(file.composers(), record.composers()) && sameValues(performersOf(file), performersOf(record))
        && sameReplayGain(file.hasTrackGain(), file.rgTrackGain(), record.rgTrackGain())
        && sameReplayGain(file.hasTrackPeak(), file.rgTrackPeak(), record.rgTrackPeak())
        && sameReplayGain(file.hasAlbumGain(), file.rgAlbumGain(), record.rgAlbumGain())
        && sameReplayGain(file.hasAlbumPeak(), file.rgAlbumPeak(), record.rgAlbumPeak())
        && sameExtraTags(file, record);
}

} // namespace Fooyin::GenreTagger
