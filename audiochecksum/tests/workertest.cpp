#include "audiochecksumcancellation.h"
#include "audiochecksumdefs.h"
#include "audiochecksumresultsmodel.h"
#include "audiochecksumworker.h"
#include "testsupport.h"

#include <core/constants.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

using namespace Qt::StringLiterals;

namespace Fooyin::AudioChecksum {
namespace {

using Status = ChecksumResult::Status;

//! Interleaved stereo S16 where every frame is distinct.
std::vector<int16_t> makeStereoS16(int frames)
{
    std::vector<int16_t> pcm(static_cast<size_t>(frames) * 2);
    for(int i{0}; i < frames; ++i) {
        pcm[static_cast<size_t>(i) * 2]     = static_cast<int16_t>((i * 7) % 30011);
        pcm[static_cast<size_t>(i) * 2 + 1] = static_cast<int16_t>(-((i * 13) % 29989));
    }
    return pcm;
}

QString md5OfFrames(const std::vector<int16_t>& pcm, int firstFrame, int frameCount)
{
    const auto* bytes = reinterpret_cast<const char*>(pcm.data() + static_cast<size_t>(firstFrame) * 2);
    return QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayView{bytes, static_cast<qsizetype>(frameCount) * 4},
                                 QCryptographicHash::Md5)
            .toHex());
}

class WorkerTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_dir.isValid());
        m_loader = TestSupport::makeTestLoader();
    }

    QString writeFile(const QString& name, int sampleRate, const std::vector<int16_t>& pcm)
    {
        const QString path = m_dir.filePath(name);
        EXPECT_TRUE(TestSupport::writeRawFile(
            path, sampleRate, 2, SampleFormat::S16,
            std::as_bytes(std::span{pcm.data(), pcm.size()})));
        return path;
    }

    static Track makeTrack(const QString& path, int sampleRate, uint64_t durationMs)
    {
        Track track{path};
        track.setCodec(u"PCM"_s);
        track.setBitDepth(16);
        track.setSampleRate(sampleRate);
        track.setDuration(durationMs);
        return track;
    }

    static void makeCueTrack(Track& track, uint64_t startSector, uint64_t endSector)
    {
        track.setCuePath(u"album.cue"_s);
        track.setOffset(startSector * 1000 / 75);
        track.setDuration((endSector - startSector) * 1000 / 75);
        track.setExtraProperty(QString::fromLatin1(Constants::CueIndex01Sector), QString::number(startSector));
        track.setExtraProperty(QString::fromLatin1(Constants::CueEndSector), QString::number(endSector));
    }

    ChecksumResult compute(const Track& track)
    {
        CancellationToken token;
        const AudioChecksumWorker worker{m_loader};
        return worker.computeChecksum(track, token);
    }

    QTemporaryDir m_dir{QDir{QString::fromLatin1(AUDIOCHECKSUM_TEST_BINARY_DIR)}.filePath(u"tmp-XXXXXX"_s)};
    std::shared_ptr<AudioLoader> m_loader;
};

// Harness sanity: a whole-file S16 hash is the MD5 of the raw PCM.
TEST_F(WorkerTest, WholeFileS16HashIsMd5OfPcm)
{
    const auto pcm         = makeStereoS16(44100);
    const QString path     = writeFile(u"whole.acraw"_s, 44100, pcm);
    const ChecksumResult r = compute(makeTrack(path, 44100, 1000));
    EXPECT_EQ(r.status, Status::New) << r.errorString.toStdString();
    EXPECT_EQ(r.computedHash, md5OfFrames(pcm, 0, 44100));
}

// A CUE sector is 1/75 s at any sample rate. At 48 kHz that is 640 frames, but
// the worker skips and counts 588 frames per sector (the 44.1 kHz value), so
// INDEX 01 00:01:00 .. 00:02:00 hashes frames 44100..88200 instead of
// 48000..96000.
TEST_F(WorkerTest, CueBoundsUseSampleRateNot44100)
{
    constexpr int Rate = 48000;
    const auto pcm     = makeStereoS16(Rate * 3);
    const QString path = writeFile(u"cue48k.acraw"_s, Rate, pcm);

    Track track = makeTrack(path, Rate, 1000);
    makeCueTrack(track, 75, 150);

    const ChecksumResult r = compute(track);
    ASSERT_NE(r.status, Status::Error) << r.errorString.toStdString();
    EXPECT_EQ(r.computedHash, md5OfFrames(pcm, Rate, Rate));
}

