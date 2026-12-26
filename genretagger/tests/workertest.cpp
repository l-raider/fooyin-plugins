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

#include "testaudio.h"
#include "testdecoder.h"

#include "genretaggercancellation.h"
#include "genretaggerdefs.h"
#include "genretaggerscanner.h"
#include "genretaggerworker.h"
#include "tags/genretags.h"

#include <core/constants.h>

#include <gtest/gtest.h>

#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <future>
#include <limits>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger::TestSupport {
namespace {

constexpr int Rate = 44100;
//! Seconds from one patch to the next, and of one patch.
constexpr double PatchHopSeconds = 62.0 * 256.0 / ModelSampleRate;
constexpr double PatchSeconds    = 128.0 * 256.0 / ModelSampleRate;

class WorkerTest : public ::testing::Test
{
protected:
    [[nodiscard]] QString path(const QString& name) const
    {
        return m_dir.filePath(name);
    }

    QString write(const QString& name, const std::vector<float>& mono, int sampleRate = Rate)
    {
        EXPECT_TRUE(writeRawFile<int16_t>(path(name), sampleRate, 1, SampleFormat::S16, toS16(mono)));
        return path(name);
    }

    [[nodiscard]] GenreResult analyse(const Track& track, const GenreTaggerSettings& settings = {}) const
    {
        const GenreTaggerWorker worker{makeWritableTestLoader(), m_classifier};
        CancellationToken token;
        return worker.analyse(track, settings, token);
    }

    //! Patches the model got for @p track, or -1 after an error.
    [[nodiscard]] int patchesOf(const Track& track) const
    {
        m_classifier->patches = 0;
        const auto result     = analyse(track);
        return result.status == GenreResult::Status::Analysed ? m_classifier->patches.load() : -1;
    }

