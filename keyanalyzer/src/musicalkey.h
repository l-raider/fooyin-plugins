/*
 * Fooyin Key Analyzer Plugin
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

#include <QString>
#include <QStringList>

#include <optional>

namespace Fooyin::KeyAnalyzer {

//! How a key is written. The values are stored in the settings.
enum class KeyNotation : int
{
    Camelot     = 0, ///< 8A, 8B
    OpenKey     = 1, ///< 1m, 1d
    Traditional = 2, ///< Am, C (the ID3 spellings Mixxx uses)
};

//! One of the 24 major and minor keys.
class MusicalKey
{
public:
    //! @p tonic in semitones above C; any integer is reduced to an octave.
    constexpr MusicalKey(int tonic, bool major)
        : m_tonic{((tonic % 12) + 12) % 12}
        , m_major{major}
    { }

    //! Semitones above C, 0 to 11.
    [[nodiscard]] constexpr int tonic() const
    {
        return m_tonic;
    }

    [[nodiscard]] constexpr bool isMajor() const
    {
        return m_major;
    }

    //! Number on the Camelot wheel, 1 to 12.
    [[nodiscard]] constexpr int camelotNumber() const
    {
        // A step round the wheel is a fifth. A minor key shares the number of
        // its relative major, and C major is 8.
        const int majorTonic = m_major ? m_tonic : m_tonic + 3;
        return (majorTonic * 7 + 7) % 12 + 1;
    }

    //! Position in the order 1A, 1B, 2A, … 12B, from 0 to 23.
    [[nodiscard]] constexpr int wheelOrder() const
    {
        return (camelotNumber() - 1) * 2 + (m_major ? 1 : 0);
    }

    //! The key with the same notes in the other mode (8A ↔ 8B).
    [[nodiscard]] constexpr MusicalKey relative() const
    {
        return {m_major ? m_tonic - 3 : m_tonic + 3, !m_major};
    }

    //! @p steps numbers further round the wheel in the same mode; 12A is followed by 1A.
    [[nodiscard]] constexpr MusicalKey movedOnWheel(int steps) const
    {
        return {m_tonic + (steps % 12) * 7, m_major};
    }

    friend constexpr bool operator==(const MusicalKey&, const MusicalKey&) = default;

private:
    int m_tonic;
    bool m_major;
};

[[nodiscard]] QString keyText(MusicalKey key, KeyNotation notation);

/*!
 * The key @p text names in any of the notations, or nullopt.
 *
 * Follows Mixxx's KeyUtils::guessKeyFromText(), including its case rules: "1d"
 * is Open Key, "a" is A minor and "A" is A major. The one difference is that
 * its extra Lancelot modes (I, L, M, D, P, C) are not accepted, so that "1M"
 * and "8D" cannot be mistaken for the Open Key names "1m" and "8d".
 */
[[nodiscard]] std::optional<MusicalKey> parseKey(const QString& text);

//! The first of @p values that names a key.
[[nodiscard]] std::optional<MusicalKey> parseFirstKey(const QStringList& values);

} // namespace Fooyin::KeyAnalyzer
