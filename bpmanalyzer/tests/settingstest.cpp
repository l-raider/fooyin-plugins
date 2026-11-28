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

// The tempo detection algorithm setting: storage, dialog, results and CSV.

#include "signalgen.h"
#include "synth.h"
#include "testdecoder.h"

#include "bpmanalyzercancellation.h"
#include "bpmanalyzercsv.h"
#include "bpmanalyzerdefs.h"
#include "bpmanalyzerplugin_settings.h"
#include "bpmanalyzerresultsmodel.h"
#include "bpmanalyzerworker.h"

#include <core/coresettings.h>

#include <QComboBox>
#include <QDir>
#include <QLabel>

#include <gtest/gtest.h>

using namespace Qt::StringLiterals;

namespace Fooyin::BpmAnalyzer::TestSupport {
namespace {

void storeAlgorithm(const QVariant& value)
{
    FySettings settings;
    settings.setValue(QLatin1String{SettingAlgorithm}, value);
    settings.sync();
}

QComboBox* algorithmCombo(const QDialog& dialog)
{
    return dialog.findChild<QComboBox*>(u"algorithm"_s);
}

TEST(AlgorithmSetting, RoundTrips)
{
    for(const BpmAlgorithm algorithm : availableAlgorithms()) {
        BpmAnalyzerSettings settings = BpmAnalyzerSettings::load();
        settings.algorithm           = algorithm;
        settings.save();
        EXPECT_EQ(BpmAnalyzerSettings::load().algorithm, algorithm);
    }
}

TEST(AlgorithmSetting, UnknownStoredValuesFallBackToTheDefault)
{
    for(const QVariant& value : {QVariant{-1}, QVariant{99}, QVariant{u"BeatThis"_s}}) {
        storeAlgorithm(value);
        EXPECT_EQ(BpmAnalyzerSettings::load().algorithm, DefaultAlgorithm) << value.toString().toStdString();
    }
    FySettings{}.remove(QLatin1String{SettingAlgorithm});
    EXPECT_EQ(BpmAnalyzerSettings::load().algorithm, DefaultAlgorithm);
}

TEST(AlgorithmSetting, DefaultIsBeatThis)
{
    // The most accurate in the measurement (README, "How the tempo is found").
    EXPECT_EQ(DefaultAlgorithm, BpmAlgorithm::BeatThis);
    EXPECT_EQ(BpmAnalyzerSettings{}.algorithm, DefaultAlgorithm);
}

TEST(AlgorithmSetting, EveryAlgorithmHasADistinctName)
{
    QStringList names;
    for(const BpmAlgorithm algorithm : availableAlgorithms()) {
        names.append(algorithmName(algorithm));
    }
    EXPECT_FALSE(names.contains(QString{}));
    EXPECT_EQ(names.size(), static_cast<qsizetype>(QSet<QString>{names.cbegin(), names.cend()}.size()));
    EXPECT_EQ(algorithmName(BpmAlgorithm::SoundTouch), u"SoundTouch"_s);
}

TEST(AlgorithmSetting, DialogOffersEveryAlgorithmAndSavesTheChoice)
{
    for(const BpmAlgorithm algorithm : availableAlgorithms()) {
        storeAlgorithm(static_cast<int>(DefaultAlgorithm));
        BpmAnalyzerSettingsDialog dialog;
        auto* combo = algorithmCombo(dialog);
        ASSERT_NE(combo, nullptr);
        EXPECT_EQ(combo->count(), static_cast<int>(availableAlgorithms().size()));
        EXPECT_EQ(combo->currentData().toInt(), static_cast<int>(DefaultAlgorithm));

        const int index = combo->findData(static_cast<int>(algorithm));
        ASSERT_GE(index, 0);
        combo->setCurrentIndex(index);
        dialog.accept();
        EXPECT_EQ(BpmAnalyzerSettings::load().algorithm, algorithm);

        // Reopened, the dialog shows the stored choice.
        const BpmAnalyzerSettingsDialog reopened;
        EXPECT_EQ(algorithmCombo(reopened)->currentData().toInt(), static_cast<int>(algorithm));
    }
}

TEST(AlgorithmSetting, DialogExplainsTheSelectedAlgorithm)
{
    BpmAnalyzerSettingsDialog dialog;
    auto* combo = algorithmCombo(dialog);
    auto* hint  = dialog.findChild<QLabel*>(u"algorithmHint"_s);
    ASSERT_TRUE(combo && hint);
    QStringList hints;
    for(int i{0}; i < combo->count(); ++i) {
        combo->setCurrentIndex(i);
        EXPECT_FALSE(hint->text().isEmpty());
        hints.append(hint->text());
    }
    EXPECT_EQ(hints.size(), static_cast<qsizetype>(QSet<QString>{hints.cbegin(), hints.cend()}.size()));
}

TEST(AlgorithmSetting, ResultsRecordTheAlgorithm)
{
    constexpr int Rate = 44100;
    const QString dir  = QString::fromLatin1(BPMANALYZER_TEST_BINARY_DIR) + u"/data"_s;
    QDir{}.mkpath(dir);
    const QString path = dir + u"/algorithm.fbraw"_s;
    const auto pcm     = toS16(clicks(Rate, 20.0, 120.0));
    ASSERT_TRUE(writeRawFile<int16_t>(path, Rate, 1, SampleFormat::S16, pcm));

    for(const BpmAlgorithm algorithm : availableAlgorithms()) {
        storeAlgorithm(static_cast<int>(algorithm));
        BpmAnalyzerWorker worker{makeTestLoader()};
        CancellationToken token;
        const BpmResult result = worker.computeBpm(makeTrack(path, 20000), token);
        ASSERT_NE(result.status, BpmResult::Status::Error) << result.errorString.toStdString();
        ASSERT_TRUE(result.algorithm.has_value());
        EXPECT_EQ(*result.algorithm, algorithm);
    }
    storeAlgorithm(static_cast<int>(DefaultAlgorithm));
}

TEST(AlgorithmSetting, ReportedRangeCoversQuickstepAndSlowBallads)
{
    // Ballroom's quicksteps are annotated at 195-215 BPM.
    EXPECT_EQ(MinReportedBpm, 40.0);
    EXPECT_EQ(MaxReportedBpm, 220.0);

    constexpr int Rate = 44100;
    const QString dir  = QString::fromLatin1(BPMANALYZER_TEST_BINARY_DIR) + u"/data"_s;
    QDir{}.mkpath(dir);
    const QString path = dir + u"/quickstep.fbraw"_s;
    const auto pcm     = toS16(synthLoopFloat(Rate, 30LL * Rate, 20500));
    ASSERT_TRUE(writeRawFile<int16_t>(path, Rate, 1, SampleFormat::S16, pcm));
    storeAlgorithm(static_cast<int>(BpmAlgorithm::BeatThis));
    BpmAnalyzerWorker worker{makeTestLoader()};
    CancellationToken token;
    const BpmResult result = worker.computeBpm(makeTrack(path, 30000), token);
    ASSERT_NE(result.status, BpmResult::Status::Error) << result.errorString.toStdString();
    EXPECT_NEAR(result.analyzedBpm.toDouble(), 205.0, 2.0);
    storeAlgorithm(static_cast<int>(DefaultAlgorithm));
}

TEST(AlgorithmSetting, CsvAndTooltipNameTheAlgorithm)
{
    BpmResult found;
    found.track       = Track{u"/m/a.mp3"_s};
    found.analyzedBpm = u"128"_s;
    found.status      = BpmResult::Status::New;
    found.algorithm   = BpmAlgorithm::SoundTouch;

    BpmResult skipped;
    skipped.track     = Track{u"/m/b.mp3"_s};
    skipped.storedBpm = u"90"_s;
    skipped.status    = BpmResult::Status::Skipped;

    const QStringList lines = resultsToCsv({found, skipped}).split(u"\r\n"_s);
    ASSERT_EQ(lines.size(), 4);
    EXPECT_EQ(lines.at(0), u"Status,Path,BPM,Stored BPM,Algorithm,Error"_s);
    EXPECT_EQ(lines.at(1), u"New,/m/a.mp3,128,,SoundTouch,"_s);
    EXPECT_EQ(lines.at(2), u"Skipped,/m/b.mp3,,90,,"_s);

    const BpmAnalyzerResultsModel model{{found, skipped}};
    const QString tooltip = model.index(0, 0).data(Qt::ToolTipRole).toString();
    EXPECT_TRUE(tooltip.contains(u"SoundTouch"_s)) << tooltip.toStdString();
    EXPECT_FALSE(model.index(1, 0).data(Qt::ToolTipRole).toString().contains(u"SoundTouch"_s));
}

// Beat This! peaks at about 70 MB per analysis, so a scan with it is capped at
// MaxBeatThisThreads; the lighter detectors use the configured count.
TEST(AlgorithmSetting, BeatThisCapsTheThreadCount)
{
    BpmAnalyzerSettings settings;
    settings.concurrencyAuto  = false;
    settings.concurrencyCount = MaxBeatThisThreads + 16;

    settings.algorithm = BpmAlgorithm::BeatThis;
    EXPECT_EQ(settings.threadCount(), MaxBeatThisThreads);
    settings.concurrencyCount = 2;
    EXPECT_EQ(settings.threadCount(), 2);

    settings.concurrencyCount = MaxBeatThisThreads + 16;
    for(const auto algorithm : {BpmAlgorithm::SoundTouch, BpmAlgorithm::QueenMary}) {
        settings.algorithm = algorithm;
        EXPECT_EQ(settings.threadCount(), MaxBeatThisThreads + 16);
    }
}

} // namespace
} // namespace Fooyin::BpmAnalyzer::TestSupport
