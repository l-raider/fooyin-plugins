/*
 * Fooyin Fake Bitrate Detector Plugin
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

#include "fakebitratesettings.h"
#include "scan/cancellation.h"
#include "scan/fakebitrateworker.h"
#include "signalgen.h"
#include "testdecoder.h"

#include <core/constants.h>
#include <core/engine/audiobuffer.h>

#include <gtest/gtest.h>

#include <QProcess>

#include <tuple>
#include <QStandardPaths>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {
namespace {

using namespace TestSupport;

constexpr int Rate = 44100;

class WorkerTest : public ::testing::Test
{
protected:
    QString writeS16(const QString& name, const std::vector<float>& mono, int channels = 2, int rate = Rate)
    {
        const QString path       = m_dir.filePath(name);
        const auto interleaved   = channels == 2 ? Gen::toStereo(mono) : mono;
        const auto pcm           = toS16(interleaved);
        EXPECT_TRUE(writeRawFile<int16_t>(path, rate, channels, SampleFormat::S16, pcm));
        return path;
    }

    TrackResult analyse(const Track& track, const ScanOptions& options = {})
    {
        CancellationToken token;
        return FakeBitrateWorker{m_loader}.analyse(track, options, token);
    }

    QTemporaryDir m_dir;
    std::shared_ptr<AudioLoader> m_loader{makeTestLoader()};
};

TEST_F(WorkerTest, DetectsBrickwallTranscode)
{
    const auto path   = writeS16(u"wall.fbraw"_s, Gen::shapedNoise(Rate, 30.0, Gen::brickwall(16620.0), 41));
    const auto result = analyse(makeTrack(path, 30000));

    ASSERT_EQ(result.status, TrackResult::Status::Analysed) << result.error.toStdString();
    EXPECT_EQ(result.analysis.verdict, LosslessVerdict::Uncertain);  // a wall, but no codec traces
    ASSERT_TRUE(result.analysis.cutoffHz.has_value());
    EXPECT_NEAR(*result.analysis.cutoffHz, 16620.0, 150.0);
    EXPECT_EQ(result.analysis.effectiveBits, 16);
    EXPECT_EQ(result.stream.sampleRate, Rate);
    EXPECT_EQ(result.stream.channels, 2);
    EXPECT_TRUE(result.stream.lossless);
    EXPECT_EQ(result.formatDescription, u"FLAC 16/44.1"_s);
    EXPECT_FALSE(result.writable);  // no metadata reader registered
}

TEST_F(WorkerTest, GenuineFullBand)
{
    const auto path   = writeS16(u"full.fbraw"_s, Gen::shapedNoise(Rate, 30.0, Gen::fullBand(), 42));
    const auto result = analyse(makeTrack(path, 30000));
    ASSERT_EQ(result.status, TrackResult::Status::Analysed);
    EXPECT_EQ(result.analysis.verdict, LosslessVerdict::Genuine);
}

TEST_F(WorkerTest, FloatAndS32Formats)
{
    const auto mono   = Gen::shapedNoise(Rate, 20.0, Gen::brickwall(16620.0), 43);
    const auto stereo = Gen::toStereo(mono);

    const QString floatPath = m_dir.filePath(u"float.fbraw"_s);
    ASSERT_TRUE(writeRawFile<float>(floatPath, Rate, 2, SampleFormat::F32, stereo));
    auto result = analyse(makeTrack(floatPath, 20000, u"FLAC"_s, 24));
    ASSERT_EQ(result.status, TrackResult::Status::Analysed);
    EXPECT_EQ(result.analysis.verdict, LosslessVerdict::Uncertain);
    EXPECT_EQ(result.analysis.effectiveBits, 0);  // float: depth not measurable

    const QString s32Path = m_dir.filePath(u"s32.fbraw"_s);
    const auto s32        = Gen::quantiseLeftAligned(stereo, 16);  // 16-bit content in 24-bit FLAC
    ASSERT_TRUE(writeRawFile<int32_t>(s32Path, Rate, 2, SampleFormat::S24In32, s32));
    result = analyse(makeTrack(s32Path, 20000, u"FLAC"_s, 24));
    ASSERT_EQ(result.status, TrackResult::Status::Analysed);
    EXPECT_EQ(result.analysis.effectiveBits, 16);
    EXPECT_EQ(result.analysis.hires, HiResVerdict::PaddedBitDepth);
    EXPECT_EQ(result.formatDescription, u"FLAC 24/44.1"_s);
}

TEST_F(WorkerTest, LossyFakeBitrate)
{
    const auto path = writeS16(u"lossy.fbraw"_s, Gen::shapedNoise(Rate, 20.0, Gen::brickwall(16620.0), 44));
    const auto result = analyse(makeTrack(path, 20000, u"MP3"_s, 0, false, 320));
    ASSERT_EQ(result.status, TrackResult::Status::Analysed);
    EXPECT_EQ(result.analysis.verdict, LosslessVerdict::FakeBitrate);
    EXPECT_EQ(result.analysis.estimatedKbps, 128);
    EXPECT_EQ(result.formatDescription, u"MP3 · 320 kbps"_s);
}

TEST_F(WorkerTest, LossyNotCheckedSkipsDecoding)
{
    const auto path = writeS16(u"lossy.fbraw"_s, Gen::shapedNoise(Rate, 5.0, Gen::fullBand(), 45));
    ScanOptions options;
    options.analysis.checkLossy = false;
    const auto result           = analyse(makeTrack(path, 5000, u"MP3"_s, 0, false, 320), options);
    ASSERT_EQ(result.status, TrackResult::Status::Analysed);
    EXPECT_EQ(result.analysis.verdict, LosslessVerdict::NotChecked);
}

TEST_F(WorkerTest, SampledReadingSeeksWindows)
{
    const auto path = writeS16(u"long.fbraw"_s, Gen::shapedNoise(Rate, 40.0, Gen::brickwall(16620.0), 46));
    ScanOptions options;
    options.sampled = SampledReading{.windows = 4, .windowSeconds = 5};

    RawTestDecoder::seeks = 0;
    const auto result     = analyse(makeTrack(path, 40000), options);
    ASSERT_EQ(result.status, TrackResult::Status::Analysed);
    EXPECT_EQ(RawTestDecoder::seeks.load(), 4);
    EXPECT_NEAR(result.analysis.analysedSeconds, 20.0, 0.1);
    EXPECT_EQ(result.analysis.verdict, LosslessVerdict::LikelyTranscode);
}

TEST_F(WorkerTest, SampledFallsBackWhenNotSeekable)
{
    const auto path = writeS16(u"long.fbrawns"_s, Gen::shapedNoise(Rate, 40.0, Gen::fullBand(), 47));
    ScanOptions options;
    options.sampled = SampledReading{.windows = 4, .windowSeconds = 5};
    const auto result = analyse(makeTrack(path, 40000), options);
    ASSERT_EQ(result.status, TrackResult::Status::Analysed);
    EXPECT_NEAR(result.analysis.analysedSeconds, 40.0, 0.1);
}

TEST_F(WorkerTest, BoundedSegmentReadsOnlyItsRange)
{
    // 30 s file; the "track" is seconds 10–20 (like a multi-track file).
    const auto path = writeS16(u"multi.fbraw"_s, Gen::shapedNoise(Rate, 30.0, Gen::fullBand(), 48));
    Track track     = makeTrack(path, 10000);
    track.setOffset(10000);
    const auto result = analyse(track);
    ASSERT_EQ(result.status, TrackResult::Status::Analysed) << result.error.toStdString();
    EXPECT_NEAR(result.analysis.analysedSeconds, 10.0, 0.05);
}

TEST_F(WorkerTest, SourceTagDoesNotSkipChaptersOrCueTracks)
{
    class WritableReader : public AudioReader
    {
    public:
        QStringList extensions() const override { return {u"fbraw"_s}; }
        bool canReadCover() const override { return false; }
        bool canWriteMetaData() const override { return true; }
        bool readTrack(const AudioSource&, Track&) override { return true; }
    };
    m_loader->addReader(u"WritableReader"_s, [] { return std::make_unique<WritableReader>(); });

    const auto path = writeS16(u"shared.fbraw"_s, Gen::shapedNoise(Rate, 4.0, Gen::fullBand(), 48));
    Track source = makeTrack(path, 4000);
    ScanOptions options;
    options.skipTagged = true;
    options.tagField = u"LOSSLESS_CHECK"_s;
    source.replaceExtraTag(options.tagField, u"Genuine"_s);
    const auto sourceResult = analyse(source, options);
    ASSERT_EQ(sourceResult.status, TrackResult::Status::Skipped);
    ASSERT_TRUE(sourceResult.writable);

    Track chapter = source;
    chapter.setIsChapter(true);
    Track cue = source;
    cue.setCuePath(u"Embedded"_s);
    for(const auto& segment : {chapter, cue}) {
        const auto result = analyse(segment, options);
        EXPECT_EQ(result.status, TrackResult::Status::Analysed) << result.error.toStdString();
        EXPECT_TRUE(result.storedTag.isEmpty());
        EXPECT_FALSE(result.writable);
    }
}

TEST_F(WorkerTest, SegmentOffsetNeedsSeekableDecoder)
{
    const auto path = writeS16(u"multi.fbrawns"_s, Gen::shapedNoise(Rate, 12.0, Gen::fullBand(), 49));
    Track track     = makeTrack(path, 5000);
    track.setOffset(5000);
    const auto result = analyse(track);
    EXPECT_EQ(result.status, TrackResult::Status::Error);
    EXPECT_FALSE(result.error.isEmpty());
}

TEST_F(WorkerTest, ChapterDurationMayRoundPastEndOfStream)
{
    const std::vector<int16_t> samples(Rate + 30, 100);
    const auto path = m_dir.filePath(u"chapter.fbraw"_s);
    ASSERT_TRUE(writeRawFile<int16_t>(path, Rate, 1, SampleFormat::S16, samples));

    Track chapter = makeTrack(path, 1001);
    chapter.setIsChapter(true);
    EXPECT_EQ(analyse(chapter).status, TrackResult::Status::Analysed);

    chapter.setDuration(1002);
    EXPECT_EQ(analyse(chapter).status, TrackResult::Status::Error);
}

TEST_F(WorkerTest, CueSectorBounds)
{
    const auto path = writeS16(u"cue.fbraw"_s, Gen::shapedNoise(Rate, 20.0, Gen::fullBand(), 50));
    Track track     = makeTrack(path, 0);
    // Sectors are 1/75 s: 5 s → 375, 15 s → 1125
    track.setExtraProperty(QString::fromLatin1(Constants::CueIndex01Sector), u"375"_s);
    track.setExtraProperty(QString::fromLatin1(Constants::CueEndSector), u"1125"_s);
    const auto result = analyse(track);
    ASSERT_EQ(result.status, TrackResult::Status::Analysed) << result.error.toStdString();
    EXPECT_NEAR(result.analysis.analysedSeconds, 10.0, 0.05);

    Track bad = makeTrack(path, 0);
    bad.setExtraProperty(QString::fromLatin1(Constants::CueIndex01Sector), u"1125"_s);
    bad.setExtraProperty(QString::fromLatin1(Constants::CueEndSector), u"375"_s);
    EXPECT_EQ(analyse(bad).status, TrackResult::Status::Error);
}

TEST_F(WorkerTest, CueSectorBoundsWithoutSeeking)
{
    const auto path = writeS16(u"cue.fbrawns"_s, Gen::shapedNoise(Rate, 20.0, Gen::fullBand(), 51));
    Track track     = makeTrack(path, 0);
    track.setExtraProperty(QString::fromLatin1(Constants::CueIndex01Sector), u"375"_s);
    track.setExtraProperty(QString::fromLatin1(Constants::CueEndSector), u"1125"_s);
    const auto result = analyse(track);
    ASSERT_EQ(result.status, TrackResult::Status::Analysed) << result.error.toStdString();
    EXPECT_NEAR(result.analysis.analysedSeconds, 10.0, 0.05);
}

// CUE sectors are 1/75 s at every sample rate (fooyin's AudioVerifier uses
// sampleRate / 75 frames per sector); 588 frames is only right at 44.1 kHz.
TEST_F(WorkerTest, CueSectorBoundsAt48k)
{
    constexpr int Rate48 = 48000;
    const auto path = writeS16(u"cue48.fbraw"_s, Gen::shapedNoise(Rate48, 20.0, Gen::fullBand(), 54), 2, Rate48);
    Track track     = makeTrack(path, 0);
    track.setExtraProperty(QString::fromLatin1(Constants::CueIndex01Sector), u"375"_s);  // 5 s
    track.setExtraProperty(QString::fromLatin1(Constants::CueEndSector), u"1125"_s);     // 15 s
    const auto result = analyse(track);
    ASSERT_EQ(result.status, TrackResult::Status::Analysed) << result.error.toStdString();
    EXPECT_NEAR(result.analysis.analysedSeconds, 10.0, 0.05);
}

TEST_F(WorkerTest, CueSectorBoundsAt48kWithoutSeeking)
{
    constexpr int Rate48 = 48000;
    const auto path = writeS16(u"cue48.fbrawns"_s, Gen::shapedNoise(Rate48, 20.0, Gen::fullBand(), 55), 2, Rate48);
    Track track     = makeTrack(path, 0);
    track.setExtraProperty(QString::fromLatin1(Constants::CueIndex01Sector), u"375"_s);
    track.setExtraProperty(QString::fromLatin1(Constants::CueEndSector), u"1125"_s);
    const auto result = analyse(track);
    ASSERT_EQ(result.status, TrackResult::Status::Analysed) << result.error.toStdString();
    EXPECT_NEAR(result.analysis.analysedSeconds, 10.0, 0.05);
}

// The span must also start at the index: frame i of the file holds the value i (mod 30000).
TEST_F(WorkerTest, CueStartLandsOnTheIndexFrame)
{
    for(const auto& [rate, sector, seekable] : {std::tuple{48000, uint64_t{375}, true}, {48000, uint64_t{375}, false},
                                                {32000, uint64_t{376}, true}, {44100, uint64_t{376}, true}}) {
        const auto frames = static_cast<std::size_t>(rate) * 20;
        std::vector<int16_t> pcm(frames);
        for(std::size_t i{0}; i < frames; ++i) {
            pcm[i] = static_cast<int16_t>(i % 30000);
        }
        const QString path
            = m_dir.filePath(u"index%1.%2"_s.arg(rate).arg(seekable ? u"fbraw"_s : u"fbrawns"_s));
        ASSERT_TRUE(writeRawFile<int16_t>(path, rate, 1, SampleFormat::S16, pcm));
        Track track = makeTrack(path, 20000);
        track.setExtraProperty(QString::fromLatin1(Constants::CueIndex01Sector), QString::number(sector));
        track.setExtraProperty(QString::fromLatin1(Constants::CueEndSector), QString::number(sector + 75));

        CancellationToken token;
        TrackPcmReader reader{m_loader, token};
        ASSERT_TRUE(reader.open(track).has_value());
        std::vector<int16_t> read;
        ASSERT_TRUE(reader
                        .read([&read](const AudioBuffer& buffer) {
                            const auto bytes = buffer.constData();
                            const auto* s    = reinterpret_cast<const int16_t*>(bytes.data());
                            read.insert(read.end(), s, s + bytes.size() / sizeof(int16_t));
                        })
                        .has_value());
        const uint64_t first = sector * static_cast<uint64_t>(rate) / 75;  // floor, like fooyin
        const uint64_t last  = (sector + 75) * static_cast<uint64_t>(rate) / 75;
        ASSERT_EQ(read.size(), last - first) << rate;
        EXPECT_EQ(read.front(), static_cast<int16_t>(first % 30000)) << rate << (seekable ? " seek" : " skip");
        EXPECT_EQ(read.back(), static_cast<int16_t>((last - 1) % 30000)) << rate;
    }
}

TEST_F(WorkerTest, CueEndBeyondFileIsAnError)
{
    const auto path = writeS16(u"cue.fbraw"_s, Gen::shapedNoise(Rate, 5.0, Gen::fullBand(), 52));
    Track track     = makeTrack(path, 0);
    track.setExtraProperty(QString::fromLatin1(Constants::CueIndex01Sector), u"0"_s);
    track.setExtraProperty(QString::fromLatin1(Constants::CueEndSector), u"7500"_s);  // 100 s
    EXPECT_EQ(analyse(track).status, TrackResult::Status::Error);
}

TEST_F(WorkerTest, DecoderErrorsAreReported)
{
    const auto path = m_dir.filePath(u"broken.fberr"_s);
    const auto pcm  = toS16(Gen::toStereo(Gen::shapedNoise(Rate, 5.0, Gen::fullBand(), 53)));
    ASSERT_TRUE(writeRawFile<int16_t>(path, Rate, 2, SampleFormat::S16, pcm));
    const auto result = analyse(makeTrack(path, 5000));
    EXPECT_EQ(result.status, TrackResult::Status::Error);
    EXPECT_EQ(result.error, u"Simulated decoder failure"_s);
}

TEST_F(WorkerTest, UnopenableTracks)
{
    EXPECT_EQ(analyse(makeTrack(m_dir.filePath(u"missing.fbraw"_s), 1000)).status, TrackResult::Status::Error);
    EXPECT_EQ(analyse(makeTrack(m_dir.filePath(u"unknown.xyz"_s), 1000)).status, TrackResult::Status::Error);

    const auto garbage = m_dir.filePath(u"garbage.fbraw"_s);
    QFile file{garbage};
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("not audio");
    file.close();
    EXPECT_EQ(analyse(makeTrack(garbage, 1000)).status, TrackResult::Status::Error);

    Track remote{u"http://example.invalid/stream.mp3"_s};
    const auto result = analyse(remote);
    EXPECT_EQ(result.status, TrackResult::Status::Error);
}

TEST_F(WorkerTest, SkipsAlreadyTaggedTracks)
{
    const auto path = writeS16(u"tagged.fbraw"_s, Gen::shapedNoise(Rate, 5.0, Gen::fullBand(), 54));
    Track track     = makeTrack(path, 5000);
    track.replaceExtraTag(u"LOSSLESS_CHECK"_s, u"Genuine"_s);

    ScanOptions options;
    options.tagField   = u"LOSSLESS_CHECK"_s;
    options.skipTagged = true;
    auto result        = analyse(track, options);
    EXPECT_EQ(result.status, TrackResult::Status::Skipped);
    EXPECT_EQ(result.storedTag, u"Genuine"_s);

    options.skipTagged = false;
    result             = analyse(track, options);
    EXPECT_EQ(result.status, TrackResult::Status::Analysed);
    EXPECT_EQ(result.storedTag, u"Genuine"_s);
}

TEST_F(WorkerTest, CancelledBeforeStart)
{
    const auto path = writeS16(u"c.fbraw"_s, Gen::shapedNoise(Rate, 5.0, Gen::fullBand(), 55));
    CancellationToken token;
    token.cancel();
    const auto result = FakeBitrateWorker{m_loader}.analyse(makeTrack(path, 5000), {}, token);
    EXPECT_EQ(result.status, TrackResult::Status::Cancelled);
}

TEST_F(WorkerTest, ReaderRequiresOpen)
{
    CancellationToken token;
    TrackPcmReader reader{m_loader, token};
    const auto read = reader.read([](const AudioBuffer&) { });
    ASSERT_FALSE(read.has_value());
    EXPECT_FALSE(read.error().cancelled);
    EXPECT_FALSE(reader.usedSampling());
}

// ---- Metadata mapping ----

TEST(StreamInfoFor, LosslessAndLossyMapping)
{
    const AudioFormat cd{SampleFormat::S16, 44100, 2};

    auto info = streamInfoFor(makeTrack(u"a.flac"_s, 1000, u"FLAC"_s, 24), cd);
    EXPECT_TRUE(info.lossless);
    EXPECT_EQ(info.containerBits, 24);
    EXPECT_FALSE(info.lossyFamily.has_value());

    info = streamInfoFor(makeTrack(u"a.mp3"_s, 1000, u"MP3"_s, 0, false, 320), cd);
    EXPECT_FALSE(info.lossless);
    EXPECT_EQ(info.lossyFamily, CodecFamily::Mp3);
    EXPECT_EQ(info.declaredKbps, 320);
    EXPECT_EQ(info.containerBits, 0);

    // No encoding field: infer from the codec name.
    Track noEncoding{u"a.wv"_s};
    noEncoding.setCodec(u"WavPack"_s);
    EXPECT_TRUE(streamInfoFor(noEncoding, cd).lossless);
    EXPECT_EQ(streamInfoFor(noEncoding, cd).containerBits, 16);  // from decoded format

    Track opus{u"a.opus"_s};
    opus.setCodec(u"Opus"_s);
    EXPECT_FALSE(streamInfoFor(opus, cd).lossless);

    Track mpc{u"a.mpc"_s};
    mpc.setCodec(u"MPC"_s);
    EXPECT_FALSE(streamInfoFor(mpc, cd).lossless);
    EXPECT_FALSE(streamInfoFor(mpc, cd).lossyFamily.has_value());
}

TEST(DescribeFormat, Labels)
{
    StreamInfo info{.sampleRate = 96000, .channels = 2, .containerBits = 24, .lossless = true};
    EXPECT_EQ(describeFormat(makeTrack(u"a"_s, 0, u"FLAC"_s), info), u"FLAC 24/96"_s);
    info.containerBits = 0;
    info.sampleRate    = 88200;
    EXPECT_EQ(describeFormat(makeTrack(u"a"_s, 0, u"ALAC"_s), info), u"ALAC ?/88.2"_s);
    info = {.sampleRate = 44100, .lossless = false};
    EXPECT_EQ(describeFormat(makeTrack(u"a"_s, 0, u"AAC"_s), info), u"AAC"_s);
    EXPECT_EQ(describeFormat(Track{u"a"_s}, info), u"Unknown"_s);
}

TEST(ScanOptionsFromSettings, Mapping)
{
    FakeBitrateSettings settings;
    settings.mode        = AnalysisMode::Sampled;
    settings.sensitivity = Sensitivity::Aggressive;
    settings.checkLossy  = false;
    settings.skipTagged  = true;
    settings.tagField    = u"FOO"_s;
    const auto options   = ScanOptions::fromSettings(settings);
    ASSERT_TRUE(options.sampled.has_value());
    EXPECT_EQ(options.sampled->windows, FakeBitrateSettings::SampledWindows);
    EXPECT_EQ(options.analysis.params.convictFamilies, 1);
    EXPECT_FALSE(options.analysis.checkLossy);
    EXPECT_TRUE(options.skipTagged);
    EXPECT_EQ(options.tagField, u"FOO"_s);

    settings.mode = AnalysisMode::Full;
    EXPECT_FALSE(ScanOptions::fromSettings(settings).sampled.has_value());
}

TEST(FeedBuffer, UnsupportedFormatsAreIgnored)
{
    TrackAnalyzer analyzer{StreamInfo{.sampleRate = Rate, .channels = 1}, AnalysisOptions{}};
    EXPECT_TRUE(feedBuffer(analyzer, AudioBuffer{}));
    const std::vector<double> f64(1024, 0.25);
    const AudioBuffer buffer{reinterpret_cast<const uint8_t*>(f64.data()), f64.size() * sizeof(double),
                             AudioFormat{SampleFormat::F64, Rate, 1}, 0};
    EXPECT_TRUE(feedBuffer(analyzer, buffer));
}

// ---- Real codec round trip through the worker (needs ffmpeg + libmp3lame) ----

TEST_F(WorkerTest, RealMp3TranscodeRoundTrip)
{
    if(QStandardPaths::findExecutable(u"ffmpeg"_s).isEmpty()) {
        GTEST_SKIP() << "ffmpeg not available";
    }

    const auto mono = Gen::shapedNoise(Rate, 25.0, Gen::fullBand(), 56, 0.3);
    const auto pcm  = toS16(Gen::toStereo(mono));
    const QString rawIn = m_dir.filePath(u"src.s16"_s);
    {
        QFile file{rawIn};
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(reinterpret_cast<const char*>(pcm.data()), static_cast<qint64>(pcm.size() * sizeof(int16_t)));
    }
    const QString mp3    = m_dir.filePath(u"x.mp3"_s);
    const QString rawOut = m_dir.filePath(u"back.s16"_s);
    const auto run       = [](const QStringList& args) {
        QProcess process;
        process.start(u"ffmpeg"_s, QStringList{u"-v"_s, u"error"_s, u"-y"_s} + args);
        return process.waitForFinished(120000) && process.exitCode() == 0;
    };
    if(!run({u"-f"_s, u"s16le"_s, u"-ar"_s, u"44100"_s, u"-ac"_s, u"2"_s, u"-i"_s, rawIn, u"-c:a"_s, u"libmp3lame"_s,
             u"-b:a"_s, u"128k"_s, mp3})) {
        GTEST_SKIP() << "ffmpeg without libmp3lame";
    }
    ASSERT_TRUE(run({u"-i"_s, mp3, u"-f"_s, u"s16le"_s, u"-c:a"_s, u"pcm_s16le"_s, rawOut}));

    QFile decoded{rawOut};
    ASSERT_TRUE(decoded.open(QIODevice::ReadOnly));
    const QByteArray bytes = decoded.readAll();
    const std::span<const int16_t> back{reinterpret_cast<const int16_t*>(bytes.constData()),
                                        static_cast<std::size_t>(bytes.size()) / 2};
    const QString fake = m_dir.filePath(u"fake.fbraw"_s);
    ASSERT_TRUE(writeRawFile<int16_t>(fake, Rate, 2, SampleFormat::S16, back));

    const auto result = analyse(makeTrack(fake, 25000));
    ASSERT_EQ(result.status, TrackResult::Status::Analysed);
    EXPECT_EQ(result.analysis.verdict, LosslessVerdict::LikelyTranscode);
    ASSERT_TRUE(result.analysis.cutoffHz.has_value());
    EXPECT_NEAR(*result.analysis.cutoffHz, 16620.0, 400.0);
    EXPECT_NE(result.analysis.sourceEstimate.find("MP3 128k"), std::string::npos);
}

} // namespace
} // namespace Fooyin::FakeBitrate
