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
#include <random>

using namespace Qt::StringLiterals;

namespace Fooyin::BpmAnalyzer::TestSupport {
namespace {

//! Reader that claims metadata writing, so results are writable.
class WritableTestReader : public AudioReader
{
public:
    [[nodiscard]] QStringList extensions() const override
    {
        return {u"fbraw"_s, u"fbrawns"_s, u"fberr"_s, u"bpmblock"_s};
    }
    [[nodiscard]] bool canReadCover() const override
    {
        return false;
    }
    [[nodiscard]] bool canWriteMetaData() const override
    {
        return true;
    }
    [[nodiscard]] bool readTrack(const AudioSource& /*source*/, Track& /*track*/) override
    {
        return true;
    }
};

std::shared_ptr<AudioLoader> makeLoader()
{
    auto loader = makeTestLoader();
    loader->addReader(u"WritableTestReader"_s, []() { return std::make_unique<WritableTestReader>(); });
    return loader;
}

QString dataPath(const QString& name)
{
    const QString dir = QString::fromLatin1(BPMANALYZER_TEST_BINARY_DIR) + u"/data"_s;
    QDir{}.mkpath(dir);
    return dir + u'/' + name;
}

//! Appends `seconds` of decaying noise-burst clicks at `bpm` (mono float).
void appendClicks(std::vector<float>& out, int sampleRate, double seconds, double bpm, double jitterSec = 0.0,
                  unsigned seed = 1)
{
    std::mt19937 rng{seed};
    std::uniform_real_distribution<float> noise{-1.0F, 1.0F};
    std::uniform_real_distribution<double> jitter{-jitterSec, jitterSec};

    const auto start  = out.size();
    const auto frames = static_cast<size_t>(seconds * sampleRate);
    out.resize(start + frames, 0.0F);

    const double period    = 60.0 / bpm;
    const auto clickFrames = static_cast<size_t>(0.03 * sampleRate);
    for(double t = 0.0; t < seconds; t += period) {
        const double when = std::max(0.0, t + (jitterSec > 0.0 ? jitter(rng) : 0.0));
        const auto at     = static_cast<size_t>(when * sampleRate);
        for(size_t i = 0; i < clickFrames && at + i < frames; ++i) {
            const float env = std::exp(-static_cast<float>(i) / (0.005F * static_cast<float>(sampleRate)));
            out[start + at + i] += 0.8F * env * noise(rng);
        }
    }
}

bool writeMono(const QString& path, int sampleRate, const std::vector<float>& samples)
{
    const auto pcm = toS16(samples);
    return writeRawFile<int16_t>(path, sampleRate, 1, SampleFormat::S16, pcm);
}

void storeSettings(int method, int precision, int sampleLength = 60, int threads = 1)
{
    FySettings settings;
    settings.setValue(QLatin1String{SettingAggregationMethod}, method);
    settings.setValue(QLatin1String{SettingBpmPrecision}, precision);
    settings.setValue(QLatin1String{SettingAnalysisSampleLength}, sampleLength);
    settings.setValue(QLatin1String{SettingSkipExisting}, false);
    settings.setValue(QLatin1String{SettingConcurrencyAuto}, false);
    settings.setValue(QLatin1String{SettingConcurrencyCount}, threads);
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
    storeSettings(0, 0);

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
    storeSettings(0, 0);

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
    storeSettings(0, 0);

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
    storeSettings(0, 0);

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
    storeSettings(0, 0, 60, 1);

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
// An out-of-range stored aggregation method is not clamped. The settings
// dialog shows "Weighted Average" for it, but the worker's switch falls
// through and reports the raw getBpm() value instead.
// ---------------------------------------------------------------------------
TEST(BpmReview, InvalidStoredAggregationMethodBehavesAsShownDefault)
{
    constexpr int Rate = 44100;

    std::vector<float> samples;
    appendClicks(samples, Rate, 40.0, 140.0, 0.012, 7);
    const QString path = dataPath(u"jitter.fbraw"_s);
    ASSERT_TRUE(writeMono(path, Rate, samples));
    const Track track = makeTrack(path, 40000);

    storeSettings(9, 2);
    {
        const BpmAnalyzerSettingsDialog dialog;
        const auto combos = dialog.findChildren<QComboBox*>();
        ASSERT_FALSE(combos.isEmpty());
        // The first combo is the aggregation method; it shows Weighted Average.
        EXPECT_EQ(combos.front()->currentData().toInt(), static_cast<int>(AggregationMethod::WeightedAverage));
    }
    EXPECT_GE(BpmAnalyzerSettings::load().aggregationMethod, 0);
    EXPECT_LE(BpmAnalyzerSettings::load().aggregationMethod, 3);
    const BpmResult invalid = analyse(makeLoader(), track);

    storeSettings(0, 2);
    const BpmResult weighted = analyse(makeLoader(), track);

    ASSERT_NE(weighted.status, BpmResult::Status::Error) << weighted.errorString.toStdString();
    EXPECT_EQ(invalid.analyzedBpm, weighted.analyzedBpm);
}

// ---------------------------------------------------------------------------
// buildCandidates() differences *every* consecutive pair from getBeats(),
// which (as SoundTouch documents) includes very weak spurious detections
// between real beats. On a plain metronome the inter-beat candidates then
// measure the spurious spacing, and every aggregation method reports a BPM
// far from the true tempo, although getBpm() itself is correct.
// ---------------------------------------------------------------------------
TEST(BpmReview, MetronomeTempoSurvivesAggregation)
{
    constexpr int Rate = 44100;

    for(const double bpm : {50.0, 90.0}) {
        std::vector<float> samples;
        appendClicks(samples, Rate, 40.0, bpm);
        const QString path = dataPath(u"metronome%1.fbraw"_s.arg(static_cast<int>(bpm)));
        ASSERT_TRUE(writeMono(path, Rate, samples));

        for(int method = 0; method <= 3; ++method) {
            storeSettings(method, 2);
            const BpmResult result = analyse(makeLoader(), makeTrack(path, 40000));
            ASSERT_NE(result.status, BpmResult::Status::Error) << result.errorString.toStdString();
            EXPECT_NEAR(result.analyzedBpm.toDouble(), bpm, 2.0) << "true " << bpm << " BPM, method " << method;
        }
    }
}

// ---------------------------------------------------------------------------
// startScan() disables Save, but selecting a row mid-scan runs updateButtons(),
// which re-enables Save (and Double/Halve) while the scan is still running.
// ---------------------------------------------------------------------------
TEST(BpmReview, SaveStaysDisabledWhileScanning)
{
    constexpr int Rate = 44100;
    storeSettings(0, 0, 60, 1);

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
    storeSettings(0, 0);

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

} // namespace
} // namespace Fooyin::BpmAnalyzer::TestSupport
