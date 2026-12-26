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

#include <cstddef>
#include <span>
#include <vector>

namespace Fooyin::GenreTagger {

//! Scores of some patches, patch by patch.
struct PatchScores
{
    std::vector<float> styles; ///< EffnetStyleCount values per patch
    std::vector<float> tags;   ///< JamendoTagCount values per patch
    std::vector<float> moods;  ///< BasicMoods.size() values per patch; empty when not asked for
};

//! Gives scores to pieces of spectrogram. A scan uses one from several threads at once.
class Classifier
{
public:
    Classifier()          = default;
    virtual ~Classifier() = default;

    Classifier(const Classifier&)            = delete;
    Classifier& operator=(const Classifier&) = delete;

    //! @p patches holds PatchSize values each. @throws std::exception on failure.
    [[nodiscard]] virtual PatchScores classify(std::span<const float> patches, bool withMoods) = 0;
};

} // namespace Fooyin::GenreTagger
