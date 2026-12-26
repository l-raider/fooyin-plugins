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

#include "scoreaverage.h"

#include "audio/patchextractor.h"

#include <algorithm>
#include <numeric>
#include <utility>

namespace Fooyin::GenreTagger {

namespace {

//! Mean spectrogram value below which a patch is silent, as in NoShitTunes.
constexpr float SilenceLevel = 0.05F;

template <typename T>
void addTo(std::vector<double>& sums, std::span<const T> values)
{
    sums.resize(std::max(sums.size(), values.size()));
    for(std::size_t i{0}; i < values.size(); ++i) {
        sums[i] += values[i];
    }
}

} // namespace

void ScoreAverage::add(std::span<const float> patches, const PatchScores& scores)
{
    const std::size_t count = patches.size() / PatchSize;
    if(count == 0) {
        return;
    }
    const std::size_t styles = scores.styles.size() / count;
    const std::size_t tags   = scores.tags.size() / count;
    const std::size_t moods  = scores.moods.size() / count;
    for(std::size_t i{0}; i < count; ++i) {
        const auto patch  = patches.subspan(i * PatchSize, PatchSize);
        const bool silent = std::accumulate(patch.begin(), patch.end(), 0.0F) < SilenceLevel * PatchSize;
        if(silent && !hasSound()) {
            continue;
        }
        if(!silent && m_silent.count > 0) {
            m_total.count += m_silent.count;
            addTo<double>(m_total.styles, m_silent.styles);
            addTo<double>(m_total.tags, m_silent.tags);
            addTo<double>(m_total.moods, m_silent.moods);
            m_silent = {};
        }
        Sums& sums = silent ? m_silent : m_total;
        ++sums.count;
        addTo<float>(sums.styles, std::span{scores.styles}.subspan(i * styles, styles));
        addTo<float>(sums.tags, std::span{scores.tags}.subspan(i * tags, tags));
        addTo<float>(sums.moods, std::span{scores.moods}.subspan(i * moods, moods));
    }
}

bool ScoreAverage::hasSound() const
{
    return m_total.count > 0;
}

PatchScores ScoreAverage::result() const
{
    const auto average = [this](const std::vector<double>& sums) {
        std::vector<float> values(sums.size());
        std::ranges::transform(sums, values.begin(), [this](double sum) {
            return static_cast<float>(sum / static_cast<double>(m_total.count));
        });
        return values;
    };
    return {.styles = average(m_total.styles), .tags = average(m_total.tags), .moods = average(m_total.moods)};
}

} // namespace Fooyin::GenreTagger
