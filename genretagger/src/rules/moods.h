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

#include "scoredname.h"

#include <QString>

#include <array>
#include <cstddef>
#include <span>

namespace Fooyin::GenreTagger {

//! One yes/no mood model.
struct MoodModel
{
    const char* name;           ///< As written to the tag
    const char* file;           ///< File name of the model
    std::size_t positiveOutput; ///< Which of its two outputs means "yes"
    float minimum;              ///< Minimum score with the normal strictness
};

// The minimums are from MTG-Jamendo (tools/genretagger_score.py): "Relaxed" says
// yes to most music and "Happy" rarely does.
constexpr std::array BasicMoods{
    MoodModel{.name = "Happy", .file = "mood_happy-discogs-effnet-1.onnx", .positiveOutput = 0, .minimum = 0.4F},
    MoodModel{.name = "Sad", .file = "mood_sad-discogs-effnet-1.onnx", .positiveOutput = 1, .minimum = 0.75F},
    MoodModel{
        .name = "Aggressive", .file = "mood_aggressive-discogs-effnet-1.onnx", .positiveOutput = 0, .minimum = 0.5F},
    MoodModel{.name = "Relaxed", .file = "mood_relaxed-discogs-effnet-1.onnx", .positiveOutput = 1, .minimum = 0.85F},
    MoodModel{.name = "Party", .file = "mood_party-discogs-effnet-1.onnx", .positiveOutput = 1, .minimum = 0.7F},
};

/*!
 * The basic moods, the clearest first. The models cannot be compared by score,
 * so what counts is how far each is above its own of the @p minimums, all of
 * which are below 1. Those that reach it are marked clear.
 */
[[nodiscard]] ScoredNames rankMoods(std::span<const float> scores, std::span<const float> minimums);

/*!
 * True when two moods cannot stand in one tag: they are equal, nearly the same
 * (Sad and Melancholic) or opposites (Happy and Sad). Case is ignored.
 */
[[nodiscard]] bool moodsExclude(const QString& a, const QString& b);

} // namespace Fooyin::GenreTagger