// CUE sub-tracks inherit every extra tag of the container file (fooyin's CUE
// parser copies currentFile). If the container carries a whole-file checksum
// (e.g. this plugin saved it when the image was verified on its own), each
// intact CUE track compares its segment hash against the whole-file value and
// is reported as Mismatch.
TEST_F(WorkerTest, CueTrackIgnoresContainerChecksumTag)
{
    const auto pcm     = makeStereoS16(44100 * 2);
    const QString path = writeFile(u"image.acraw"_s, 44100, pcm);

    const ChecksumResult whole = compute(makeTrack(path, 44100, 2000));
    ASSERT_EQ(whole.status, Status::New);
    ASSERT_TRUE(whole.writable);

    Track cueTrack = makeTrack(path, 44100, 1000);
    cueTrack.replaceExtraTag(QString::fromLatin1(DefaultTagFieldName), whole.computedHash); // inherited
    makeCueTrack(cueTrack, 0, 75);

    const ChecksumResult r = compute(cueTrack);
    ASSERT_NE(r.status, Status::Error) << r.errorString.toStdString();
    EXPECT_EQ(r.computedHash, md5OfFrames(pcm, 0, 44100));
    EXPECT_NE(r.status, Status::Mismatch) << "segment hash compared against the container's whole-file tag";
}

// Chapter segments are not CUE tracks, so Track::isMetadataEditable() accepts
// them when the container is writable. Every chapter then offers its own
// segment hash for saving, but all of them write the same container tag:
// only the last write survives and every other chapter verifies as Mismatch.
TEST_F(WorkerTest, ChapterSegmentsAreNotWritable)
{
    const auto pcm     = makeStereoS16(44100 * 2);
    const QString path = writeFile(u"book.acraw"_s, 44100, pcm);

    QList<ChecksumResult> results;
    for(int chapter{0}; chapter < 2; ++chapter) {
        Track track = makeTrack(path, 44100, 1000);
        track.setIsChapter(true);
        track.setSubsong(chapter);
        track.setOffset(static_cast<uint64_t>(chapter) * 1000);
        results.append(compute(track));
        ASSERT_EQ(results.back().status, Status::New) << results.back().errorString.toStdString();
    }
    ASSERT_NE(results[0].computedHash, results[1].computedHash);

    AudioChecksumResultsModel model{results};
    EXPECT_EQ(model.resultsToSave().size(), 0)
        << "two different hashes would be written to the one shared container tag";
    EXPECT_FALSE(results[0].writable);
    EXPECT_FALSE(results[1].writable);
}

// FFmpeg rounds chapter bounds to the nearest millisecond, so the last
// chapter's duration can exceed the decoded audio by < 1 ms (fooyin's own
// AudioVerifier allows for exactly this). Here the stream is 44130 frames
// (1000.68 ms) and the chapter says 1001 ms -> 44144 frames expected; the
// worker reports "Decoder ended before the track segment was complete".
TEST_F(WorkerTest, LastChapterRoundedUpBySubMillisecondIsNotAnError)
{
    const auto pcm     = makeStereoS16(44130);
    const QString path = writeFile(u"lastchapter.acraw"_s, 44100, pcm);

    Track track = makeTrack(path, 44100, 1001);
    track.setIsChapter(true);

    const ChecksumResult r = compute(track);
    EXPECT_NE(r.status, Status::Error) << r.errorString.toStdString();
    EXPECT_EQ(r.computedHash, md5OfFrames(pcm, 0, 44130));
}

QString md5OfBytes(const void* data, size_t bytes)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayView{static_cast<const char*>(data), static_cast<qsizetype>(bytes)},
                                 QCryptographicHash::Md5)
            .toHex());
}

class WorkerPathsTest : public WorkerTest
{
protected:
    template<typename T>
    QString writeSamples(const QString& name, SampleFormat format, const std::vector<T>& samples)
    {
        const QString path = m_dir.filePath(name);
        EXPECT_TRUE(TestSupport::writeRawFile(path, 44100, 2, format,
                                              std::as_bytes(std::span{samples.data(), samples.size()})));
        return path;
    }

    static Track flacTrack(const QString& path, int bitDepth)
    {
        Track track = makeTrack(path, 44100, 500);
        track.setCodec(u"FLAC"_s);
        track.setBitDepth(bitDepth);
        return track;
    }
};