    static int expectedPatches(double seconds)
    {
        return static_cast<int>((seconds - PatchSeconds) / PatchHopSeconds) + 1;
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

    static void expectError(const GenreResult& result, const QString& error)
    {
        EXPECT_EQ(result.status, GenreResult::Status::Error);
        EXPECT_EQ(result.errorString.toStdString(), error.toStdString());
        EXPECT_TRUE(result.suggestions[Field::Genre].isEmpty());
    }

    QTemporaryDir m_dir{QDir{QString::fromLatin1(GENRETAGGER_TEST_BINARY_DIR)}.filePath(u"tmp-XXXXXX"_s)};
    std::shared_ptr<FakeClassifier> m_classifier{std::make_shared<FakeClassifier>()};
};

TEST_F(WorkerTest, SuggestsAllFields)
{
    const auto result = analyse(makeTrack(write(u"a.fbraw"_s, noise(Rate, 10.0)), 10000));
    ASSERT_EQ(result.status, GenreResult::Status::Analysed) << result.errorString.toStdString();
    EXPECT_TRUE(result.writable);
    const auto shown = [&result](Field field) { return changeOf(result, field, {}).shown; };
    EXPECT_EQ(shown(Field::Genre), (QStringList{u"Deep House"_s, u"House"_s}));
    EXPECT_EQ(shown(Field::Style), (QStringList{u"Deep House"_s, u"House"_s, u"Prog Rock"_s}));
    EXPECT_EQ(shown(Field::Mood), (QStringList{u"Happy"_s, u"Party"_s}));
    EXPECT_EQ(result.suggestions[Field::Mood].size(), 5) << "all are offered";
}

TEST_F(WorkerTest, LeavesOutWhatIsSwitchedOffOrCannotBeStored)
{
    const Track track = makeTrack(write(u"a.fbraw"_s, noise(Rate, 5.0)), 5000);
    const auto result = analyse(track, {.fields = {true, false, false}});
    EXPECT_FALSE(result.suggestions[Field::Genre].isEmpty());
    EXPECT_TRUE(result.suggestions[Field::Style].isEmpty());
    EXPECT_TRUE(result.suggestions[Field::Mood].isEmpty());

    EXPECT_FALSE(canStore(Track{u"/music/a.wma"_s}, Field::Style));
    EXPECT_TRUE(canStore(Track{u"/music/a.wma"_s}, Field::Mood));
    EXPECT_TRUE(canStore(Track{u"/music/a.mp3"_s}, Field::Style));
}

TEST_F(WorkerTest, MinimumScoresDecideWhatIsClear)
{
    const Track track  = makeTrack(write(u"a.fbraw"_s, noise(Rate, 5.0)), 5000);
    const auto clearOf = [&](float minimum) {
        const auto result = analyse(track, {.styleMinimum = minimum});
        return std::ranges::count_if(result.suggestions[Field::Style], &ScoredName::clear);
    };
    m_classifier->styles[styleOutput("Trance")] = 0.12F;
    m_classifier->styles[styleOutput("Dub")]    = 0.07F;
    EXPECT_EQ(clearOf(StyleMinimum), 4);
    EXPECT_EQ(clearOf(0.13F), 3);
    EXPECT_EQ(clearOf(0.07F), 5) << "reaching it is enough";

    MoodMinimums moods = defaultMoodMinimums();
    moods.fill(0.99F);
    const auto result = analyse(track, {.moodMinimums = moods});
    EXPECT_TRUE(std::ranges::none_of(result.suggestions[Field::Mood], &ScoredName::clear));
}

TEST_F(WorkerTest, BroaderGenresLeaveTheStyleAlone)
{
    const Track track = makeTrack(write(u"a.fbraw"_s, noise(Rate, 5.0)), 5000);
    const auto result = analyse(track, {.broaderGenres = true});
    EXPECT_EQ(changeOf(result, Field::Genre, {}).shown, (QStringList{u"House"_s, u"Rock"_s}));
    EXPECT_EQ(changeOf(result, Field::Style, {}).shown, (QStringList{u"Deep House"_s, u"House"_s, u"Prog Rock"_s}));
}

TEST_F(WorkerTest, LongTracksAreAnalysedInBatches)
{
    constexpr double Seconds = 150.0;
    const Track track        = makeTrack(write(u"long.fbraw"_s, noise(22050, Seconds), 22050), 150000);
    EXPECT_NEAR(patchesOf(track), expectedPatches(Seconds), 1);
    EXPECT_EQ(m_classifier->calls, 3);
}

TEST_F(WorkerTest, SkipsTracksWithNothingToFillIn)
{
    Track track = makeTrack(write(u"a.fbraw"_s, noise(Rate, 5.0)), 5000);
    track.setGenres({u"Rock"_s});
    EXPECT_EQ(analyse(track, {.existingTags = ExistingTags::SkipWithGenre}).status, GenreResult::Status::Skipped);
    EXPECT_EQ(m_classifier->calls, 0);
    EXPECT_EQ(analyse(track).status, GenreResult::Status::Analysed);
    EXPECT_EQ(analyse(track, {.fields = {true, false, false}}).status, GenreResult::Status::Skipped);

    track.replaceExtraTag(u"STYLE"_s, u"Rock"_s);
    track.replaceExtraTag(u"MOOD"_s, u"Happy"_s);
    const auto skipped = analyse(track);
    EXPECT_EQ(skipped.status, GenreResult::Status::Skipped);
    EXPECT_EQ(skipped.stored, (PerField<QStringList>{{u"Rock"_s}, {u"Rock"_s}, {u"Happy"_s}}));
    EXPECT_EQ(analyse(track, {.overwrite = {false, true, false}}).status, GenreResult::Status::Analysed);
    EXPECT_EQ(analyse(track, {.fields = {true, false, true}, .overwrite = {false, true, false}}).status,
              GenreResult::Status::Skipped)
        << "style is switched off";
}

TEST_F(WorkerTest, SegmentsAreAnalysedWithinTheirBoundsForViewingOnly)
{
    for(const QString& extension : {u"fbraw"_s, u"fbrawns"_s}) { // with and without seeking
        const QString file = write(u"image."_s + extension, noise(Rate, 40.0));
        Track cue          = cueTrack(file, 10, 20);
        cue.setGenres({u"Rock"_s});
        const auto result = analyse(cue);
        EXPECT_FALSE(result.writable);
        EXPECT_TRUE(result.stored[Field::Genre].isEmpty()) << "belongs to the whole file";
        EXPECT_NEAR(patchesOf(cue), expectedPatches(10.0), 1);
        EXPECT_NEAR(patchesOf(cueTrack(file, 25, {})), expectedPatches(15.0), 1);
    }
    Track chapter = makeTrack(path(u"image.fbraw"_s), 8000);
    chapter.setIsChapter(true);
    chapter.setOffset(5000);
    EXPECT_NEAR(patchesOf(chapter), expectedPatches(8.0), 1);
}

TEST_F(WorkerTest, WmaFilesEndWithAnErrorInFooyin)
{
    const auto result = analyse(makeTrack(write(u"a.wma"_s, noise(Rate, 5.0)), 5000));
    EXPECT_EQ(result.status, GenreResult::Status::Analysed) << result.errorString.toStdString();
    EXPECT_FALSE(result.suggestions[Field::Genre].isEmpty());
    EXPECT_FALSE(result.usable[Field::Style]);
}

TEST_F(WorkerTest, ReportsErrors)
{
    auto remote = analyse(Track{u"http://example.invalid/stream.mp3"_s});
    expectError(remote, u"Remote streams cannot be analyzed"_s);
    EXPECT_FALSE(remote.writable);
    expectError(analyse(Track{path(u"unknown.xyz"_s)}), u"No decoder available"_s);

    const auto samples = noise(Rate, 10.0);
    expectError(analyse(makeTrack(write(u"broken.fberr"_s, samples), 10000)), u"Simulated decoder failure"_s);
    expectError(analyse(cueTrack(write(u"image.fbraw"_s, samples), 5, 20)),
                u"Decoder ended before the track segment was complete"_s);

    const QString tooShort = u"Too short to analyse (less than 2 s)"_s;
    expectError(analyse(makeTrack(write(u"short.fbraw"_s, noise(Rate, 1.5)), 1500)), tooShort);
    expectError(analyse(makeTrack(write(u"empty.fbraw"_s, {}), 0)), tooShort);
    expectError(analyse(makeTrack(write(u"silent.fbraw"_s, noise(Rate, 10.0, 0.0F)), 10000)),
                u"The audio is silent"_s);

    const Track good = makeTrack(write(u"good.fbraw"_s, samples), 10000);
    m_classifier->styles[0] = std::numeric_limits<float>::quiet_NaN();
    expectError(analyse(good), u"The model gave invalid scores"_s);
    m_classifier->fail = true;
    expectError(analyse(good), u"The analysis failed: Simulated model failure"_s);
}

TEST_F(WorkerTest, CancellingAbortsABlockedDecoder)
{
    const Track track = makeTrack(write(u"slow.block"_s, noise(Rate, 2.0)), 2000);
    const GenreTaggerWorker worker{makeTestLoader(), m_classifier};
    CancellationToken token;
    RawTestDecoder::blockedReads = 0;
    auto result = std::async(std::launch::async, [&] { return worker.analyse(track, {}, token); });
    ASSERT_TRUE(QTest::qWaitFor([] { return RawTestDecoder::blockedReads > 0; }, 10000));
    token.cancel();
    ASSERT_EQ(result.wait_for(std::chrono::seconds{10}), std::future_status::ready);
    expectError(result.get(), u"Cancelled"_s);
}

TEST_F(WorkerTest, AScanReportsEveryTrackAndDecodesTwoAtOnce)
{
    TrackList tracks;
    for(int i{0}; i < 12; ++i) {
        tracks.push_back(makeTrack(write(u"%1.fbraw"_s.arg(i), noise(Rate, 3.0)), 3000));
    }
    int results{0};
    GenreTaggerScanner scanner{makeWritableTestLoader(), m_classifier, {}};
    QObject::connect(&scanner, &GenreTaggerScanner::trackScanned, &scanner, [&results](const GenreResult& result) {
        results += result.status == GenreResult::Status::Analysed ? 1 : 0;
    });
    QSignalSpy finished{&scanner, &GenreTaggerScanner::scanFinished};
    scanner.scanTracks(tracks, {});
    EXPECT_TRUE(finished.wait(30000));
    EXPECT_EQ(results, 12);

    TrackList blocked;
    for(int i{0}; i < 5; ++i) {
        blocked.push_back(makeTrack(write(u"%1.block"_s.arg(i), noise(Rate, 3.0)), 3000));
    }
    const int before = RawTestDecoder::instances;
    {
        const auto lock = std::make_shared<int>(0);
        GenreTaggerScanner second{makeTestLoader(), m_classifier, lock};
        EXPECT_EQ(lock.use_count(), 2);
        second.scanTracks(blocked, {});
        EXPECT_TRUE(QTest::qWaitFor([&] { return RawTestDecoder::instances - before == 2; }, 10000));
        QTest::qWait(50);
        EXPECT_EQ(RawTestDecoder::instances - before, 2);
    }
    EXPECT_EQ(RawTestDecoder::instances, before) << "destroying the scanner stops the scan";
}

} // namespace
} // namespace Fooyin::GenreTagger::TestSupport
