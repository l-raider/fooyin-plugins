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

// Tags written through fooyin's own tag writer and read back with TagLib from
// the native fields. Needs TagLibReader, whose header fooyin does not install,
// so this is only built when the fooyin source tree is next to this repository.

#include "tags/genretags.h"
#include "tags/genretagwriter.h"

#include <core/coresettings.h>
#include <core/engine/audioloader.h>
#include <core/engine/input/taglibparser.h>

#include <gtest/gtest.h>

#include <fileref.h>
#include <flacfile.h>
#include <id3v1tag.h>
#include <id3v2tag.h>
#include <mp4file.h>
#include <mpegfile.h>
#include <textidentificationframe.h>
#include <tpropertymap.h>
#include <xiphcomment.h>

#include <QFile>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {
namespace {

QStringList toList(const TagLib::StringList& values)
{
    QStringList list;
    for(const auto& value : values) {
        list.append(QString::fromStdString(value.to8Bit(true)));
    }
    return list;
}

//! Changes the tags of the file the way another program would.
void edit(const QString& path, const std::map<const char*, QStringList>& tags)
{
    TagLib::FileRef file{QFile::encodeName(path).constData()};
    ASSERT_FALSE(file.isNull());
    auto properties = file.file()->properties();
    for(const auto& [name, values] : tags) {
        TagLib::StringList list;
        for(const QString& value : values) {
            list.append(TagLib::String{value.toStdString(), TagLib::String::UTF8});
        }
        properties.replace(name, list);
    }
    file.file()->setProperties(properties);
    ASSERT_TRUE(file.save());
}

class TagRoundTripTest : public ::testing::TestWithParam<const char*>
{
protected:
    void SetUp() override
    {
        copy(QString::fromLatin1(GetParam()));
    }

    void copy(const QString& format)
    {
        m_loader.addReader(u"TagLib"_s, [] { return std::make_unique<TagLibReader>(); });
        m_path = m_dir.filePath(u"track."_s + format);
        ASSERT_TRUE(QFile::copy(QStringLiteral(GENRETAGGER_TEST_SOURCE_DIR "/data/silence.") + format, m_path));
        QFile::setPermissions(m_path, QFile::ReadOwner | QFile::WriteOwner);
        edit(m_path, {{"ARTIST", {u"One"_s, u"Two"_s}}, {"DATE", {u"2020-05-01"_s}}});
    }

    //! The track as fooyin reads it from the file.
    [[nodiscard]] Track read() const
    {
        Track track{m_path};
        EXPECT_TRUE(m_loader.readTrackMetadata(track));
        return track;
    }

    //! Saves to the file as the results window does, with @p record as the library's record, which it updates.
    [[nodiscard]] PreparedWrite save(Track& record, const PerField<QStringList>& values,
                                     ExistingTags existing = ExistingTags::Replace) const
    {
        GenreResult result;
        result.track        = record;
        result.existingTags = {existing, existing, existing};
        result.limits       = {5, 5, 5};
        result.usable       = {true, true, true};
        for(const Field field : AllFields) {
            result.edits[field] = values[field];
        }
        auto prepared = prepareWrite(result, {.write         = {},
                                              .currentRecord = [](const Track&) { return Track{}; },
                                              .readFile      = [this](const Track&) { return read(); }});
        if(prepared.track) {
            EXPECT_TRUE(m_loader.writeTrackMetadata(*prepared.track, AudioReader::Metadata));
            record = *prepared.track;
        }
        return prepared;
    }

