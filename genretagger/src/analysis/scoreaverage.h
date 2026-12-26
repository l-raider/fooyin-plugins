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

#include "classifier.h"

#include <cstddef>
#include <span>
#include <vector>

namespace Fooyin::GenreTagger {

//! Averages the scores of all patches of a track, except for silence at its start and end.
class ScoreAverage
{
public:
    //! Adds the @p scores of @p patches, which follow those of the call before.
    void add(std::span<const float> patches, const PatchScores& scores);

    //! False as long as every patch was silent.
    [[nodiscard]] bool hasSound() const;
    //! The averages; one value for each style, tag and mood.
    [[nodiscard]] PatchScores result() const;

private:
    struct Sums
    {
        std::size_t count{0};
        std::vector<double> styles;
        std::vector<double> tags;
        std::vector<double> moods;
    };

    Sums m_total;
    Sums m_silent; //!< Silent patches since the last one with sound: they count if sound follows
};

} // namespace Fooyin::GenreTagger
