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

#include "musicalkey.h"

#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <utility>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer {

namespace {

constexpr std::array MajorNames{"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
constexpr std::array MinorNames{"Cm", "C#m", "Dm", "Ebm", "Em", "Fm", "F#m", "Gm", "G#m", "Am", "Bbm", "Bm"};

//! The key with @p number on the Camelot wheel.
MusicalKey fromCamelot(int number, bool major)
{
    return MusicalKey{major ? 0 : 9, major}.movedOnWheel(number - 8);
}

struct ScaleMode
{
    QLatin1StringView prefix;
    bool major;
    int transpose; ///< Semitones to the major or natural minor scale with the same notes
};

// "maj" and "min" and the modes that Rapid Evolution writes, as in Mixxx.
constexpr std::array ScaleModes{
    ScaleMode{"min"_L1, false, 0}, ScaleMode{"maj"_L1, true, 0},   ScaleMode{"ion"_L1, true, 0},
    ScaleMode{"aeo"_L1, false, 0}, ScaleMode{"lyd"_L1, true, -5},  ScaleMode{"mix"_L1, true, 5},
    ScaleMode{"dor"_L1, false, -5}, ScaleMode{"phr"_L1, false, 5}, ScaleMode{"loc"_L1, false, -2},
};

} // namespace

QString keyText(MusicalKey key, KeyNotation notation)
{
    const int camelot = key.camelotNumber();
    switch(notation) {
        case KeyNotation::Camelot:
            return QString::number(camelot) + (key.isMajor() ? u'B' : u'A');
        case KeyNotation::OpenKey:
            return QString::number((camelot + 4) % 12 + 1) + (key.isMajor() ? u'd' : u'm');
        case KeyNotation::Traditional:
            return QString::fromLatin1((key.isMajor() ? MajorNames : MinorNames).at(static_cast<size_t>(key.tonic())));
    }
    std::unreachable();
}

std::optional<MusicalKey> parseKey(const QString& text)
{
    // Rapid Evolution appends the tuning: "A#m +50".
    qsizetype end = text.indexOf(u'+');
    if(end < 0) {
        end = text.indexOf(u'-');
    }
    const QString key = (end < 0 ? text : text.left(end)).trimmed();

    static const QRegularExpression openKey{u"\\A(1[0-2]|[1-9])([dm])\\z"_s};
    if(const auto match = openKey.match(key); match.hasMatch()) {
        return fromCamelot((match.capturedView(1).toInt() + 6) % 12 + 1, match.capturedView(2) == u'd');
    }

    static const QRegularExpression camelot{u"\\A0*(1[0-2]|[1-9])([AB])\\z"_s,
                                            QRegularExpression::CaseInsensitiveOption};
    if(const auto match = camelot.match(key); match.hasMatch()) {
        return fromCamelot(match.capturedView(1).toInt(), match.capturedView(2).front().toUpper() == u'B');
    }

    static const QRegularExpression traditional{u"\\A([a-g])([#♯b♭]*) *([a-z]{3}.*|m)?\\z"_s,
                                                QRegularExpression::CaseInsensitiveOption};
    const auto match = traditional.match(key);
    if(!match.hasMatch()) {
        return {};
    }

    static constexpr std::array LetterTonics{9, 11, 0, 2, 4, 5, 7}; // A to G
    const QChar letter = match.capturedView(1).front();
    int tonic          = LetterTonics.at(static_cast<size_t>(letter.toLower().unicode() - u'a'));
    bool major         = letter.isUpper();
    for(const QChar accidental : match.capturedView(2)) {
        tonic += accidental == u'#' || accidental == u'♯' ? 1 : -1;
    }

    const auto scale = match.capturedView(3);
    if(scale.compare(u'm', Qt::CaseInsensitive) == 0) {
        major = false;
    }
    else if(!scale.isEmpty()) {
        const auto* mode = std::ranges::find_if(ScaleModes, [scale](const ScaleMode& candidate) {
            return scale.startsWith(candidate.prefix, Qt::CaseInsensitive);
        });
        if(mode == ScaleModes.end()) {
            return {};
        }
        major = mode->major;
        tonic += mode->transpose;
    }
    return MusicalKey{tonic, major};
}

std::optional<MusicalKey> parseFirstKey(const QStringList& values)
{
    for(const QString& value : values) {
        if(const auto key = parseKey(value)) {
            return key;
        }
    }
    return {};
}

} // namespace Fooyin::KeyAnalyzer
