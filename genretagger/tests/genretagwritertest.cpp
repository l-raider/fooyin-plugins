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

// What is written, given the library record and the file at the time of saving.

#include "tags/genretags.h"
#include "tags/genretagwriter.h"

#include <core/coresettings.h>

#include <gtest/gtest.h>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {
namespace {

class PrepareWriteTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_track.setId(7);
        m_track.setLibraryId(1);
        m_track.setTitle(u"Title"_s);
        m_track.setArtists({u"One"_s, u"Two"_s});
        m_result.track                     = m_track;
        m_result.usable                    = {true, true, true};
        m_result.limits                    = {2, 4, 2};
        m_result.suggestions[Field::Genre] = clear({u"Deep House"_s, u"House"_s});
        m_result.suggestions[Field::Style] = clear({u"Deep House"_s});
        m_result.suggestions[Field::Mood]  = clear({u"Happy"_s, u"Party"_s});
        m_record                           = m_track;
        m_file                             = m_track;
    }

    static ScoredNames clear(const QStringList& names)
    {
        ScoredNames result;
        for(const QString& name : names) {
            result.append({.name = name, .score = 0.9F, .clear = true});
        }
        return result;
    }

    [[nodiscard]] PreparedWrite prepare() const
    {
        return prepareWrite(m_result, {.write         = {},
                                       .currentRecord = [this](const Track&) { return m_record; },
                                       .readFile      = [this](const Track&) { return m_file; }});
    }

    //! Sets @p change on the record and the file.
    void both(const std::function<void(Track&)>& change)
    {
        change(m_record);
        change(m_file);
    }

    Track m_track{u"/music/track.mp3"_s};
    GenreResult m_result;
    Track m_record;
    Track m_file;
};

TEST_F(PrepareWriteTest, WritesAllFieldsAtOnce)
{
    const auto prepared = prepare();
    ASSERT_TRUE(prepared.track) << prepared.error.toStdString();
    EXPECT_EQ(storedTags(*prepared.track),
              (PerField<QStringList>{{u"Deep House"_s, u"House"_s}, {u"Deep House"_s}, {u"Happy"_s, u"Party"_s}}));
    EXPECT_EQ(prepared.track->title(), u"Title"_s);
    EXPECT_TRUE(prepared.note.isEmpty());
}

TEST_F(PrepareWriteTest, AGenreTypedAfterTheScanIsKept)
{
    both([](Track& track) {
        track.setGenres({u"Rock"_s});
        track.setTitle(u"New title"_s);
    });
    const auto prepared = prepare();
    ASSERT_TRUE(prepared.track);
    EXPECT_EQ(prepared.track->genres(), QStringList{u"Rock"_s});
    EXPECT_EQ(prepared.track->title(), u"New title"_s);
    EXPECT_FALSE(prepared.values[Field::Genre]);
    EXPECT_EQ(prepared.track->extraTag(u"STYLE"_s), QStringList{u"Deep House"_s});
}

TEST_F(PrepareWriteTest, AddUsesTheTagsAtSavingTime)
{
    m_result.existingTags = {ExistingTags::Add, ExistingTags::Add, ExistingTags::Add};
    both([](Track& track) {
        track.setGenres({u"My Favourites"_s});
        track.replaceExtraTag(u"MOOD"_s, u"Sad"_s);
    });
    const auto prepared = prepare();
    ASSERT_TRUE(prepared.track);
    EXPECT_EQ(prepared.track->genres(), (QStringList{u"My Favourites"_s, u"Deep House"_s}));
    EXPECT_EQ(prepared.track->extraTag(u"MOOD"_s), QStringList{u"Sad"_s}) << "neither Happy nor Party go with it";
}

TEST_F(PrepareWriteTest, UnusedAndEmptyFieldsAreNotTouched)
{
    m_result.usable[Field::Style] = false;
    m_result.edits[Field::Mood]   = QStringList{};
    both([](Track& track) { track.replaceExtraTag(u"MOOD"_s, u"Dark"_s); });
    m_result.existingTags = {ExistingTags::Replace, ExistingTags::Replace, ExistingTags::Replace};
    const auto prepared   = prepare();
    ASSERT_TRUE(prepared.track);
    EXPECT_FALSE(prepared.track->hasExtraTag(u"STYLE"_s));
    EXPECT_EQ(prepared.track->extraTag(u"MOOD"_s), QStringList{u"Dark"_s});
}

