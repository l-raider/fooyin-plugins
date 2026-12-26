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

#include "signalgen.h"
#include "testdecoder.h"

#include "keyanalyzercancellation.h"
#include "keyanalyzerdefs.h"
#include "keyanalyzerscanner.h"
#include "keyanalyzerworker.h"

#include <core/constants.h>

#include <gtest/gtest.h>

#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <future>
#include <map>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer::TestSupport {
namespace {

constexpr int Rate = 44100;
constexpr MusicalKey AMinor{9, false};
constexpr MusicalKey FSharpMajor{6, true};

class WorkerTest : public ::testing::Test
{
protected:
    [[nodiscard]] QString path(const QString& name) const
    {
        return m_dir.filePath(name);
    }

    QString write(const QString& name, const std::vector<float>& mono, int sampleRate = Rate, int channels = 1)
    {
        const auto pcm = toS16(channels == 1 ? mono : interleave(mono, channels));
        EXPECT_TRUE(writeRawFile<int16_t>(path(name), sampleRate, channels, SampleFormat::S16, pcm));
        return path(name);
    }

    [[nodiscard]] KeyResult analyse(const Track& track, const KeyAnalyzerSettings& settings = {}) const
    {
        const KeyAnalyzerWorker worker{makeWritableTestLoader()};
        CancellationToken token;
        return worker.detectKey(track, settings, token);
    }

    [[nodiscard]] Track cueTrack(const QString& file, int startSecond, std::optional<int> endSecond) const
    {
        Track track = makeTrack(file, endSecond ? static_cast<uint64_t>(*endSecond - startSecond) * 1000 : 0);
        track.setCuePath(path(u"image.cue"_s));
        track.setOffset(static_cast<uint64_t>(startSecond) * 1000);
        track.setExtraProperty(QString::fromLatin1(Constants::CueIndex01Sector), QString::number(startSecond * 75));
        if(endSecond) {
            track.setExtraProperty(QString::fromLatin1(Constants::CueEndSector), QString::number(*endSecond * 75));
        }
        return track;
    }

    static void expectKey(const KeyResult& result, const QString& key)
    {
        EXPECT_EQ(result.status, KeyResult::Status::Analysed) << result.errorString.toStdString();
        EXPECT_EQ(result.keyText().toStdString(), key.toStdString());
    }

    static void expectError(const KeyResult& result, const QString& error)
    {
        EXPECT_EQ(result.status, KeyResult::Status::Error);
        EXPECT_EQ(result.errorString.toStdString(), error.toStdString());
        EXPECT_FALSE(result.key);
        EXPECT_TRUE(result.keyText().isEmpty());
    }