// 16-bit FLAC: the STREAMINFO MD5 covers the raw little-endian samples.
TEST_F(WorkerPathsTest, Flac16HashesTheNativeSamples)
{
    const auto pcm         = makeStereoS16(22050);
    const QString path     = writeFile(u"flac16.acraw"_s, 44100, pcm);
    const ChecksumResult r = compute(flacTrack(path, 16));
    EXPECT_EQ(r.status, Status::New) << r.errorString.toStdString();
    EXPECT_EQ(r.algorithm, u"MD5 (FLAC)"_s);
    EXPECT_EQ(r.computedHash, md5OfFrames(pcm, 0, 22050));
}

TEST_F(WorkerPathsTest, Flac8HashesSignedNativeSamplesFromEitherDecoderFormat)
{
    const std::vector<uint8_t> native{0x80, 0xff, 0, 0x7f};
    const std::vector<int16_t> expanded{-32768, -256, 0, 32512};
    const std::vector<uint8_t> offset{0, 127, 128, 255};
    const auto signedPath = writeSamples(u"flac8signed.acraw"_s, SampleFormat::S16, expanded);
    const auto unsignedPath = writeSamples(u"flac8unsigned.acraw"_s, SampleFormat::U8, offset);
    const auto expected = md5OfBytes(native.data(), native.size());

    for(const auto& path : {signedPath, unsignedPath}) {
        const auto result = compute(flacTrack(path, 8));
        EXPECT_EQ(result.algorithm, u"MD5 (FLAC)"_s);
        EXPECT_EQ(result.computedHash, expected);
    }

    Track tagged = flacTrack(signedPath, 8);
    const auto legacy = md5OfBytes(expanded.data(), expanded.size() * sizeof(expanded[0]));
    tagged.replaceExtraTag(AudioChecksumSettings::load().tagField, legacy);
    const auto result = compute(tagged);
    EXPECT_EQ(result.status, Status::Match);
    EXPECT_EQ(result.algorithm, u"MD5 (S16)"_s);
    EXPECT_EQ(result.computedHash, legacy);
}

// 24-bit FLAC decodes to S24In32 shifted left by 8 (fooyin's FLAC decoder),
// while the STREAMINFO MD5 covers packed 3-byte samples.
TEST_F(WorkerPathsTest, Flac24HashesPackedThreeByteSamples)
{
    std::vector<int32_t> words;
    std::vector<uint8_t> packed;
    for(int i{0}; i < 2 * 22050; ++i) {
        const auto value = static_cast<int32_t>((static_cast<int64_t>(i) * 104729) % 16777216 - 8388608); // full 24-bit range, both signs
        words.push_back(static_cast<int32_t>(static_cast<uint32_t>(value) << 8));
        packed.push_back(static_cast<uint8_t>(value & 0xFF));
        packed.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
        packed.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
    }
    const QString path     = writeSamples(u"flac24.acraw"_s, SampleFormat::S24In32, words);
    const ChecksumResult r = compute(flacTrack(path, 24));
    EXPECT_EQ(r.status, Status::New) << r.errorString.toStdString();
    EXPECT_EQ(r.algorithm, u"MD5 (FLAC)"_s);
    EXPECT_EQ(r.computedHash, md5OfBytes(packed.data(), packed.size()));
}

// A width the decoder does not output natively (20-bit FLAC in S24In32) can
// never match STREAMINFO, so it falls back to the S16 hash.
TEST_F(WorkerPathsTest, OddFlacBitDepthFallsBackToS16)
{
    const auto pcm = makeStereoS16(22050);
    std::vector<int32_t> words;
    for(const int16_t s : pcm) {
        words.push_back(static_cast<int32_t>(s) * 65536);
    }
    const QString path     = writeSamples(u"flac20.acraw"_s, SampleFormat::S24In32, words);
    const ChecksumResult r = compute(flacTrack(path, 20));
    EXPECT_EQ(r.status, Status::New) << r.errorString.toStdString();
    EXPECT_EQ(r.algorithm, u"MD5 (S16)"_s);
    EXPECT_EQ(r.computedHash, md5OfFrames(pcm, 0, 22050));
}

// Non-FLAC input at another width is hashed as S16: the same audio in S32
// gives the same checksum as in S16.
TEST_F(WorkerPathsTest, WiderInputIsHashedAsS16)
{
    const auto pcm = makeStereoS16(22050);
    std::vector<int32_t> words;
    for(const int16_t s : pcm) {
        words.push_back(static_cast<int32_t>(s) * 65536);
    }
    const QString path = writeSamples(u"s32.acraw"_s, SampleFormat::S32, words);
    Track track        = makeTrack(path, 44100, 500);
    track.setBitDepth(32);
    const ChecksumResult r = compute(track);
    EXPECT_EQ(r.status, Status::New) << r.errorString.toStdString();
    EXPECT_EQ(r.algorithm, u"MD5 (S16)"_s);
    EXPECT_EQ(r.computedHash, md5OfFrames(pcm, 0, 22050));
}

