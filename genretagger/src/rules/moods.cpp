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

#include "moods.h"

#include <algorithm>
#include <utility>
#include <vector>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

namespace {

// Also with words the basic models do not give: they can be in the file already.
constexpr std::array Excluding{
    // Opposites
    std::pair{"Happy"_L1, "Sad"_L1},
    std::pair{"Happy"_L1, "Melancholic"_L1},
    std::pair{"Party"_L1, "Sad"_L1},
    std::pair{"Sad"_L1, "Upbeat"_L1},
    std::pair{"Sad"_L1, "Uplifting"_L1},
    std::pair{"Sad"_L1, "Positive"_L1},
    std::pair{"Soft"_L1, "Heavy"_L1},
    std::pair{"Soft"_L1, "Aggressive"_L1},
    std::pair{"Aggressive"_L1, "Relaxed"_L1},
    std::pair{"Aggressive"_L1, "Calm"_L1},
    std::pair{"Energetic"_L1, "Calm"_L1},
    std::pair{"Energetic"_L1, "Relaxed"_L1},
    // Nearly the same
    std::pair{"Sad"_L1, "Melancholic"_L1},
    std::pair{"Calm"_L1, "Relaxed"_L1},
    std::pair{"Positive"_L1, "Upbeat"_L1},
    std::pair{"Positive"_L1, "Uplifting"_L1},
    std::pair{"Upbeat"_L1, "Uplifting"_L1},
};

} // namespace

ScoredNames rankMoods(std::span<const float> scores, std::span<const float> minimums)
{
    std::vector<std::pair<float, ScoredName>> ranked;
    for(std::size_t i{0}; i < std::min({scores.size(), minimums.size(), BasicMoods.size()}); ++i) {
        const float rank = (scores[i] - minimums[i]) / (1.0F - minimums[i]);
        ranked.emplace_back(rank, ScoredName{.name  = QString::fromLatin1(BasicMoods.at(i).name),
                                             .score = scores[i],
                                             .clear = scores[i] >= minimums[i]});
    }
    std::ranges::stable_sort(ranked, std::ranges::greater{}, [](const auto& entry) { return entry.first; });

    ScoredNames names;
    for(auto& [rank, name] : ranked) {
        names.append(std::move(name));
    }
    return names;
}

bool moodsExclude(const QString& a, const QString& b)
{
    const QString first  = a.trimmed();
    const QString second = b.trimmed();
    const auto same      = [](const QString& text, QLatin1StringView word) {
        return text.compare(word, Qt::CaseInsensitive) == 0;
    };
    return first.compare(second, Qt::CaseInsensitive) == 0 || std::ranges::any_of(Excluding, [&](const auto& pair) {
               return (same(first, pair.first) && same(second, pair.second))
                   || (same(first, pair.second) && same(second, pair.first));
           });
}

} // namespace Fooyin::GenreTagger
