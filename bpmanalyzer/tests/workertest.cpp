/*
 * Fooyin BPM Analyzer Plugin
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

// Worker, scanner and settings tests (first written in a code review).

#include "signalgen.h"
#include "testdecoder.h"

#include "bpmanalyzercancellation.h"
#include "bpmanalyzerdefs.h"
#include "bpmanalyzerplugin_settings.h"
#include "bpmanalyzerresults.h"
#include "bpmanalyzerscanner.h"
#include "bpmanalyzerworker.h"

#include <core/constants.h>
#include <core/coresettings.h>

#include <QAbstractItemModel>
#include <QComboBox>
#include <QDir>
#include <QPushButton>
#include <QTableView>
#include <QTest>

#include <gtest/gtest.h>

#include <cmath>

using namespace Qt::StringLiterals;

namespace Fooyin::BpmAnalyzer::TestSupport {
namespace {

std::shared_ptr<AudioLoader> makeLoader()
{
    return makeWritableTestLoader();
}

QString dataPath(const QString& name)
{
    const QString dir = QString::fromLatin1(BPMANALYZER_TEST_BINARY_DIR) + u"/data"_s;
    QDir{}.mkpath(dir);
    return dir + u'/' + name;
}

bool writeMono(const QString& path, int sampleRate, const std::vector<float>& samples)
{
    const auto pcm = toS16(samples);
    return writeRawFile<int16_t>(path, sampleRate, 1, SampleFormat::S16, pcm);
}

void storeSettings(int precision, int sampleLength = 60, int threads = 1)
{
    FySettings settings;
    settings.setValue(QLatin1String{SettingBpmPrecision}, precision);
    settings.setValue(QLatin1String{SettingAnalysisSampleLength}, sampleLength);
    settings.setValue(QLatin1String{SettingSkipExisting}, false);
    settings.setValue(QLatin1String{SettingConcurrencyAuto}, false);
    settings.setValue(QLatin1String{SettingConcurrencyCount}, threads);
    // These tests were written for SoundTouch's behaviour (and are fast with it).
    settings.setValue(QLatin1String{SettingAlgorithm}, static_cast<int>(BpmAlgorithm::SoundTouch));
    settings.sync();
}

BpmResult analyse(const std::shared_ptr<AudioLoader>& loader, const Track& track)
{
    BpmAnalyzerWorker worker{loader};
    CancellationToken token;
    return worker.computeBpm(track, token);
}

// ---------------------------------------------------------------------------
// CUE sectors are 1/75 s at any rate. At 96 kHz the plugin converts them with
// a fixed 588 frames/sector (44.1 kHz only), so it analyses the wrong region.
// ---------------------------------------------------------------------------
TEST(BpmReview, CueBoundsUseDecodedSampleRate)
{
    constexpr int Rate = 96000;
    storeSettings(0);

    // 0-60 s: 150 BPM (previous CUE track). 60-90 s: 100 BPM (this CUE track).
    std::vector<float> samples;
    appendClicks(samples, Rate, 60.0, 150.0);
    appendClicks(samples, Rate, 30.0, 100.0);

    for(const QString& ext : {u"fbraw"_s, u"fbrawns"_s}) {
        const QString path = dataPath(u"cue96k."_s + ext);
        ASSERT_TRUE(writeMono(path, Rate, samples));

        Track track = makeTrack(path, 30000);
        track.setCuePath(dataPath(u"cue96k.cue"_s));
        track.setOffset(60000);
        track.setExtraProperty(QString::fromLatin1(Constants::CueIndex01Sector), u"4500"_s); // 60 s
        track.setExtraProperty(QString::fromLatin1(Constants::CueEndSector), u"6750"_s);     // 90 s

        const BpmResult result = analyse(makeLoader(), track);
        ASSERT_NE(result.status, BpmResult::Status::Error) << ext.toStdString() << ": " << result.errorString.toStdString();
        EXPECT_NEAR(result.analyzedBpm.toDouble(), 100.0, 3.0) << ext.toStdString();
    }
}

// Positive control for the test above: the 100 BPM part on its own.
TEST(BpmReview, ControlHundredBpmDetected)
{
    constexpr int Rate = 96000;
    storeSettings(0);

    std::vector<float> samples;
    appendClicks(samples, Rate, 30.0, 100.0);
    const QString path = dataPath(u"control96k.fbraw"_s);
    ASSERT_TRUE(writeMono(path, Rate, samples));

    const BpmResult result = analyse(makeLoader(), makeTrack(path, 30000));
    ASSERT_NE(result.status, BpmResult::Status::Error) << result.errorString.toStdString();
    EXPECT_NEAR(result.analyzedBpm.toDouble(), 100.0, 3.0);
}

// ---------------------------------------------------------------------------
// A chapter whose millisecond duration rounds up past the last decoded frame
// (fooyin: "Segment boundaries can round up by less than one ms") is reported
// as an error instead of being analysed.
// ---------------------------------------------------------------------------
TEST(BpmReview, ChapterDurationRoundedUpIsAnalysed)
{
    constexpr int Rate = 44100;
    storeSettings(0);

    std::vector<float> samples;
    appendClicks(samples, Rate, 20.0, 120.0);
    samples.resize(samples.size() - 10); // 20 s minus 10 frames (0.23 ms)
    const QString path = dataPath(u"chapter.fbraw"_s);
    ASSERT_TRUE(writeMono(path, Rate, samples));

    // Control: rounded down, the same audio analyses fine.
    Track control = makeTrack(path, 19999);
    control.setIsChapter(true);
    const BpmResult controlResult = analyse(makeLoader(), control);
    ASSERT_NE(controlResult.status, BpmResult::Status::Error) << controlResult.errorString.toStdString();

    Track chapter = makeTrack(path, 20000);
    chapter.setIsChapter(true);
    const BpmResult result = analyse(makeLoader(), chapter);
    EXPECT_NE(result.status, BpmResult::Status::Error) << result.errorString.toStdString();
    EXPECT_EQ(result.analyzedBpm, controlResult.analyzedBpm);
}

// ---------------------------------------------------------------------------
// BPMDetect's constructor throws std::runtime_error below 8000 Hz. The worker
// does not catch it, so it escapes computeBpm() into QtConcurrent, and later
// out of ~BpmAnalyzerScanner's waitForFinished() (std::terminate).
// ---------------------------------------------------------------------------
TEST(BpmReview, LowSampleRateDoesNotThrow)
{
    constexpr int Rate = 7000;
    storeSettings(0);

    std::vector<float> samples;
    appendClicks(samples, Rate, 10.0, 120.0);
    const QString path = dataPath(u"low7000.fbraw"_s);
    ASSERT_TRUE(writeMono(path, Rate, samples));

    BpmResult result;
    EXPECT_NO_THROW(result = analyse(makeLoader(), makeTrack(path, 10000)));
}

// The same exception through the real scanner: QtConcurrent stores it, and
// ~BpmAnalyzerScanner's waitForFinished() rethrows it from a destructor.
TEST(BpmReview, LowSampleRateScanDoesNotTerminate)
{
    constexpr int Rate = 7000;
    storeSettings(0, 60, 1);

    std::vector<float> samples;
    appendClicks(samples, Rate, 10.0, 120.0);
    const QString path = dataPath(u"low7000scan.fbraw"_s);
    ASSERT_TRUE(writeMono(path, Rate, samples));

    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
        {
            bool finished{false};
            auto* scanner = new BpmAnalyzerScanner(makeLoader());
            QObject::connect(scanner, &BpmAnalyzerScanner::scanFinished, [&finished] { finished = true; });
            scanner->scanTracks(TrackList{makeTrack(path, 10000)});
            QTRY_VERIFY_WITH_TIMEOUT(finished, 10000);
            delete scanner;
            std::exit(0);
        },
        ::testing::ExitedWithCode(0), "");
}

// ---------------------------------------------------------------------------
// An out-of-range stored precision falls back to the default the settings
// dialog shows (integer).
// ---------------------------------------------------------------------------
TEST(BpmReview, InvalidStoredPrecisionFallsBackToInteger)
{
    storeSettings(7);
    EXPECT_EQ(BpmAnalyzerSettings::load().bpmPrecision, DefaultBpmPrecision);
    storeSettings(2);
    EXPECT_EQ(BpmAnalyzerSettings::load().bpmPrecision, 2);
}

// The aggregation of SoundTouch's beat list is gone (its weak spurious beats
// made every method report 135-185 BPM); the settings no longer offer it.
TEST(BpmReview, SettingsOfferNoAggregationMethod)
{
    const BpmAnalyzerSettingsDialog dialog;
    for(const auto* combo : dialog.findChildren<QComboBox*>()) {
        for(int i{0}; i < combo->count(); ++i) {
            EXPECT_FALSE(combo->itemText(i).contains(u"Weighted Average"_s)) << combo->itemText(i).toStdString();
        }
    }
}

// ---------------------------------------------------------------------------
// SoundTouch's beat list (getBeats()) includes very weak spurious detections
// between real beats, so intervals between consecutive beats measure that
// spacing: aggregating them reported about 141 BPM for a 50 BPM metronome.
// getBpm() is right, and is what the plugin reports now.
// ---------------------------------------------------------------------------
TEST(BpmReview, MetronomeTempoIsDetected)
{
    constexpr int Rate = 44100;
    storeSettings(2);

    for(const double bpm : {50.0, 90.0, 128.0}) {
        std::vector<float> samples;
        appendClicks(samples, Rate, 40.0, bpm);
        const QString path = dataPath(u"metronome%1.fbraw"_s.arg(static_cast<int>(bpm)));
        ASSERT_TRUE(writeMono(path, Rate, samples));

        const BpmResult result = analyse(makeLoader(), makeTrack(path, 40000));
        ASSERT_NE(result.status, BpmResult::Status::Error) << result.errorString.toStdString();
        EXPECT_NEAR(result.analyzedBpm.toDouble(), bpm, 2.0) << "true " << bpm << " BPM";
    }
}

// Without a tempo SoundTouch's getBpm() returns 0: report that instead of a
// value made up from the spurious beats.
TEST(BpmReview, NoTempoIsAnError)
{
    constexpr int Rate = 44100;
    storeSettings(0);

    std::vector<float> samples(static_cast<size_t>(Rate) * 20, 0.0F);
    const QString path = dataPath(u"silence.fbraw"_s);
    ASSERT_TRUE(writeMono(path, Rate, samples));

    const BpmResult result = analyse(makeLoader(), makeTrack(path, 20000));
    EXPECT_EQ(result.status, BpmResult::Status::Error);
    EXPECT_TRUE(result.analyzedBpm.isEmpty());
}

TEST(BpmReview, AnalysisStopsAtTheConfiguredSampleLength)
{
    constexpr int Rate = 8000;
    storeSettings(0, 1);

    std::vector<float> samples(Rate, 0.0F);
    appendClicks(samples, Rate, 8.0, 180.0);
    const QString path = dataPath(u"analysis-length.fbraw"_s);
    ASSERT_TRUE(writeMono(path, Rate, samples));

    const auto result = analyse(makeLoader(), makeTrack(path, 9000));
    EXPECT_EQ(result.status, BpmResult::Status::Error);
    EXPECT_TRUE(result.analyzedBpm.isEmpty());
}

// ---------------------------------------------------------------------------
// startScan() disables Save, but selecting a row mid-scan runs updateButtons(),
// which re-enables Save (and Double/Halve) while the scan is still running.
// ---------------------------------------------------------------------------
TEST(BpmReview, SaveStaysDisabledWhileScanning)
{
    constexpr int Rate = 44100;
    storeSettings(0, 60, 1);

    std::vector<float> samples;
    appendClicks(samples, Rate, 20.0, 120.0);
    const QString quick = dataPath(u"quick.fbraw"_s);
    ASSERT_TRUE(writeMono(quick, Rate, samples));
    const QString blocking = dataPath(u"slow.bpmblock"_s);
    ASSERT_TRUE(writeMono(blocking, Rate, samples));

    RawTestDecoder::blockedReads = 0;
    auto* dialog = new BpmAnalyzerResults(nullptr, makeLoader(),
                                          TrackList{makeTrack(quick, 20000), makeTrack(blocking, 20000)});
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();

    QPushButton* analyze{nullptr};
    QPushButton* save{nullptr};
    for(auto* button : dialog->findChildren<QPushButton*>()) {
        if(button->text() == u"&Analyze"_s)
            analyze = button;
        if(button->text() == u"&Save BPM to Tags"_s)
            save = button;
    }
    ASSERT_TRUE(analyze && save);

    analyze->click();
    auto* view = dialog->findChild<QTableView*>();
    ASSERT_TRUE(view);
    QTRY_COMPARE_WITH_TIMEOUT(view->model()->rowCount(), 1, 30000);
    QTRY_VERIFY_WITH_TIMEOUT(RawTestDecoder::blockedReads > 0, 10000);
    ASSERT_NE(view->model()->index(0, 1).data().toString(), QString{}); // quick track produced a BPM

    EXPECT_FALSE(save->isEnabled()); // still disabled right after startScan()
    view->selectRow(0);
    EXPECT_FALSE(save->isEnabled()) << "Save enabled while the scan is still running";

    dialog->close();
    QTest::qWait(50);
}

// ---------------------------------------------------------------------------
// Chapters share one container: isMetadataEditable() only rejects CUE tracks,
// so a writable container made every chapter savable, and each save would
// write its own BPM (and its title and track number) into the one file.
// ---------------------------------------------------------------------------
TEST(BpmReview, ChapterSegmentsAreNotWritable)
{
    constexpr int Rate = 44100;
    storeSettings(0);

    std::vector<float> samples;
    appendClicks(samples, Rate, 20.0, 120.0);
    const QString path = dataPath(u"book.fbraw"_s);
    ASSERT_TRUE(writeMono(path, Rate, samples));

    const BpmResult whole = analyse(makeLoader(), makeTrack(path, 20000));
    ASSERT_NE(whole.status, BpmResult::Status::Error) << whole.errorString.toStdString();
    EXPECT_TRUE(whole.writable);

    Track chapter = makeTrack(path, 10000);
    chapter.setIsChapter(true);
    const BpmResult result = analyse(makeLoader(), chapter);
    ASSERT_NE(result.status, BpmResult::Status::Error) << result.errorString.toStdString();
    EXPECT_FALSE(result.writable);
}

// ---------------------------------------------------------------------------
// Worker error and skip paths.
// ---------------------------------------------------------------------------
TEST(WorkerPaths, RemoteStreamsAreRejected)
{
    storeSettings(0);
    const BpmResult result = analyse(makeLoader(), Track{u"http://example.invalid/stream.mp3"_s});
    EXPECT_EQ(result.status, BpmResult::Status::Error);
    EXPECT_EQ(result.errorString, u"Remote streams cannot be analyzed"_s);
}

TEST(WorkerPaths, MissingDecoderIsAnError)
{
    storeSettings(0);
    const QString path = dataPath(u"unknown.xyz"_s);
    QFile file{path};
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("not audio");
    file.close();
    const BpmResult result = analyse(makeLoader(), makeTrack(path, 1000));
    EXPECT_EQ(result.status, BpmResult::Status::Error);
    EXPECT_EQ(result.errorString, u"No decoder available"_s);
}

TEST(WorkerPaths, SkipExistingLeavesTaggedTracksAlone)
{
    storeSettings(0);
    FySettings{}.setValue(QLatin1String{SettingSkipExisting}, true);

    std::vector<float> samples;
    appendClicks(samples, 44100, 10.0, 120.0);
    const QString path = dataPath(u"tagged.fbraw"_s);
    ASSERT_TRUE(writeMono(path, 44100, samples));

    Track tagged = makeTrack(path, 10000);
    tagged.replaceExtraTag(QLatin1String{BpmTagField}, u"99"_s);
    const BpmResult skipped = analyse(makeLoader(), tagged);
    EXPECT_EQ(skipped.status, BpmResult::Status::Skipped);
    EXPECT_EQ(skipped.storedBpm, u"99"_s);
    EXPECT_TRUE(skipped.analyzedBpm.isEmpty());

    // An untagged track is still analysed.
    const BpmResult analysed = analyse(makeLoader(), makeTrack(path, 10000));
    EXPECT_EQ(analysed.status, BpmResult::Status::New) << analysed.errorString.toStdString();
    EXPECT_EQ(analysed.analyzedBpm, u"120"_s);
}

TEST(WorkerPaths, InvertedCueBoundsAreAnError)
{
    storeSettings(0);
    std::vector<float> samples;
    appendClicks(samples, 44100, 10.0, 120.0);
    const QString path = dataPath(u"badcue.fbraw"_s);
    ASSERT_TRUE(writeMono(path, 44100, samples));

    Track track = makeTrack(path, 1000);
    track.setCuePath(dataPath(u"badcue.cue"_s));
    track.setExtraProperty(QString::fromLatin1(Constants::CueIndex01Sector), u"300"_s);
    track.setExtraProperty(QString::fromLatin1(Constants::CueEndSector), u"300"_s);
    const BpmResult result = analyse(makeLoader(), track);
    EXPECT_EQ(result.status, BpmResult::Status::Error);
    EXPECT_EQ(result.errorString, u"Invalid CUE track boundaries"_s);
}

TEST(WorkerPaths, CueTrackPastTheEndOfTheFileIsAnError)
{
    storeSettings(0);
    std::vector<float> samples;
    appendClicks(samples, 44100, 10.0, 120.0);
    for(const QString& ext : {u"fbraw"_s, u"fbrawns"_s}) {
        const QString path = dataPath(u"shortimage."_s + ext);
        ASSERT_TRUE(writeMono(path, 44100, samples));
        Track track = makeTrack(path, 10000);
        track.setCuePath(dataPath(u"shortimage.cue"_s));
        track.setExtraProperty(QString::fromLatin1(Constants::CueIndex01Sector), u"1500"_s); // 20 s
        track.setExtraProperty(QString::fromLatin1(Constants::CueEndSector), u"2250"_s);     // 30 s
        const BpmResult result = analyse(makeLoader(), track);
        EXPECT_EQ(result.status, BpmResult::Status::Error) << ext.toStdString();
        EXPECT_EQ(result.errorString, u"Decoder ended before the track segment was complete"_s) << ext.toStdString();
    }
}

TEST(WorkerPaths, ChapterInAnUnseekableFileIsAnError)
{
    storeSettings(0);
    std::vector<float> samples;
    appendClicks(samples, 44100, 20.0, 120.0);
    const QString path = dataPath(u"book.fbrawns"_s);
    ASSERT_TRUE(writeMono(path, 44100, samples));
    Track chapter = makeTrack(path, 10000);
    chapter.setIsChapter(true);
    chapter.setOffset(10000);
    const BpmResult result = analyse(makeLoader(), chapter);
    EXPECT_EQ(result.status, BpmResult::Status::Error);
    EXPECT_EQ(result.errorString, u"Decoder cannot seek to the track segment"_s);
}

TEST(WorkerPaths, DecoderErrorsAreReported)
{
    storeSettings(0);
    std::vector<float> samples;
    appendClicks(samples, 44100, 20.0, 120.0);
    const QString path = dataPath(u"broken.fberr"_s);
    ASSERT_TRUE(writeMono(path, 44100, samples));
    const BpmResult result = analyse(makeLoader(), makeTrack(path, 20000));
    EXPECT_EQ(result.status, BpmResult::Status::Error);
    EXPECT_FALSE(result.errorString.isEmpty());
    EXPECT_TRUE(result.analyzedBpm.isEmpty());
}

TEST(WorkerPaths, CancelledAnalysisGivesNoBpm)
{
    storeSettings(0);
    std::vector<float> samples;
    appendClicks(samples, 44100, 10.0, 120.0);
    const QString path = dataPath(u"cancel.fbraw"_s);
    ASSERT_TRUE(writeMono(path, 44100, samples));
    BpmAnalyzerWorker worker{makeLoader()};
    CancellationToken token;
    token.cancel();
    const BpmResult result = worker.computeBpm(makeTrack(path, 10000), token);
    EXPECT_EQ(result.status, BpmResult::Status::Error);
    EXPECT_EQ(result.errorString, u"Cancelled"_s);
}

} // namespace
} // namespace Fooyin::BpmAnalyzer::TestSupport
