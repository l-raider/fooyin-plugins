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

#include "rules/scoredname.h"

#include <QString>
#include <QStringList>

#include <cstddef>
#include <span>
#include <vector>

namespace Fooyin::GenreTagger {

//! Number of styles Discogs-EffNet gives a score for.
constexpr std::size_t EffnetStyleCount = 400;
//! Number of tags the MTG-Jamendo genre model gives a score for.
constexpr std::size_t JamendoTagCount = 87;

//! All MusicBrainz genres as they are written to tags, in alphabetical order.
[[nodiscard]] const QStringList& genreNames();
//! The MusicBrainz genre @p text names, with the right capitals. Empty when there is none.
[[nodiscard]] QString canonicalGenre(const QString& text);

/*!
 * Equal for names that differ only in case, accents, spaces and punctuation.
 * "&", "n" and "and" are the same word: "Drum & Bass", "Drum n Bass".
 */
[[nodiscard]] QString compareKey(const QString& name);
//! True when @p stored, which may be a Discogs name such as "Prog Rock", stands for the MusicBrainz genre @p genre.
[[nodiscard]] bool isSameGenre(const QString& genre, const QString& stored);

/*!
 * Improves the @p styles scores of Discogs-EffNet with the @p tags scores of
 * the MTG-Jamendo genre model. It knows few genres, but tells kinds of music
 * apart better: a style gains when the model hears its kind of music more than
 * usual. The best style gets the score the best one had before, so a minimum
 * score keeps its meaning.
 */
[[nodiscard]] std::vector<float> withJamendoTags(std::span<const float> styles, std::span<const float> tags);

/*!
 * The best Discogs styles for the @p scores of Discogs-EffNet, without
 * duplicates. Those from @p minimum are marked clear.
 */
[[nodiscard]] ScoredNames rankStyles(std::span<const float> scores, float minimum);
/*!
 * The best MusicBrainz genres. Styles that are no genre are left out. With
 * @p broader, only kinds of music such as House, Metal and Jazz are named.
 */
[[nodiscard]] ScoredNames rankGenres(std::span<const float> scores, float minimum, bool broader = false);

} // namespace Fooyin::GenreTagger
