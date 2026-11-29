/*
 * Fooyin Audio Checksum Plugin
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

// readFlacStreamInfoMd5: the encoder-embedded MD5 a FLAC is verified against
// when it carries no checksum tag.

#include "flacstreaminfo.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace Qt::StringLiterals;

namespace Fooyin::AudioChecksum {
namespace {

const QByteArray Md5 = QByteArray::fromHex("00112233445566778899aabbccddeeff");

//! A metadata block header: last flag, 7-bit type, 24-bit body length.
QByteArray blockHeader(bool last, int type, quint32 length)
{
    QByteArray h(4, '\0');
    h[0] = static_cast<char>((last ? 0x80 : 0) | (type & 0x7F));
    h[1] = static_cast<char>((length >> 16) & 0xFF);
    h[2] = static_cast<char>((length >> 8) & 0xFF);
    h[3] = static_cast<char>(length & 0xFF);
    return h;
}

//! A 34-byte STREAMINFO body whose MD5 field is @p md5.
QByteArray streamInfoBody(const QByteArray& md5)
{
    QByteArray body(18, '\x01');
    body += md5;
    return body;
}

QByteArray streamInfoBlock(bool last, const QByteArray& md5 = Md5)
{
    return blockHeader(last, 0, 34) + streamInfoBody(md5);
}

//! An ID3v2.4 header for a tag of @p size bytes (syncsafe), optionally with a footer flag.
QByteArray id3Header(quint32 size, bool footer = false)
{
    QByteArray h{"ID3\x04\x00", 5};
    h += static_cast<char>(footer ? 0x10 : 0x00);
    h += static_cast<char>((size >> 21) & 0x7F);
    h += static_cast<char>((size >> 14) & 0x7F);
    h += static_cast<char>((size >> 7) & 0x7F);
    h += static_cast<char>(size & 0x7F);
    return h;
}

class FlacStreamInfoTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_dir.isValid());
    }

    QString write(const QByteArray& bytes)
    {
        const QString path = m_dir.filePath(u"f%1.flac"_s.arg(m_count++));
        QFile file{path};
        EXPECT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(bytes);
        return path;
    }

    QTemporaryDir m_dir{QDir{QString::fromLatin1(AUDIOCHECKSUM_TEST_BINARY_DIR)}.filePath(u"tmp-XXXXXX"_s)};
    int m_count{0};
};

TEST_F(FlacStreamInfoTest, ReadsTheMd5FromStreamInfo)
{
    EXPECT_EQ(readFlacStreamInfoMd5(write("fLaC" + streamInfoBlock(true))), u"00112233445566778899aabbccddeeff"_s);
}

TEST_F(FlacStreamInfoTest, FindsStreamInfoAfterOtherBlocks)
{
    // STREAMINFO must come first in a valid file, but a reader that skips
    // blocks by length still finds it after a PADDING block.
    const QByteArray padding = blockHeader(false, 1, 100) + QByteArray(100, '\0');
    EXPECT_EQ(readFlacStreamInfoMd5(write("fLaC" + padding + streamInfoBlock(true))),
              u"00112233445566778899aabbccddeeff"_s);
}

TEST_F(FlacStreamInfoTest, StopsAtTheLastMetadataBlock)
{
    // Audio frames follow the last block; they must not be parsed as blocks.
    const QByteArray padding = blockHeader(true, 1, 8) + QByteArray(8, '\0');
    EXPECT_TRUE(readFlacStreamInfoMd5(write("fLaC" + padding + streamInfoBlock(true))).isEmpty());
}

TEST_F(FlacStreamInfoTest, AllZeroMd5MeansNoneWasComputed)
{
    EXPECT_TRUE(readFlacStreamInfoMd5(write("fLaC" + streamInfoBlock(true, QByteArray(16, '\0')))).isEmpty());
}

TEST_F(FlacStreamInfoTest, SkipsALeadingId3v2Tag)
{
    const QByteArray tag = id3Header(20) + QByteArray(20, 'x');
    EXPECT_EQ(readFlacStreamInfoMd5(write(tag + "fLaC" + streamInfoBlock(true))),
              u"00112233445566778899aabbccddeeff"_s);
}

TEST_F(FlacStreamInfoTest, SkipsAnId3v2FooterToo)
{
    // The footer's 10 bytes are not counted in the tag size.
    const QByteArray tag = id3Header(20, true) + QByteArray(20, 'x') + QByteArray(10, 'f');
    EXPECT_EQ(readFlacStreamInfoMd5(write(tag + "fLaC" + streamInfoBlock(true))),
              u"00112233445566778899aabbccddeeff"_s);
}

TEST_F(FlacStreamInfoTest, Id3v2SizeIsSyncsafe)
{
    // 200 bytes is 0x01 0x48 syncsafe; read as plain bytes it would be 0x148 = 328.
    const QByteArray tag = id3Header(200) + QByteArray(200, 'x');
    EXPECT_EQ(readFlacStreamInfoMd5(write(tag + "fLaC" + streamInfoBlock(true))),
              u"00112233445566778899aabbccddeeff"_s);
}

TEST_F(FlacStreamInfoTest, RejectsFilesThatAreNotFlac)
{
    EXPECT_TRUE(readFlacStreamInfoMd5(m_dir.filePath(u"missing.flac"_s)).isEmpty());
    EXPECT_TRUE(readFlacStreamInfoMd5(write({})).isEmpty());
    EXPECT_TRUE(readFlacStreamInfoMd5(write("RIFF" + streamInfoBlock(true))).isEmpty());
    EXPECT_TRUE(readFlacStreamInfoMd5(write("OggS" + streamInfoBlock(true))).isEmpty());
    // ID3 tag in front of something that is not FLAC (an MP3).
    EXPECT_TRUE(readFlacStreamInfoMd5(write(id3Header(4) + "xxxx" + "\xFF\xFB\x90\x00")).isEmpty());
}

TEST_F(FlacStreamInfoTest, RejectsTruncatedFiles)
{
    const QByteArray full = "fLaC" + streamInfoBlock(true);
    // Every prefix shorter than the whole STREAMINFO block yields no MD5.
    for(qsizetype len = 0; len < full.size(); ++len) {
        EXPECT_TRUE(readFlacStreamInfoMd5(write(full.left(len))).isEmpty()) << "length " << len;
    }
    // Truncated ID3 header.
    EXPECT_TRUE(readFlacStreamInfoMd5(write(QByteArray{"ID3\x04\x00", 5})).isEmpty());
    // ID3 tag claiming more bytes than the file has.
    EXPECT_TRUE(readFlacStreamInfoMd5(write(id3Header(1000) + "fLaC" + streamInfoBlock(true))).isEmpty());
    // A block claiming more bytes than the file has.
    EXPECT_TRUE(readFlacStreamInfoMd5(write("fLaC" + blockHeader(false, 1, 5000) + QByteArray(10, '\0'))).isEmpty());
}

TEST_F(FlacStreamInfoTest, RejectsAShortStreamInfo)
{
    const QByteArray block = blockHeader(true, 0, 20) + QByteArray(20, '\x01');
    EXPECT_TRUE(readFlacStreamInfoMd5(write("fLaC" + block)).isEmpty());
}

// End to end against the reference encoder: the value matches metaflac's.
TEST_F(FlacStreamInfoTest, MatchesMetaflacOnARealFile)
{
    const QString flac     = QStandardPaths::findExecutable(u"flac"_s);
    const QString metaflac = QStandardPaths::findExecutable(u"metaflac"_s);
    if(flac.isEmpty() || metaflac.isEmpty()) {
        GTEST_SKIP() << "flac/metaflac not on PATH";
    }

    QByteArray pcm;
    for(int i{0}; i < 44100; ++i) {
        const auto s = static_cast<qint16>((i * 37) % 20000 - 10000);
        pcm.append(static_cast<char>(s & 0xFF));
        pcm.append(static_cast<char>((s >> 8) & 0xFF));
    }
    const QString raw  = m_dir.filePath(u"in.raw"_s);
    const QString path = m_dir.filePath(u"real.flac"_s);
    {
        QFile file{raw};
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(pcm);
    }

    QProcess encode;
    encode.start(flac, {u"--silent"_s, u"--force-raw-format"_s, u"--endian=little"_s, u"--sign=signed"_s,
                        u"--channels=1"_s, u"--bps=16"_s, u"--sample-rate=44100"_s, u"-o"_s, path, raw});
    ASSERT_TRUE(encode.waitForFinished(30000));
    ASSERT_EQ(encode.exitCode(), 0) << encode.readAllStandardError().toStdString();

    QProcess show;
    show.start(metaflac, {u"--show-md5sum"_s, path});
    ASSERT_TRUE(show.waitForFinished(30000));
    const QString expected = QString::fromLatin1(show.readAllStandardOutput()).trimmed();
    ASSERT_EQ(expected.size(), 32);

    EXPECT_EQ(readFlacStreamInfoMd5(path), expected);
}

} // namespace
} // namespace Fooyin::AudioChecksum
