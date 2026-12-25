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

// Keys written through fooyin's own tag writer and read back with TagLib from
// the native fields. Needs TagLibReader, whose header fooyin does not install,
// so this is only built when the fooyin source tree is next to this repository.

#include "keyanalyzerresult.h"
#include "keytagwriter.h"

#include <core/engine/audioloader.h>
#include <core/engine/input/taglibparser.h>

#include <gtest/gtest.h>

#include <fileref.h>
#include <flacfile.h>
#include <id3v2tag.h>
#include <mpegfile.h>
#include <opusfile.h>
#include <textidentificationframe.h>
#include <tpropertymap.h>
#include <vorbisfile.h>
#include <xiphcomment.h>

#include <QFile>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer {
namespace {

QStringList toList(const TagLib::StringList& values)
{
    QStringList list;
    for(const auto& value : values) {
        list.append(QString::fromStdString(value.to8Bit(true)));
    }
    return list;
}

//! The native fields of a Vorbis comment, by their exact names.
KeyTags xiphFields(const TagLib::Ogg::XiphComment* comment)
{
    const auto field = [comment](const char* name) {
        const auto& map = comment->fieldListMap();
        return map.contains(name) ? toList(map[name]) : QStringList{};
    };
    return {.initialKey = field("INITIALKEY"), .key = field("KEY")};
}

KeyTags nativeFields(const QString& path)
{
    const QByteArray name = QFile::encodeName(path);
    if(path.endsWith(u".flac"_s)) {
        TagLib::FLAC::File file{name.constData()};
        return xiphFields(file.xiphComment(true));
    }
    if(path.endsWith(u".opus"_s)) {
        const TagLib::Ogg::Opus::File file{name.constData()};
        return xiphFields(file.tag());
    }
    if(path.endsWith(u".ogg"_s)) {
        const TagLib::Vorbis::File file{name.constData()};
        return xiphFields(file.tag());
    }
    TagLib::MPEG::File file{name.constData()};
    auto* tag = file.ID3v2Tag(true);
    KeyTags tags;
    if(const auto frames = tag->frameList("TKEY"); !frames.isEmpty()) {
        tags.initialKey = toList(dynamic_cast<TagLib::ID3v2::TextIdentificationFrame*>(frames.front())->fieldList());
    }
    if(const auto* frame = TagLib::ID3v2::UserTextIdentificationFrame::find(tag, "KEY")) {
        tags.key = toList(frame->fieldList()).mid(1); // the first is the description
    }
    return tags;
}

//! Stores @p tags the way another program would.
void seed(const QString& path, const KeyTags& tags)
{
    TagLib::FileRef file{QFile::encodeName(path).constData()};
    ASSERT_FALSE(file.isNull());
    auto properties = file.file()->properties();
    for(const auto& [name, values] : {std::pair{"INITIALKEY", tags.initialKey}, std::pair{"KEY", tags.key}}) {
        for(const QString& value : values) {
            properties[name].append(TagLib::String{value.toStdString(), TagLib::String::UTF8});
        }
    }
    properties["ARTIST"] = TagLib::String{"Somebody"};
    file.file()->setProperties(properties);
    ASSERT_TRUE(file.save());
}

class TagRoundTripTest : public ::testing::TestWithParam<const char*>
{
protected:
    void SetUp() override
    {
        m_loader.addReader(u"TagLib"_s, [] { return std::make_unique<TagLibReader>(); });
        m_path = m_dir.filePath(u"track."_s + QLatin1StringView{GetParam()});
        ASSERT_TRUE(QFile::copy(QStringLiteral(KEYANALYZER_TEST_SOURCE_DIR "/data/silence.")
                                    + QLatin1StringView{GetParam()},
                                m_path));
        QFile::setPermissions(m_path, QFile::ReadOwner | QFile::WriteOwner);
    }

