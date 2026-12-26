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

#include <QList>
#include <QString>

namespace Fooyin::GenreTagger {

//! Something a model suggests for a tag.
struct ScoredName
{
    QString name;
    float score{0.0F};  ///< As the model gave it, 0 to 1
    bool clear{false};  ///< The score reaches the minimum: used without asking. Others are only offered

    friend bool operator==(const ScoredName&, const ScoredName&) = default;
};

using ScoredNames = QList<ScoredName>;

} // namespace Fooyin::GenreTagger