    QTemporaryDir m_dir;
    AudioLoader m_loader;
    QString m_path;
};

const PerField<QStringList> Values{{u"Deep House"_s, u"Drum and Bass"_s},
                                   {u"Deep House"_s, u"Drum n Bass"_s},
                                   {u"Happy"_s, u"Party"_s}};

TEST_P(TagRoundTripTest, WritesAllValues)
{
    Track record        = read();
    const auto prepared = save(record, Values);
    ASSERT_TRUE(prepared.track) << prepared.error.toStdString();
    EXPECT_EQ(storedTags(read()), Values);
    EXPECT_EQ(read().artists(), (QStringList{u"One"_s, u"Two"_s})) << "other tags are kept";

    // Right after saving, the file is not mistaken for one that was changed elsewhere.
    const auto again = save(record, {{u"Techno"_s}, {}, {}});
    ASSERT_TRUE(again.track) << again.error.toStdString();
    EXPECT_EQ(read().genres(), QStringList{u"Techno"_s});
    EXPECT_EQ(storedTags(read())[Field::Mood], Values[Field::Mood]);
}

TEST_P(TagRoundTripTest, UsesTheStandardFields)
{
    Track record = read();
    ASSERT_TRUE(save(record, Values).track);
    const QByteArray name = QFile::encodeName(m_path);
    const QString format  = QString::fromLatin1(GetParam());
    if(format == "mp3"_L1) {
        TagLib::MPEG::File file{name.constData()};
        const auto text = [&file](const char* id) {
            const auto frames = file.ID3v2Tag()->frameList(id);
            const auto* frame = frames.isEmpty()
                                  ? nullptr
                                  : dynamic_cast<TagLib::ID3v2::TextIdentificationFrame*>(frames.front());
            return frame ? toList(frame->fieldList()) : QStringList{};
        };
        EXPECT_EQ(text("TCON"), Values[Field::Genre]);
        EXPECT_EQ(text("TMOO"), Values[Field::Mood]);
        const auto* style = TagLib::ID3v2::UserTextIdentificationFrame::find(file.ID3v2Tag(), "STYLE");
        ASSERT_TRUE(style);
        EXPECT_EQ(toList(style->fieldList()).mid(1), Values[Field::Style]);
    }
    else if(format == "m4a"_L1) {
        const TagLib::MP4::File file{name.constData()};
        const auto item = [&file](const char* id) { return toList(file.tag()->item(id).toStringList()); };
        EXPECT_EQ(item("\251gen"), Values[Field::Genre]);
        EXPECT_EQ(item("----:com.apple.iTunes:STYLE"), Values[Field::Style]);
        EXPECT_EQ(item("----:com.apple.iTunes:MOOD"), Values[Field::Mood]);
    }
    else if(format == "flac"_L1) {
        TagLib::FLAC::File file{name.constData()};
        const auto& fields = file.xiphComment()->fieldListMap();
        EXPECT_EQ(toList(fields["GENRE"]), Values[Field::Genre]);
        EXPECT_EQ(toList(fields["STYLE"]), Values[Field::Style]);
        EXPECT_EQ(toList(fields["MOOD"]), Values[Field::Mood]);
    }
}

TEST_P(TagRoundTripTest, ChangesByOtherProgramsSurvive)
{
    Track record = read();
    edit(m_path, {{"GENRE", {u"Techno"_s}}, {"TITLE", {u"Set elsewhere"_s}}});
    const auto refused = save(record, Values);
    EXPECT_FALSE(refused.track);
    EXPECT_FALSE(refused.error.isEmpty());
    EXPECT_EQ(read().genres(), QStringList{u"Techno"_s});

    record = read(); // Reload tags from files
    ASSERT_TRUE(save(record, Values, ExistingTags::Add).track);
    EXPECT_EQ(read().genres(), (QStringList{u"Techno"_s, u"Deep House"_s, u"Drum and Bass"_s}));
    EXPECT_EQ(read().title(), u"Set elsewhere"_s);
}

TEST_P(TagRoundTripTest, RatingsAndPlayCountsAreNoChangeByAnotherProgram)
{
    Track record = read();
    for(const int count : {1, 2, 3}) {
        record.setRating(0.2F * static_cast<float>(count));
        record.setPlayCount(count);
        ASSERT_TRUE(m_loader.writeTrackMetadata(record, AudioReader::Rating | AudioReader::Playcount));
    }
    const auto prepared = save(record, Values);
    EXPECT_TRUE(prepared.track) << prepared.error.toStdString();
}

// Fooyin stores these in M4A files in a way that reads back differently.
TEST_P(TagRoundTripTest, CanBeSavedAgainAndAgain)
{
    edit(m_path, {{"TRACKNUMBER", {u"3"_s}}, {"DISCNUMBER", {u"1"_s}}, {"PERFORMER", {u"One"_s, u"Two"_s}}});
    Track record = read();
    for(const QString& genre : {u"Techno"_s, u"House"_s, u"Trance"_s, u"Disco"_s}) {
        const auto prepared = save(record, {{genre}, {}, {}});
        ASSERT_TRUE(prepared.track) << genre.toStdString() << ": " << prepared.error.toStdString();
    }
}

INSTANTIATE_TEST_SUITE_P(Formats, TagRoundTripTest, ::testing::Values("mp3", "flac", "opus", "ogg", "m4a"),
                         [](const ::testing::TestParamInfo<const char*>& info) { return std::string{info.param}; });

class Mp3RoundTripTest : public TagRoundTripTest
{ };

TEST_P(Mp3RoundTripTest, Id3v23)
{
    FySettings{}.setValue(u"Tagging/Id3v2WriteVersion"_s, 3);
    Track record        = read();
    const auto prepared = save(record, Values);
    ASSERT_TRUE(prepared.track) << prepared.error.toStdString();
    EXPECT_FALSE(prepared.note.isEmpty());
    EXPECT_EQ(storedTags(read()), (PerField<QStringList>{{u"Deep House"_s}, Values[Field::Style], {}}));
    EXPECT_TRUE(read().tagTypes().contains(u"ID3v2.3"_s));

    const auto again = save(record, {{u"Techno"_s}, {}, {}});
    EXPECT_TRUE(again.track) << again.error.toStdString();
}

TEST_P(Mp3RoundTripTest, FilesWithOnlyId3v1AreLeftAlone)
{
    {
        TagLib::MPEG::File file{QFile::encodeName(m_path).constData()};
        ASSERT_TRUE(file.strip(TagLib::MPEG::File::AllTags));
        file.ID3v1Tag(true)->setGenre("Trance");
        ASSERT_TRUE(file.save(TagLib::MPEG::File::ID3v1));
    }
    Track record = read();
    ASSERT_EQ(record.genres(), QStringList{u"Trance"_s});
    EXPECT_TRUE(save(record, Values).error.contains(u"ID3v1"_s));
    EXPECT_EQ(read().genres(), QStringList{u"Trance"_s});
}

INSTANTIATE_TEST_SUITE_P(Formats, Mp3RoundTripTest, ::testing::Values("mp3"),
                         [](const ::testing::TestParamInfo<const char*>& info) { return std::string{info.param}; });

} // namespace
} // namespace Fooyin::GenreTagger