TEST_F(WorkerPathsTest, StoredTagMatchesCaseInsensitively)
{
    const auto pcm     = makeStereoS16(4410);
    const QString path = writeFile(u"tagged.acraw"_s, 44100, pcm);
    Track track        = makeTrack(path, 44100, 100);
    track.replaceExtraTag(QString::fromLatin1(DefaultTagFieldName), md5OfFrames(pcm, 0, 4410).toUpper());
    const ChecksumResult r = compute(track);
    EXPECT_EQ(r.status, Status::Match) << r.errorString.toStdString();
    EXPECT_EQ(r.storedHash, md5OfFrames(pcm, 0, 4410));
}

TEST_F(WorkerPathsTest, DifferentStoredTagIsAMismatch)
{
    const auto pcm     = makeStereoS16(4410);
    const QString path = writeFile(u"damaged.acraw"_s, 44100, pcm);
    Track track        = makeTrack(path, 44100, 100);
    track.replaceExtraTag(QString::fromLatin1(DefaultTagFieldName), u"0123456789abcdef0123456789abcdef"_s);
    const ChecksumResult r = compute(track);
    EXPECT_EQ(r.status, Status::Mismatch);
    EXPECT_EQ(r.computedHash, md5OfFrames(pcm, 0, 4410));
}

TEST_F(WorkerPathsTest, RemoteStreamsAreRejected)
{
    const ChecksumResult r = compute(Track{u"http://example.invalid/stream.mp3"_s});
    EXPECT_EQ(r.status, Status::Error);
    EXPECT_EQ(r.errorString, u"Remote streams cannot be verified"_s);
}

TEST_F(WorkerPathsTest, MissingDecoderIsAnError)
{
    const QString path = m_dir.filePath(u"unknown.xyz"_s);
    QFile file{path};
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("not audio");
    file.close();
    const ChecksumResult r = compute(makeTrack(path, 44100, 100));
    EXPECT_EQ(r.status, Status::Error);
    EXPECT_EQ(r.errorString, u"No decoder available"_s);
    EXPECT_TRUE(r.computedHash.isEmpty());
}

TEST_F(WorkerPathsTest, CancelledScanGivesNoHash)
{
    const auto pcm     = makeStereoS16(44100);
    const QString path = writeFile(u"cancel.acraw"_s, 44100, pcm);
    CancellationToken token;
    token.cancel();
    const AudioChecksumWorker worker{m_loader};
    const ChecksumResult r = worker.computeChecksum(makeTrack(path, 44100, 1000), token);
    EXPECT_EQ(r.status, Status::Error);
    EXPECT_EQ(r.errorString, u"Cancelled"_s);
    EXPECT_TRUE(r.computedHash.isEmpty());
}

TEST_F(WorkerPathsTest, CueTrackPastTheEndOfTheFileIsAnError)
{
    const auto pcm     = makeStereoS16(44100);
    const QString path = writeFile(u"shortimage.acraw"_s, 44100, pcm);
    Track track        = makeTrack(path, 44100, 1000);
    makeCueTrack(track, 150, 225); // 2 s .. 3 s of a 1 s file
    const ChecksumResult r = compute(track);
    EXPECT_EQ(r.status, Status::Error);
    EXPECT_EQ(r.errorString, u"Decoder ended before the track segment was complete"_s);
}

// A FLAC CUE track hashes only its segment, so the whole-file STREAMINFO
// comparison does not apply: it uses the S16 hash.
TEST_F(WorkerPathsTest, FlacCueTrackUsesTheS16Hash)
{
    const auto pcm     = makeStereoS16(44100 * 2);
    const QString path = writeFile(u"flacimage.acraw"_s, 44100, pcm);
    Track track        = flacTrack(path, 16);
    makeCueTrack(track, 75, 150);
    const ChecksumResult r = compute(track);
    EXPECT_EQ(r.status, Status::New) << r.errorString.toStdString();
    EXPECT_EQ(r.algorithm, u"MD5 (S16)"_s);
    EXPECT_EQ(r.computedHash, md5OfFrames(pcm, 44100, 44100));
}

} // namespace
} // namespace Fooyin::AudioChecksum
