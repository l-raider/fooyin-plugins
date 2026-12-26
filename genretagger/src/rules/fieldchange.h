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
#include <QStringList>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace Fooyin::GenreTagger {

//! The tags this plugin fills.
enum class Field : uint8_t
{
    Genre,
    Style,
    Mood,
};

constexpr std::array AllFields{Field::Genre, Field::Style, Field::Mood};

//! One value for each Field.
template <typename T>
class PerField
{
public:
    constexpr PerField() = default;
    constexpr PerField(T genre, T style, T mood)
        : m_values{std::move(genre), std::move(style), std::move(mood)}
    { }

    [[nodiscard]] constexpr T& operator[](Field field)
    {
        return m_values[std::to_underlying(field)];
    }
    [[nodiscard]] constexpr const T& operator[](Field field) const
    {
        return m_values[std::to_underlying(field)];
    }

    friend bool operator==(const PerField&, const PerField&) = default;

private:
    std::array<T, AllFields.size()> m_values{};
};

//! What to do with tags that are there already.
enum class ExistingTags : uint8_t
{
    FillIn = 0,    ///< Only write fields that are empty
    SkipWithGenre, ///< Leave tracks with a genre alone, otherwise as FillIn
    Replace,       ///< New values replace the old ones
    Add,           ///< New values go after the old ones
};

//! What saving would do to one field.
struct FieldChange
{
    QStringList shown;  ///< The new values for the results table; with ExistingTags::Add only the additions
    QStringList value;  ///< All values the field has after saving
    bool writes{false}; ///< False when saving leaves the field as it is
};

/*!
 * Decides what to write to @p field.
 *
 * @p suggestions are ranked, @p stored is what the file has. An @p edit by the
 * user wins over the suggestions, and over a stored value; an empty one means
 * that the field is not written. An existing tag is never removed.
 * @p limit counts all values of the field. Edits may exceed it.
 */
[[nodiscard]] FieldChange fieldChange(Field field, const ScoredNames& suggestions,
                                      const std::optional<QStringList>& edit, const QStringList& stored,
                                      ExistingTags existing, int limit);

/*!
 * True when a track with @p stored tags needs no analysis. Only the @p wanted
 * fields count. Replacing or adding to one of them wins over SkipWithGenre.
 */
[[nodiscard]] bool needsNoAnalysis(const PerField<QStringList>& stored, const PerField<bool>& wanted,
                                   const PerField<ExistingTags>& existing);

//! Equal apart from the order.
[[nodiscard]] bool sameValues(QStringList a, QStringList b);
//! The values as shown in a cell: "House; Techno".
[[nodiscard]] QString joinValues(const QStringList& values);
//! The values in a cell typed by the user, without empty ones and duplicates.
[[nodiscard]] QStringList splitValues(const QString& text);

} // namespace Fooyin::GenreTagger
