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

#include "effnetclassifier.h"

#include "audio/patchextractor.h"
#include "genre/genres.h"
#include "rules/moods.h"

#include <QDir>

#include <array>
#include <cstdint>
#include <mutex>
#include <utility>

namespace Fooyin::GenreTagger {

namespace {

constexpr std::size_t EmbeddingSize = 1280;

std::mutex& modelMutex()
{
    static std::mutex mutex;
    return mutex;
}

} // namespace

EffnetClassifier::EffnetClassifier(QString modelDirectory, int threads)
    : m_directory{std::move(modelDirectory)}
    , m_threads{threads}
{ }

int EffnetClassifier::threads() const
{
    return m_threads;
}

PatchScores EffnetClassifier::classify(std::span<const float> patches, bool withMoods)
{
    const std::size_t count = patches.size() / PatchSize;
    if(count == 0) {
        return {};
    }
    const std::scoped_lock lock{modelMutex()};

    const QDir directory{m_directory};
    if(!m_effnet) {
        m_effnet.emplace(directory.filePath(QString::fromLatin1(EffnetFile)), "melspectrogram",
                         std::vector<std::string>{"activations", "embeddings"}, m_threads);
    }
    if(!m_jamendo) {
        // Tiny, as the mood models.
        m_jamendo.emplace(directory.filePath(QString::fromLatin1(JamendoFile)), "embeddings",
                          std::vector<std::string>{"activations"}, 1);
    }
    if(withMoods && m_moods.empty()) {
        std::vector<OnnxModel> models;
        for(const MoodModel& mood : BasicMoods) {
            // Tiny models: a second thread would only cost time.
            models.emplace_back(directory.filePath(QString::fromLatin1(mood.file)), "embeddings",
                                std::vector<std::string>{"activations"}, 1);
        }
        m_moods = std::move(models);
    }

    const auto rows = static_cast<int64_t>(count);
    auto output     = m_effnet->run(patches.first(count * PatchSize), std::array<int64_t, 3>{rows, PatchFrames, MelBands},
                                    std::array<std::size_t, 2>{EffnetStyleCount, EmbeddingSize});

    auto tags = m_jamendo->run(output[1], std::array<int64_t, 2>{rows, EmbeddingSize},
                               std::array<std::size_t, 1>{JamendoTagCount});

    PatchScores scores{.styles = std::move(output[0]), .tags = std::move(tags[0]), .moods = {}};
    if(withMoods) {
        scores.moods.resize(count * BasicMoods.size());
        for(std::size_t m{0}; m < BasicMoods.size(); ++m) {
            const auto answers = m_moods[m].run(output[1], std::array<int64_t, 2>{rows, EmbeddingSize},
                                                std::array<std::size_t, 1>{2});
            for(std::size_t i{0}; i < count; ++i) {
                scores.moods[i * BasicMoods.size() + m] = answers[0][i * 2 + BasicMoods.at(m).positiveOutput];
            }
        }
    }
    return scores;
}

} // namespace Fooyin::GenreTagger
