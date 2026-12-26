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

// Test signals and a stand-in for the models, shared by the worker and dialog tests.

#include "analysis/classifier.h"
#include "audio/patchextractor.h"
#include "genre/genres.h"
#include "genre/genretable.h"
#include "rules/moods.h"

#include <QString>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <vector>

namespace Fooyin::GenreTagger::TestSupport {

//! White noise with an amplitude of @p level.
inline std::vector<float> noise(int sampleRate, double seconds, float level = 0.25F)
{
    std::vector<float> out(static_cast<std::size_t>(seconds * sampleRate));
    uint32_t state{1};
    for(float& sample : out) {
        state  = state * 1664525U + 1013904223U;
        sample = level * (static_cast<float>(state) / 2147483648.0F - 1.0F);
    }
    return out;
}

//! Position of the first style named @p style in the output of Discogs-EffNet.
inline std::size_t styleOutput(const char* style)
{
    for(const StyleRow& row : styleTable()) {
        if(row.effnetOutput >= 0 && QString::fromUtf8(row.style) == QString::fromUtf8(style)) {
            return static_cast<std::size_t>(row.effnetOutput);
        }
    }
    throw std::runtime_error{style};
}

//! Gives every patch the same scores: Deep House, House and Prog Rock; Happy and Party.
class FakeClassifier : public Classifier
{
public:
    FakeClassifier()
        : styles(EffnetStyleCount)
    {
        styles[styleOutput("Deep House")] = 0.6F;
        styles[styleOutput("House")]      = 0.4F;
        styles[styleOutput("Prog Rock")]  = 0.3F;
        styles[styleOutput("Techno")]     = 0.02F;
    }

    [[nodiscard]] PatchScores classify(std::span<const float> patches, bool withMoods) override
    {
        const std::scoped_lock lock{m_mutex};
        ++calls;
        if(fail) {
            throw std::runtime_error{"Simulated model failure"};
        }
        PatchScores scores;
        for(std::size_t i{0}; i < patches.size() / PatchSize; ++i) {
            ++this->patches;
            scores.styles.insert(scores.styles.end(), styles.begin(), styles.end());
            if(withMoods) {
                scores.moods.insert(scores.moods.end(), moods.begin(), moods.end());
            }
        }
        return scores;
    }

    std::vector<float> styles;
    std::vector<float> moods{0.9F, 0.1F, 0.1F, 0.1F, 0.8F};
    bool fail{false};
    std::atomic<int> calls{0};
    std::atomic<int> patches{0};

private:
    std::mutex m_mutex;
};

} // namespace Fooyin::GenreTagger::TestSupport
