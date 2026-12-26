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

#include "musicalkey.h"

#include <core/track.h>

#include <QString>
#include <QStringList>

#include <cstdint>
#include <optional>

namespace Fooyin::KeyAnalyzer {

//! The key field: TKEY in ID3v2, and what Mixxx prefers in FLAC, Ogg and Opus.
constexpr auto InitialKeyField = "INITIALKEY";
//! Used by Rapid Evolution. Read as a fallback, and kept in step in some formats.
constexpr auto KeyField = "KEY";

//! The key fields of a track as stored.
struct KeyTags
{
    QStringList initialKey;
    QStringList key;

    [[nodiscard]] bool isEmpty() const
    {
        return initialKey.isEmpty() && key.isEmpty();
    }

    friend bool operator==(const KeyTags&, const KeyTags&) = default;
};

//! Identifies the audio of @p track: equal for a second copy of it in a playlist or an updated library record.
[[nodiscard]] QString trackIdentity(const Track& track);

/*!
 * The key fields of @p track. Empty for CUE tracks and chapters: fooyin copies
 * the container's tags into them, so a key there belongs to the whole file.
 */
[[nodiscard]] KeyTags keyTagsOf(const Track& track);

//! The key @p tags name: the first valid value of INITIALKEY, else of KEY.
[[nodiscard]] std::optional<MusicalKey> storedKey(const KeyTags& tags);
//! The text storedKey() was read from; without a valid key, whatever is stored.
[[nodiscard]] QString storedKeyText(const KeyTags& tags);

/*!
 * True for FLAC, Ogg and Opus files, where an existing KEY field gets the same
 * value as INITIALKEY, as in Mixxx. Decides like fooyin's tag reader, which
 * looks inside files named .ogg.
 */
[[nodiscard]] bool updatesKeyField(const QString& filepath);

/*!
 * True for an MP4 file with a KEY field. Fooyin 0.16.2 cannot write another
 * key to it: it finds existing fields by the end of their name, so on every
 * write the value of KEY lands in INITIALKEY and the KEY field disappears.
 */
[[nodiscard]] bool keyFieldBlocksWriting(const Track& track);

//! What writing a key would change in a file.
enum class KeyChange : uint8_t
{
    Add,      ///< There is no key field yet
    None,     ///< All fields to be written hold exactly the requested text
    Notation, ///< They hold the same key in another notation
    Replace,  ///< A field is missing, not a key or a different key
};

/*!
 * Compares @p tags with @p key written as @p text. Only the fields that would
 * be written count: INITIALKEY and, with @p withKeyField, an existing KEY.
 */
[[nodiscard]] KeyChange keyChange(const KeyTags& tags, bool withKeyField, MusicalKey key, const QString& text);

/*!
 * @p track with @p text in the fields to be written, or nullopt when fooyin
 * would not store it.
 *
 * Removing a tag leaves a marker in Track::removedTags() that outlives the
 * write and that setting the tag again does not clear. Fooyin's tag writer
 * applies removals after new values, so it would erase the key and still
 * report success. Only reloading the track from its file drops the marker.
 */
[[nodiscard]] std::optional<Track> withKeyTags(Track track, bool withKeyField, const QString& text);

} // namespace Fooyin::KeyAnalyzer
