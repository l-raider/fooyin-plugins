#include "audiochecksumcancellation.h"
#include "audiochecksumdefs.h"
#include "audiochecksumresultsmodel.h"
#include "audiochecksumworker.h"
#include "testsupport.h"

#include <core/constants.h>

#include <QCryptographicHash>
#include <QDir>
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

} // namespace
} // namespace Fooyin::AudioChecksum