TEST_F(PrepareWriteTest, NothingToWriteIsNoError)
{
    both([](Track& track) {
        track.setGenres({u"Rock"_s});
        track.replaceExtraTag(u"STYLE"_s, u"Rock"_s);
        track.replaceExtraTag(u"MOOD"_s, u"Dark"_s);
    });
    const auto prepared = prepare();
    EXPECT_FALSE(prepared.track);
    EXPECT_TRUE(prepared.error.isEmpty());
}

TEST_F(PrepareWriteTest, RefusesFilesThatWereChangedElsewhere)
{
    const auto refused = [this](const std::function<void(Track&)>& change) {
        m_file = m_record;
        change(m_file);
        const auto prepared = prepare();
        return !prepared.track && !prepared.error.isEmpty();
    };
    EXPECT_TRUE(refused([](Track& track) { track.setGenres({u"Techno"_s}); }));
    EXPECT_TRUE(refused([](Track& track) { track.setTitle(u"Other"_s); }));
    EXPECT_TRUE(refused([](Track& track) { track.addExtraTag(u"KEY"_s, u"8A"_s); }));
    EXPECT_TRUE(refused([](Track& track) { track.setRGTrackGain(-3.0F); }));
    EXPECT_FALSE(refused([](Track& track) { track.setArtists({u"Two"_s, u"One"_s}); })) << "only the order";
    EXPECT_FALSE(refused([](Track& track) {
        track.setRating(0.8F);
        track.setPlayCount(9);
    }));

    m_record.addExtraTag(u"BPM"_s, u"128"_s);
    EXPECT_TRUE(refused([](Track& track) { track.clearExtraTags(); })) << "a tag that was deleted elsewhere";
    EXPECT_TRUE(refused([](Track& track) { track = {}; })) << "unreadable";
}

TEST_F(PrepareWriteTest, RefusesFilesWithOnlyAnId3v1Tag)
{
    m_file.setTagTypes({u"ID3v1"_s});
    EXPECT_TRUE(prepare().error.contains(u"ID3v1"_s));
    m_file.setTagTypes({u"ID3v1"_s, u"ID3v2.4"_s});
    EXPECT_TRUE(prepare().track);
}

TEST_F(PrepareWriteTest, Id3v23KeepsOneGenreAndTheStyle)
{
    FySettings{}.setValue(u"Tagging/Id3v2WriteVersion"_s, 3);
    m_file.setTagTypes({u"ID3v2.4"_s});
    auto prepared = prepare();
    ASSERT_TRUE(prepared.track);
    EXPECT_EQ(prepared.track->genres(), QStringList{u"Deep House"_s});
    EXPECT_EQ(prepared.track->extraTag(u"STYLE"_s), QStringList{u"Deep House"_s});
    EXPECT_FALSE(prepared.track->hasExtraTag(u"MOOD"_s));
    EXPECT_FALSE(prepared.note.isEmpty());

    m_result.usable = {false, false, true};
    prepared        = prepare();
    EXPECT_FALSE(prepared.track);
    EXPECT_TRUE(prepared.error.contains(u"ID3v2.3"_s));

    // Other formats are not affected.
    for(Track* track : {&m_result.track, &m_record, &m_file}) {
        track->setFilePath(u"/music/track.flac"_s);
    }
    EXPECT_TRUE(prepare().track);
}

TEST_F(PrepareWriteTest, RefusesTagsThatWereRemovedInThisSession)
{
    both([](Track& track) {
        track.addExtraTag(u"MOOD"_s, u"Dark"_s);
        track.removeExtraTag(u"MOOD"_s);
    });
    EXPECT_FALSE(prepare().error.isEmpty());
    m_result.usable[Field::Mood] = false;
    EXPECT_TRUE(prepare().track) << "the other fields can be saved";
}

TEST_F(PrepareWriteTest, RefusesTracksItCannotIdentify)
{
    m_record.setFilePath(u"/music/other.mp3"_s);
    EXPECT_FALSE(prepare().error.isEmpty());
    m_record = {};
    EXPECT_FALSE(prepare().error.isEmpty()) << "no longer in the library";
    m_record          = m_track;
    m_result.writable = false;
    EXPECT_FALSE(prepare().error.isEmpty());

    Track loose{u"/music/track.mp3"_s};
    m_result.track    = loose;
    m_result.writable = true;
    m_file            = loose;
    m_record          = {};
    EXPECT_TRUE(prepare().track) << "in a playlist only";
}

} // namespace
} // namespace Fooyin::GenreTagger
