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

#include "keytags.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>

#include <array>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer {

void PrintTo(KeyChange change, std::ostream* os)
{
    *os << std::array{"Add", "None", "Notation", "Replace"}.at(static_cast<size_t>(change));
}

namespace {

constexpr MusicalKey AMinor{9, false};

KeyChange change(const QStringList& initialKey, const QStringList& key, bool withKeyField)
{
    return keyChange({.initialKey = initialKey, .key = key}, withKeyField, AMinor, u"8A"_s);
}

Track trackWith(const QStringList& initialKey, const QStringList& key)
{
    Track track{u"/m/a.flac"_s};
    if(!initialKey.isEmpty()) {
        track.replaceExtraTag(QLatin1String{InitialKeyField}, initialKey);
    }
    if(!key.isEmpty()) {
        track.replaceExtraTag(QLatin1String{KeyField}, key);
    }
    return track;
}

TEST(KeyTags, WhatSavingWouldChange)
{
    constexpr bool Mp3{false};
    constexpr bool Flac{true};
    EXPECT_EQ(change({}, {}, Mp3), KeyChange::Add);
    EXPECT_EQ(change({}, {}, Flac), KeyChange::Add);
    EXPECT_EQ(change({u"8A"_s}, {u"9A"_s}, Mp3), KeyChange::None);
    EXPECT_EQ(change({u"8A"_s}, {u"9A"_s}, Flac), KeyChange::Replace);
    EXPECT_EQ(change({}, {u"8A"_s}, Flac), KeyChange::Replace);
    EXPECT_EQ(change({}, {u"8A"_s}, Mp3), KeyChange::Replace);
    EXPECT_EQ(change({u"8A"_s}, {u"8A"_s}, Flac), KeyChange::None);
    EXPECT_EQ(change({u"Am"_s}, {}, Mp3), KeyChange::Notation);

    EXPECT_EQ(change({u"8A"_s}, {}, Flac), KeyChange::None);
    EXPECT_EQ(change({u"8A"_s}, {u"Am"_s}, Flac), KeyChange::Notation);
    EXPECT_EQ(change({u"Am"_s}, {u"9A"_s}, Flac), KeyChange::Replace);
    EXPECT_EQ(change({u"unknown"_s}, {u"8A"_s}, Flac), KeyChange::Replace);
    // The same key, but not the requested text.
    EXPECT_EQ(change({u"8a"_s}, {}, Mp3), KeyChange::Notation);
    EXPECT_EQ(change({u"8A"_s, u"8A"_s}, {}, Mp3), KeyChange::Notation);
    // A second value that is no key or another key is not just notation.
    EXPECT_EQ(change({u"8A"_s, u"9A"_s}, {}, Mp3), KeyChange::Replace);
    EXPECT_EQ(change({u"8A"_s, u"?"_s}, {}, Mp3), KeyChange::Replace);
}

TEST(KeyTags, PrefersInitialKeyAndFallsBackToKey)
{
    EXPECT_EQ(storedKeyText({.initialKey = {u"8A"_s}, .key = {u"9A"_s}}), u"8A"_s);
    EXPECT_EQ(storedKeyText({.initialKey = {u"?"_s, u"Am"_s}, .key = {u"9A"_s}}), u"Am"_s);
    EXPECT_EQ(storedKeyText({.initialKey = {u"?"_s}, .key = {u"9A"_s}}), u"9A"_s);
    EXPECT_EQ(storedKey({.initialKey = {u"?"_s}, .key = {u"9A"_s}}), parseKey(u"9A"_s));
    EXPECT_EQ(storedKeyText({.initialKey = {}, .key = {u"9A"_s}}), u"9A"_s);
    // Invalid text stays visible.
    EXPECT_EQ(storedKeyText({.initialKey = {u"?"_s, u"!"_s}, .key = {u"x"_s}}), u"?; !"_s);
    EXPECT_EQ(storedKeyText({.initialKey = {}, .key = {u"x"_s}}), u"x"_s);
    EXPECT_FALSE(storedKey({.initialKey = {u"?"_s}, .key = {u"x"_s}}));
    EXPECT_TRUE(storedKeyText({}).isEmpty());
}

TEST(KeyTags, SegmentsDoNotInheritTheContainersKey)
{
    Track track = trackWith({u"8A"_s}, {u"8A"_s});
    EXPECT_EQ(keyTagsOf(track), (KeyTags{.initialKey = {u"8A"_s}, .key = {u"8A"_s}}));
    track.setIsChapter(true);
    EXPECT_TRUE(keyTagsOf(track).isEmpty());

    Track cue = trackWith({u"8A"_s}, {});
    cue.setCuePath(u"/m/a.cue"_s);
    EXPECT_TRUE(keyTagsOf(cue).isEmpty());
}

TEST(KeyTags, WritesInitialKeyAndUpdatesAnExistingKeyField)
{
    const auto written = [](const Track& track, bool withKeyField) {
        const auto tagged = withKeyTags(track, withKeyField, u"8A"_s);
        return tagged ? keyTagsOf(*tagged) : KeyTags{.initialKey = {u"refused"_s}, .key = {}};
    };
    const QStringList text{u"8A"_s};
    EXPECT_EQ(written(trackWith({}, {}), true), (KeyTags{.initialKey = text, .key = {}})) << "KEY is never added";
    EXPECT_EQ(written(trackWith({}, {u"9A"_s}), true), (KeyTags{.initialKey = text, .key = text}));
    EXPECT_EQ(written(trackWith({u"1A"_s, u"2A"_s}, {u"9A"_s}), false), (KeyTags{.initialKey = text, .key = {u"9A"_s}}));

    Track other = trackWith({}, {});
    other.replaceExtraTag(u"MOOD"_s, u"Calm"_s);
    EXPECT_EQ(withKeyTags(other, true, u"8A"_s)->extraTag(u"MOOD"_s), QStringList{u"Calm"_s});
}

TEST(KeyTags, RefusesFieldsRemovedEarlier)
{
    Track track = trackWith({u"9A"_s}, {u"9A"_s});
    track.removeExtraTag(QLatin1String{InitialKeyField});
    EXPECT_FALSE(withKeyTags(track, false, u"8A"_s));
    // Setting the tag again elsewhere in fooyin does not clear the marker.
    track.replaceExtraTag(QLatin1String{InitialKeyField}, u"9A"_s);
    EXPECT_FALSE(withKeyTags(track, false, u"8A"_s));

    // A removed KEY is not written, so it does not matter until it is back.
    Track keyRemoved = trackWith({u"9A"_s}, {u"9A"_s});
    keyRemoved.removeExtraTag(QLatin1String{KeyField});
    ASSERT_TRUE(withKeyTags(keyRemoved, true, u"8A"_s));
    EXPECT_FALSE(withKeyTags(keyRemoved, true, u"8A"_s)->hasExtraTag(QLatin1String{KeyField}));
    keyRemoved.replaceExtraTag(QLatin1String{KeyField}, u"9A"_s);
    EXPECT_FALSE(withKeyTags(keyRemoved, true, u"8A"_s));
    EXPECT_TRUE(withKeyTags(keyRemoved, false, u"8A"_s));
}

TEST(KeyTags, KnowsTheFormatsWhoseKeyFieldIsUpdated)
{
    const QTemporaryDir dir;
    const auto file = [&dir](const QString& name, const QByteArray& content) {
        QFile out{dir.filePath(name)};
        EXPECT_TRUE(out.open(QIODevice::WriteOnly));
        out.write(content);
        return out.fileName();
    };
    // The first page of an Ogg stream, up to the codec's identification.
    const auto oggPage = [](const QByteArray& codec) {
        return QByteArray{"OggS\0\x02", 6} + QByteArray(20, '\0') + QByteArray{"\x01\x13", 2} + codec + QByteArray(32, '\0');
    };
    EXPECT_TRUE(updatesKeyField(file(u"a.flac"_s, "fLaC")));
    EXPECT_TRUE(updatesKeyField(file(u"a.opus"_s, oggPage("OpusHead"))));
    EXPECT_TRUE(updatesKeyField(file(u"a.ogg"_s, oggPage(QByteArray{"\x01vorbis"}))));
    EXPECT_TRUE(updatesKeyField(file(u"b.ogg"_s, oggPage("OpusHead"))));
    // Named .ogg, but fooyin looks inside such files.
    EXPECT_FALSE(updatesKeyField(file(u"c.ogg"_s, QByteArray{"ID3\x04\0\0\0\0\0\0", 10} + QByteArray(64, '\0'))));
    EXPECT_FALSE(updatesKeyField(file(u"a.mp3"_s, "ID3")));
    EXPECT_FALSE(updatesKeyField(file(u"a.m4a"_s, "")));
    EXPECT_FALSE(updatesKeyField(file(u"a.wv"_s, "wvpk")));
    EXPECT_FALSE(updatesKeyField(dir.filePath(u"missing.mp3"_s)));
}

} // namespace
} // namespace Fooyin::KeyAnalyzer
