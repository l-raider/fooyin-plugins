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

#include <cstdint>
#include <span>

namespace Fooyin::GenreTagger {

//! Whether the score of a style counts as "house" or "techno" for the styles where that decides the genre.
enum class StyleFamily : uint8_t
{
    Other,
    House,
    Techno,
};

//! One Discogs style and its MusicBrainz genre. All texts are UTF-8.
struct StyleRow
{
    const char* style;
    const char* genre;        ///< Empty when it is no genre, such as "Soundtrack"
    const char* houseGenre;   ///< Used instead when the track sounds more like house; mostly empty
    const char* technoGenre;  ///< Used instead when the track sounds more like techno; mostly empty
    const char* broadGenre;   ///< The kind of music, such as "House" or "Metal"; empty when it has none
    StyleFamily family;
    int effnetOutput;         ///< Position in the output of Discogs-EffNet, -1 when it does not know the style
    uint32_t jamendoTags;     ///< One bit for each row of jamendoTagTable() that speaks for this style
};

//! One tag of the MTG-Jamendo genre model.
struct JamendoTag
{
    int output;       ///< Position in the output of the model
    float usualScore; ///< Average on all kinds of music, as a logit
};

//! All MusicBrainz genres, written with capitals.
[[nodiscard]] std::span<const char* const> genreNameTable();
//! The styles of Discogs-EffNet and MAEST. Some names occur twice, under two parents.
[[nodiscard]] std::span<const StyleRow> styleTable();
//! The tags of the MTG-Jamendo genre model that are used.
[[nodiscard]] std::span<const JamendoTag> jamendoTagTable();

} // namespace Fooyin::GenreTagger
