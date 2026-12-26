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

#include <gtest/gtest.h>

#include <array>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer {
namespace {

struct Names
{
    int tonic;
    bool major;
    const char* camelot;
    const char* openKey;
    const char* traditional;
};

// Mixxx's tables: s_IDv3KeyNames, s_openKeyToKeys and
// openKeyNumberToLancelotNumber() in src/track/keyutils.cpp.
constexpr std::array AllKeys{
    Names{0, true, "8B", "1d", "C"},      Names{1, true, "3B", "8d", "Db"},    Names{2, true, "10B", "3d", "D"},
    Names{3, true, "5B", "10d", "Eb"},    Names{4, true, "12B", "5d", "E"},    Names{5, true, "7B", "12d", "F"},
    Names{6, true, "2B", "7d", "F#"},     Names{7, true, "9B", "2d", "G"},     Names{8, true, "4B", "9d", "Ab"},
    Names{9, true, "11B", "4d", "A"},     Names{10, true, "6B", "11d", "Bb"},  Names{11, true, "1B", "6d", "B"},
    Names{0, false, "5A", "10m", "Cm"},   Names{1, false, "12A", "5m", "C#m"}, Names{2, false, "7A", "12m", "Dm"},
    Names{3, false, "2A", "7m", "Ebm"},   Names{4, false, "9A", "2m", "Em"},   Names{5, false, "4A", "9m", "Fm"},
    Names{6, false, "11A", "4m", "F#m"},  Names{7, false, "6A", "11m", "Gm"},  Names{8, false, "1A", "6m", "G#m"},
    Names{9, false, "8A", "1m", "Am"},    Names{10, false, "3A", "8m", "Bbm"}, Names{11, false, "10A", "3m", "Bm"},
};

std::string camelot(const QString& text)
{
    const auto key = parseKey(text);
    return key ? keyText(*key, KeyNotation::Camelot).toStdString() : "invalid";
}

TEST(MusicalKey, WritesAndReadsEveryKeyInEveryNotation)
{
    for(const Names& names : AllKeys) {
        const MusicalKey key{names.tonic, names.major};
        for(const auto& [notation, expected] :
            {std::pair{KeyNotation::Camelot, names.camelot}, std::pair{KeyNotation::OpenKey, names.openKey},
             std::pair{KeyNotation::Traditional, names.traditional}}) {
            const QString text = keyText(key, notation);
            EXPECT_EQ(text, QLatin1StringView{expected});
            EXPECT_LE(text.size(), 3) << "TKEY holds three characters";
            EXPECT_EQ(parseKey(text), key) << expected;
        }
    }
}

TEST(MusicalKey, TonicIsReducedToAnOctave)
{
    EXPECT_EQ((MusicalKey{-3, false}), (MusicalKey{9, false}));
    EXPECT_EQ((MusicalKey{25, true}), (MusicalKey{1, true}));
}

TEST(MusicalKey, RelativeKeyKeepsTheWheelNumber)
{
    for(const Names& names : AllKeys) {
        const MusicalKey key{names.tonic, names.major};
        EXPECT_EQ(key.relative().camelotNumber(), key.camelotNumber());
        EXPECT_NE(key.relative().isMajor(), key.isMajor());
        EXPECT_EQ(key.relative().relative(), key);
    }
    EXPECT_EQ((MusicalKey{9, false}.relative()), (MusicalKey{0, true})); // Am and C
}

TEST(MusicalKey, MovesRoundTheWheel)
{
    const auto moved = [](const QString& from, int steps) {
        return keyText(parseKey(from)->movedOnWheel(steps), KeyNotation::Camelot).toStdString();
    };
    EXPECT_EQ(moved(u"8A"_s, 1), "9A");
    EXPECT_EQ(moved(u"8B"_s, -1), "7B");
    EXPECT_EQ(moved(u"12A"_s, 1), "1A");
    EXPECT_EQ(moved(u"1B"_s, -1), "12B");
    EXPECT_EQ(moved(u"3A"_s, 12), "3A");
}

TEST(MusicalKey, WheelOrderRunsFrom1ATo12B)
{
    int order{0};
    for(int number{1}; number <= 12; ++number) {
        for(const QChar mode : {u'A', u'B'}) {
            EXPECT_EQ(parseKey(QString::number(number) + mode)->wheelOrder(), order++);
        }
    }
}

TEST(ParseKey, FollowsMixxx)
{
    EXPECT_EQ(camelot(u"8A"_s), "8A");
    EXPECT_EQ(camelot(u"08a"_s), "8A");
    EXPECT_EQ(camelot(u" 12b "_s), "12B");
    EXPECT_EQ(camelot(u"1m"_s), "8A");
    EXPECT_EQ(camelot(u"1d"_s), "8B");
    EXPECT_EQ(camelot(u"Am"_s), "8A");
    EXPECT_EQ(camelot(u"a"_s), "8A");
    EXPECT_EQ(camelot(u"A"_s), "11B");
    EXPECT_EQ(camelot(u"AM"_s), "8A");
    EXPECT_EQ(camelot(u"C#m"_s), "12A");
    EXPECT_EQ(camelot(u"Dbm"_s), "12A");
    EXPECT_EQ(camelot(u"D♭"_s), "3B");
    EXPECT_EQ(camelot(u"C♯m"_s), "12A");
    EXPECT_EQ(camelot(u"C##"_s), "10B");
    EXPECT_EQ(camelot(u"Cb"_s), "1B");
    EXPECT_EQ(camelot(u"bb"_s), "3A");
    EXPECT_EQ(camelot(u"A minor"_s), "8A");
    EXPECT_EQ(camelot(u"a Major"_s), "11B");
    EXPECT_EQ(camelot(u"A#m +50"_s), "3A");
    EXPECT_EQ(camelot(u"Am -12"_s), "8A");
    // All of these have the notes of C major.
    EXPECT_EQ(camelot(u"F lydian"_s), "8B");
    EXPECT_EQ(camelot(u"G mixolydian"_s), "8B");
    EXPECT_EQ(camelot(u"C ionian"_s), "8B");
    EXPECT_EQ(camelot(u"D dorian"_s), "8A");
    EXPECT_EQ(camelot(u"E phrygian"_s), "8A");
    EXPECT_EQ(camelot(u"B locrian"_s), "8A");
    EXPECT_EQ(camelot(u"A aeolian"_s), "8A");
}

TEST(ParseKey, RejectsOtherText)
{
    for(const QString& text : {u""_s, u" "_s, u"o"_s, u"H"_s, u"0A"_s, u"13A"_s, u"0m"_s, u"13d"_s, u"8"_s, u"8AB"_s,
                               u"A sus"_s, u"Am7"_s, u"8A/9A"_s, u"+50"_s, u"unknown"_s, u"8A\nB"_s}) {
        EXPECT_FALSE(parseKey(text)) << text.toStdString();
    }
}

TEST(ParseKey, RejectsMixxxsExtraLancelotModes)
{
    for(const QString& text : {u"1M"_s, u"8D"_s, u"8I"_s, u"8L"_s, u"8P"_s, u"8C"_s, u"08m"_s}) {
        EXPECT_FALSE(parseKey(text)) << text.toStdString();
    }
    EXPECT_EQ(camelot(u"8d"_s), "3B");
}

TEST(ParseKey, TakesTheFirstValueThatNamesAKey)
{
    EXPECT_EQ(parseFirstKey({u"unknown"_s, u"8A"_s, u"9A"_s}), parseKey(u"8A"_s));
    EXPECT_FALSE(parseFirstKey({u"unknown"_s, u"o"_s}));
    EXPECT_FALSE(parseFirstKey({}));
}

} // namespace
} // namespace Fooyin::KeyAnalyzer
