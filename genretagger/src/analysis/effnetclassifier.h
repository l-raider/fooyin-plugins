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

#include "onnx/onnxmodel.h"

#include <QString>

#include <optional>
#include <vector>

namespace Fooyin::GenreTagger {

//! File name of Discogs-EffNet.
constexpr auto EffnetFile = "discogs-effnet-bsdynamic-1.onnx";
//! File name of the MTG-Jamendo genre model.
constexpr auto JamendoFile = "mtg_jamendo_genre-discogs-effnet-1.onnx";

/*!
 * Discogs-EffNet, and the MTG-Jamendo genre model and the mood models, which
 * run on its output.
 *
 * The models are loaded when they are first needed. One call runs at a time in
 * the whole process, with all its threads: several tracks at once would be
 * slower and need more memory.
 */
class EffnetClassifier : public Classifier
{
public:
    EffnetClassifier(QString modelDirectory, int threads);

    [[nodiscard]] PatchScores classify(std::span<const float> patches, bool withMoods) override;

    [[nodiscard]] int threads() const;

private:
    QString m_directory;
    int m_threads;
    std::optional<OnnxModel> m_effnet;
    std::optional<OnnxModel> m_jamendo;
    std::vector<OnnxModel> m_moods; //!< In the order of BasicMoods
};

} // namespace Fooyin::GenreTagger