    QTemporaryDir m_dir{QDir{QString::fromLatin1(KEYANALYZER_TEST_BINARY_DIR)}.filePath(u"tmp-XXXXXX"_s)};
};

TEST_F(WorkerTest, FindsTheKeyWithEveryAlgorithm)
{
    const Track track = makeTrack(write(u"a.fbraw"_s, cadence(AMinor, Rate, 12.0), Rate, 2), 12000);
    for(const KeyAlgorithm algorithm : availableAlgorithms()) {
        const KeyResult result = analyse(track, {.algorithm = algorithm});
        expectKey(result, u"8A"_s);
        EXPECT_EQ(result.algorithm, algorithm);
        EXPECT_TRUE(result.writable);
        EXPECT_FALSE(result.withKeyField);
    }
}

TEST_F(WorkerTest, UsesTheRequestedNotation)
{
    const Track track = makeTrack(write(u"a.fbraw"_s, cadence(AMinor, Rate, 8.0)), 8000);
    expectKey(analyse(track, {.notation = KeyNotation::OpenKey}), u"1m"_s);
    expectKey(analyse(track, {.notation = KeyNotation::Traditional}), u"Am"_s);
}

// 16 s in A minor, then 40 s in F sharp major.
TEST_F(WorkerTest, AnalysesTheWholeTrackOrItsStart)
{
    const QString file = write(u"change.fbraw"_s, joined(cadence(AMinor, Rate, 16.0), cadence(FSharpMajor, Rate, 40.0)));
    for(const KeyAlgorithm algorithm : availableAlgorithms()) {
        const auto analyseSeconds = [&](int seconds, uint64_t durationMs) {
            return analyse(makeTrack(file, durationMs), {.algorithm = algorithm, .sampleLength = seconds});
        };
        expectKey(analyseSeconds(0, 56000), u"2B"_s);
        expectKey(analyseSeconds(16, 56000), u"8A"_s);
        expectKey(analyseSeconds(3600, 56000), u"2B"_s);
        // The tagged duration is not used: it can be missing or wrong.
        expectKey(analyseSeconds(0, 0), u"2B"_s);
        expectKey(analyseSeconds(0, 1000), u"2B"_s);
    }
}

TEST_F(WorkerTest, CueTracksAreAnalysedWithinTheirBounds)
{
    // CUE sectors are 1/75 s at any rate, not 588 frames.
    constexpr int CueRate = 96000;
    const auto samples    = joined(joined(cadence(AMinor, CueRate, 16.0), cadence(FSharpMajor, CueRate, 16.0)),
                                   cadence(MusicalKey{0, true}, CueRate, 16.0));
    for(const QString& extension : {u"fbraw"_s, u"fbrawns"_s}) { // with and without seeking
        const QString file = write(u"image."_s + extension, samples, CueRate);
        expectKey(analyse(cueTrack(file, 0, 16)), u"8A"_s);
        expectKey(analyse(cueTrack(file, 16, 32)), u"2B"_s);
        // The last track has no end and no known duration.
        expectKey(analyse(cueTrack(file, 32, {})), u"8B"_s);
    }
}

TEST_F(WorkerTest, ALimitAlsoAppliesWithinASegment)
{
    const QString file = write(u"image.fbraw"_s, joined(joined(cadence(FSharpMajor, Rate, 10.0), cadence(AMinor, Rate, 8.0)),
                                                        cadence(FSharpMajor, Rate, 30.0)));
    expectKey(analyse(cueTrack(file, 10, 48), {.sampleLength = 8}), u"8A"_s);
    expectKey(analyse(cueTrack(file, 10, 48)), u"2B"_s);
    expectKey(analyse(cueTrack(file, 10, 18), {.sampleLength = 30}), u"8A"_s);
}

TEST_F(WorkerTest, ChaptersAreAnalysedWithinTheirBounds)
{
    auto samples = joined(cadence(FSharpMajor, Rate, 16.0), cadence(AMinor, Rate, 16.0));
    samples.resize(samples.size() - 10);
    const QString file = write(u"book.fbraw"_s, samples);

    Track first = makeTrack(file, 16000);
    first.setIsChapter(true);
    expectKey(analyse(first), u"2B"_s);

    // This chapter's rounded end is 10 frames after the end of the audio.
    Track second = makeTrack(file, 16000);
    second.setIsChapter(true);
    second.setOffset(16000);
    expectKey(analyse(second), u"8A"_s);

    // An unknown duration runs to the end of the file.
    second.setDuration(0);
    expectKey(analyse(second), u"8A"_s);
}

TEST_F(WorkerTest, SegmentsAreReadOnlyAndIgnoreInheritedKeys)
{
    Track chapter = makeTrack(write(u"book.fbraw"_s, cadence(AMinor, Rate, 8.0)), 8000);
    chapter.replaceExtraTag(QLatin1String{InitialKeyField}, u"1A"_s);
    EXPECT_TRUE(analyse(chapter).writable);
    EXPECT_EQ(analyse(chapter).stored.initialKey, QStringList{u"1A"_s});

    chapter.setIsChapter(true);
    const KeyResult result = analyse(chapter, {.skipExisting = true});
    expectKey(result, u"8A"_s);
    EXPECT_FALSE(result.writable);
    EXPECT_TRUE(result.stored.isEmpty());
}

TEST_F(WorkerTest, SkipsOnlyTracksWithAValidKey)
{
    const QString file = write(u"a.fbraw"_s, cadence(AMinor, Rate, 8.0));
    const auto status  = [&](const char* field, const QString& value, bool skip) {
        Track track = makeTrack(file, 8000);
        track.replaceExtraTag(QLatin1String{field}, value);
        return analyse(track, {.skipExisting = skip}).status;
    };
    EXPECT_EQ(status(InitialKeyField, u"Am"_s, true), KeyResult::Status::Skipped);
    EXPECT_EQ(status(KeyField, u"9A"_s, true), KeyResult::Status::Skipped) << "the fallback counts too";
    EXPECT_EQ(status(InitialKeyField, u"Am"_s, false), KeyResult::Status::Analysed);
    EXPECT_EQ(status(InitialKeyField, u"unknown"_s, true), KeyResult::Status::Analysed);

    Track conflicting = makeTrack(file, 8000);
    conflicting.replaceExtraTag(QLatin1String{InitialKeyField}, u"unknown"_s);
    conflicting.replaceExtraTag(QLatin1String{KeyField}, u"9A"_s);
    const KeyResult skipped = analyse(conflicting, {.skipExisting = true});
    EXPECT_EQ(skipped.status, KeyResult::Status::Skipped);
    EXPECT_FALSE(skipped.key);
    EXPECT_FALSE(skipped.algorithm);
    EXPECT_EQ(skipped.stored, (KeyTags{.initialKey = {u"unknown"_s}, .key = {u"9A"_s}}));
}

TEST_F(WorkerTest, SilentAndShortTracksHaveNoKey)
{
    for(const KeyAlgorithm algorithm : availableAlgorithms()) {
        const KeyAnalyzerSettings settings{.algorithm = algorithm};
        expectError(analyse(makeTrack(write(u"silence.fbraw"_s, silence(Rate, 20.0)), 20000), settings),
                    u"No key found (the audio is silent)"_s);
        expectError(analyse(makeTrack(write(u"short.fbraw"_s, cadence(AMinor, Rate, 0.9)), 900), settings),
                    u"Too short for key detection (less than 1 s)"_s);
        expectError(analyse(makeTrack(write(u"empty.fbraw"_s, {}), 0), settings),
                    u"Too short for key detection (less than 1 s)"_s);
        // Exactly one second is enough, also as the limit.
        EXPECT_TRUE(analyse(makeTrack(write(u"second.fbraw"_s, cadence(AMinor, Rate, 1.0)), 1000), settings).key);
    }
}

TEST_F(WorkerTest, ChecksTheMinimumSampleRate)
{
    const Track low = makeTrack(write(u"low.fbraw"_s, cadence(AMinor, 4000, 10.0), 4000), 10000);
    expectError(analyse(low, {.algorithm = KeyAlgorithm::KeyFinder}),
                u"Sample rate too low for libkeyfinder (below 8 kHz)"_s);
    const Track middle = makeTrack(write(u"middle.fbraw"_s, cadence(AMinor, 8000, 10.0), 8000), 10000);
    expectKey(analyse(middle, {.algorithm = KeyAlgorithm::KeyFinder}), u"8A"_s);
    expectError(analyse(middle, {.algorithm = KeyAlgorithm::QueenMary}),
                u"Sample rate too low for Queen Mary (below 22.05 kHz)"_s);
}

TEST_F(WorkerTest, ReportsErrors)
{
    KeyResult remote = analyse(Track{u"http://example.invalid/stream.mp3"_s});
    expectError(remote, u"Remote streams cannot be analyzed"_s);
    EXPECT_FALSE(remote.writable);

    expectError(analyse(Track{path(u"unknown.xyz"_s)}), u"No decoder available"_s);

    const auto samples = cadence(AMinor, Rate, 10.0);
    expectError(analyse(makeTrack(write(u"broken.fberr"_s, samples), 10000)), u"Simulated decoder failure"_s);

    expectError(analyse(cueTrack(write(u"image.fbraw"_s, samples), 4, 4)), u"Invalid CUE track boundaries"_s);
    for(const QString& extension : {u"fbraw"_s, u"fbrawns"_s}) {
        expectError(analyse(cueTrack(write(u"image."_s + extension, samples), 5, 20)),
                    u"Decoder ended before the track segment was complete"_s);
        expectError(analyse(cueTrack(path(u"image."_s + extension), 20, 30)),
                    u"Decoder ended before the track segment was complete"_s);
    }

    Track chapter = makeTrack(path(u"image.fbrawns"_s), 5000);
    chapter.setIsChapter(true);
    chapter.setOffset(5000);
    expectError(analyse(chapter), u"Decoder cannot seek to the track segment"_s);
}

TEST_F(WorkerTest, CancelledAnalysisGivesNoKey)
{
    const Track track = makeTrack(write(u"a.fbraw"_s, cadence(AMinor, Rate, 10.0)), 10000);
    const KeyAnalyzerWorker worker{makeTestLoader()};
    CancellationToken token;
    token.cancel();
    expectError(worker.detectKey(track, {}, token), u"Cancelled"_s);
}

TEST_F(WorkerTest, CancellingAbortsABlockedDecoder)
{
    const Track track = makeTrack(write(u"slow.keyblock"_s, cadence(AMinor, Rate, 2.0)), 2000);
    const KeyAnalyzerWorker worker{makeTestLoader()};
    CancellationToken token;
    RawTestDecoder::blockedReads = 0;
    auto result = std::async(std::launch::async, [&] { return worker.detectKey(track, {}, token); });
    ASSERT_TRUE(QTest::qWaitFor([] { return RawTestDecoder::blockedReads > 0; }, 10000));
    token.cancel();
    ASSERT_EQ(result.wait_for(std::chrono::seconds{10}), std::future_status::ready);
    expectError(result.get(), u"Cancelled"_s);
}

class ScannerTest : public WorkerTest
{
protected:
    //! Results by path of a scan of @p tracks.
    std::map<QString, QString> scan(const TrackList& tracks, const KeyAnalyzerSettings& settings)
    {
        std::map<QString, QString> keys;
        KeyAnalyzerScanner scanner{makeWritableTestLoader()};
        QObject::connect(&scanner, &KeyAnalyzerScanner::trackScanned, &scanner, [&keys](const KeyResult& result) {
            keys[result.track.filepath()] = result.key ? result.keyText() : result.errorString;
        });
        QSignalSpy finished{&scanner, &KeyAnalyzerScanner::scanFinished};
        scanner.scanTracks(tracks, settings);
        EXPECT_TRUE(finished.wait(30000));
        return keys;
    }
};

TEST_F(ScannerTest, GivesTheSameKeysWithOneAndAllThreads)
{
    TrackList tracks;
    std::map<QString, QString> expected;
    for(int i{0}; i < 24; ++i) {
        const MusicalKey key{i % 12, i < 12};
        const QString file = write(u"%1.fbraw"_s.arg(i), cadence(key, Rate, 8.0 + 0.1 * i));
        tracks.push_back(makeTrack(file, 0));
        expected[file] = keyText(key, KeyNotation::Camelot);
    }
    for(const KeyAlgorithm algorithm : availableAlgorithms()) {
        EXPECT_EQ(scan(tracks, {.algorithm = algorithm, .concurrencyCount = 1}), expected);
        EXPECT_EQ(scan(tracks, {.algorithm = algorithm, .concurrencyAuto = true}), expected);
    }
}

TEST_F(ScannerTest, UsesTheThreadCountOfTheSettings)
{
    TrackList tracks;
    for(int i{0}; i < maximumThreadCount() + 4; ++i) {
        tracks.push_back(makeTrack(write(u"%1.keyblock"_s.arg(i), cadence(AMinor, Rate, 1.0)), 1000));
    }
    const auto running = [&](const KeyAnalyzerSettings& settings) {
        const int before = RawTestDecoder::instances;
        KeyAnalyzerScanner scanner{makeTestLoader()};
        scanner.scanTracks(tracks, settings);
        // Every thread blocks in its first track; give a surplus one time to show.
        EXPECT_TRUE(QTest::qWaitFor([&] { return RawTestDecoder::instances - before >= settings.threadCount(); }, 10000));
        QTest::qWait(100);
        return RawTestDecoder::instances - before;
    };
    const int two = std::min(2, maximumThreadCount());
    EXPECT_EQ(running({.concurrencyCount = 1}), 1);
    EXPECT_EQ(running({.concurrencyCount = two}), two);
    EXPECT_EQ(running({.concurrencyAuto = true}), maximumThreadCount());
}

TEST_F(ScannerTest, DestroyingItStopsAParallelScan)
{
    TrackList tracks;
    for(int i{0}; i < 40; ++i) {
        tracks.push_back(makeTrack(write(u"%1.fbraw"_s.arg(i), cadence(AMinor, Rate, 4.0)), 4000));
    }
    tracks.insert(tracks.begin(), makeTrack(write(u"slow.keyblock"_s, cadence(AMinor, Rate, 1.0)), 1000));
    const int before = RawTestDecoder::instances;
    {
        KeyAnalyzerScanner scanner{makeTestLoader()};
        scanner.scanTracks(tracks, {.concurrencyAuto = true});
        QTest::qWait(20);
        scanner.close();
    }
    EXPECT_EQ(RawTestDecoder::instances, before);
}

} // namespace
} // namespace Fooyin::KeyAnalyzer::TestSupport