    //! The track as fooyin reads it from the file.
    [[nodiscard]] Track read() const
    {
        Track track{m_path};
        EXPECT_TRUE(m_loader.readTrackMetadata(track));
        return track;
    }

    //! Saves the key 8A as the results window does. False when that needs no write.
    [[nodiscard]] bool saveKey() const
    {
        KeyResult result;
        result.track        = read();
        result.key          = MusicalKey{9, false};
        result.notation     = KeyNotation::Camelot;
        result.withKeyField = updatesKeyField(m_path);
        const auto prepared = prepareWrite(result, {}, true);
        EXPECT_TRUE(prepared.error.isEmpty()) << prepared.error.toStdString();
        if(!prepared.track) {
            return false;
        }
        EXPECT_TRUE(m_loader.writeTrackMetadata(*prepared.track, AudioReader::Metadata));
        return true;
    }

    [[nodiscard]] static bool isMp3()
    {
        return QLatin1StringView{GetParam()} == "mp3"_L1;
    }

    QTemporaryDir m_dir;
    AudioLoader m_loader;
    QString m_path;
};

TEST_P(TagRoundTripTest, WritesTheStandardFieldOnly)
{
    seed(m_path, {});
    ASSERT_TRUE(saveKey());
    const KeyTags expected{.initialKey = {u"8A"_s}, .key = {}};
    EXPECT_EQ(nativeFields(m_path), expected);
    EXPECT_EQ(keyTagsOf(read()), expected);
    EXPECT_EQ(read().artist(), u"Somebody"_s) << "other tags are kept";
    EXPECT_FALSE(saveKey()) << "nothing is left to save";
}

TEST_P(TagRoundTripTest, UpdatesAnExistingKeyFieldWhereMixxxDoes)
{
    seed(m_path, {.initialKey = {u"1A"_s, u"2A"_s}, .key = {u"9A"_s}});
    EXPECT_EQ(keyTagsOf(read()), (KeyTags{.initialKey = {u"1A"_s, u"2A"_s}, .key = {u"9A"_s}}));
    ASSERT_TRUE(saveKey());
    const KeyTags expected{.initialKey = {u"8A"_s}, .key = {isMp3() ? u"9A"_s : u"8A"_s}};
    EXPECT_EQ(nativeFields(m_path), expected);
    EXPECT_EQ(keyTagsOf(read()), expected);
    EXPECT_FALSE(saveKey());
}

TEST_P(TagRoundTripTest, AddsInitialKeyBesideKey)
{
    seed(m_path, {.initialKey = {}, .key = {u"8A"_s}});
    ASSERT_TRUE(saveKey());
    EXPECT_EQ(nativeFields(m_path), (KeyTags{.initialKey = {u"8A"_s}, .key = {u"8A"_s}}));
}

// Why withKeyTags() refuses such tracks: fooyin reports success and erases the key.
TEST_P(TagRoundTripTest, FooyinErasesAKeyRemovedEarlier)
{
    seed(m_path, {.initialKey = {u"9A"_s}, .key = {}});
    Track track = read();
    track.removeExtraTag(QLatin1String{InitialKeyField});
    ASSERT_FALSE(withKeyTags(track, false, u"8A"_s));

    track.replaceExtraTag(QLatin1String{InitialKeyField}, u"8A"_s);
    EXPECT_TRUE(m_loader.writeTrackMetadata(track, AudioReader::Metadata));
    EXPECT_TRUE(nativeFields(m_path).initialKey.isEmpty());

    // After reading the file again the key can be saved.
    ASSERT_TRUE(saveKey());
    EXPECT_EQ(nativeFields(m_path).initialKey, QStringList{u"8A"_s});
}

INSTANTIATE_TEST_SUITE_P(Formats, TagRoundTripTest, ::testing::Values("mp3", "flac", "opus", "ogg"),
                         [](const ::testing::TestParamInfo<const char*>& info) { return std::string{info.param}; });

} // namespace
} // namespace Fooyin::KeyAnalyzer
