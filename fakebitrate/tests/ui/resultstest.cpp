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

#include "fakebitratedefs.h"
#include "signalgen.h"
#include "spectrogram/spectrogramcontroller.h"
#include "spectrogram/spectrogramviewer.h"
#include "spectrogram/spectrogramwidget.h"
#include "testdecoder.h"
#include "ui/csvexport.h"
#include "ui/resultsdialog.h"
#include "ui/resultsmodel.h"
#include "ui/settingsdialog.h"
#include "ui/tagwriter.h"

#include <gtest/gtest.h>

#include <QAbstractItemModelTester>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPromise>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {
namespace {

using namespace TestSupport;

TrackResult makeResult(const QString& path, LosslessVerdict verdict, int confidence = 80,
                       std::optional<double> cutoff = {}, bool writable = true)
{
    TrackResult result;
    result.track             = Track{path};
    result.status            = TrackResult::Status::Analysed;
    result.writable          = writable;
    result.formatDescription = u"FLAC 16/44.1"_s;
    result.analysis.verdict    = verdict;
    result.analysis.confidence = confidence;
    result.analysis.cutoffHz   = cutoff;
    if(cutoff) {
        result.analysis.wall           = WallFeatures{.cutoffHz = *cutoff, .contrastDb = 40.0, .floorDb = -130.0};
        result.analysis.sourceEstimate = "MP3 128k";
        result.analysis.reasons        = {{.kind = ReasonKind::WallFound, .a = *cutoff, .b = 40.0}};
    }
    return result;
}

//! A MetadataWriter that completes immediately (or reports failure/cancel).
struct FakeLibrary
{
    int calls{0};
    int failEvery{0};  // fail every n-th chunk (0 = never)
    bool cancelState{false};
    std::vector<TrackList> chunks;

    MetadataWriter writer()
    {
        return [this](Track track, const QString& field, const QString& value) {
            track.replaceExtraTag(field, value);
            const TrackList tracks{track};
            ++calls;
            chunks.push_back(tracks);
            QPromise<WriteResult> promise;
            promise.start();
            const bool fail = failEvery > 0 && calls % failEvery == 0;
            WriteResult result{.state     = cancelState ? WriteState::Cancelled : WriteState::Completed,
                               .succeeded = fail ? 0 : static_cast<int>(tracks.size()),
                               .failed    = fail ? static_cast<int>(tracks.size()) : 0};
            promise.addResult(result);
            promise.finish();
            return WriteRequest{.cancel = []() { }, .finished = promise.future()};
        };
    }
};

// ---- Model ----

TEST(ResultsModel, PassesModelTester)
{
    ResultsModel model;
    QAbstractItemModelTester tester{&model, QAbstractItemModelTester::FailureReportingMode::Fatal};
    model.appendResult(makeResult(u"/a.flac"_s, LosslessVerdict::Genuine));
    model.appendResult(makeResult(u"/b.flac"_s, LosslessVerdict::LikelyTranscode, 85, 16620.0));
    model.clear();
    EXPECT_EQ(model.rowCount(), 0);
}

TEST(ResultsModel, DisplayRoles)
{
    ResultsModel model;
    model.appendResult(makeResult(u"/music/b.flac"_s, LosslessVerdict::LikelyTranscode, 85, 16620.0));
    TrackResult fake = makeResult(u"/music/c.mp3"_s, LosslessVerdict::FakeBitrate, 90, 16620.0);
    fake.analysis.estimatedKbps = 128;
    model.appendResult(fake);
    TrackResult error;
    error.track  = Track{u"/music/d.flac"_s};
    error.status = TrackResult::Status::Error;
    error.error  = u"No decoder available"_s;
    model.appendResult(error);
    TrackResult upsampled = makeResult(u"/music/e.flac"_s, LosslessVerdict::Genuine);
    upsampled.analysis.hires         = HiResVerdict::Upsampled;
    upsampled.analysis.upsampledFrom = 44100;
    model.appendResult(upsampled);

    const auto cell = [&](int row, ResultsModel::Column column, int role = Qt::DisplayRole) {
        return model.index(row, std::to_underlying(column)).data(role);
    };

    EXPECT_EQ(cell(0, ResultsModel::Column::Verdict).toString(), u"Likely transcode"_s);
    EXPECT_FALSE(cell(0, ResultsModel::Column::Verdict, Qt::DecorationRole).value<QIcon>().isNull());
    EXPECT_TRUE(cell(0, ResultsModel::Column::Verdict, Qt::ForegroundRole).value<QColor>().isValid());
    EXPECT_TRUE(cell(0, ResultsModel::Column::Verdict, Qt::FontRole).value<QFont>().bold());
    EXPECT_TRUE(cell(0, ResultsModel::Column::Verdict, Qt::ToolTipRole).toString().contains(u"<li>"_s));
    EXPECT_EQ(cell(0, ResultsModel::Column::File).toString(), u"b.flac"_s);
    EXPECT_EQ(cell(0, ResultsModel::Column::Format).toString(), u"FLAC 16/44.1"_s);
    EXPECT_EQ(cell(0, ResultsModel::Column::Cutoff).toString(), u"16.62 kHz"_s);
    EXPECT_EQ(cell(0, ResultsModel::Column::Wall).toString(), u"40.0 dB"_s);
    EXPECT_EQ(cell(0, ResultsModel::Column::Source).toString(), u"MP3 128k"_s);
    EXPECT_EQ(cell(0, ResultsModel::Column::Confidence).toString(), u"85%"_s);
    EXPECT_EQ(cell(0, ResultsModel::Column::Confidence, ResultsModel::ConfidenceRole).toInt(), 85);
    EXPECT_TRUE(cell(0, ResultsModel::Column::Cutoff, Qt::TextAlignmentRole).isValid());
    EXPECT_TRUE(cell(0, ResultsModel::Column::Wall, Qt::TextAlignmentRole).isValid());

    EXPECT_EQ(cell(1, ResultsModel::Column::Source).toString(), u"≈ 128 kbps"_s);
    EXPECT_EQ(cell(2, ResultsModel::Column::Verdict).toString(), u"Error"_s);
    EXPECT_TRUE(cell(2, ResultsModel::Column::Cutoff).toString().isEmpty());
    EXPECT_EQ(cell(2, ResultsModel::Column::Confidence, ResultsModel::ConfidenceRole).toInt(), -1);
    EXPECT_EQ(cell(3, ResultsModel::Column::Cutoff).toString(), u"full band"_s);
    EXPECT_EQ(cell(3, ResultsModel::Column::Source).toString(), u"44.1 kHz master"_s);
    EXPECT_TRUE(cell(3, ResultsModel::Column::File, Qt::ToolTipRole).toString().contains(u"e.flac"_s));

    EXPECT_EQ(model.headerData(0, Qt::Horizontal, Qt::DisplayRole).toString(), u"Verdict"_s);
    EXPECT_FALSE(model.headerData(0, Qt::Vertical, Qt::DisplayRole).isValid());
    EXPECT_FALSE(model.data(QModelIndex{}, Qt::DisplayRole).isValid());
    for(int c{0}; c < model.columnCount(); ++c) {
        EXPECT_TRUE(model.headerData(c, Qt::Horizontal, Qt::DisplayRole).isValid());
        EXPECT_TRUE(model.index(0, c).data(ResultsModel::SortRole).isValid() || c == 7);
    }
}

TEST(ResultsModel, SaveCandidatesAndMarkSaved)
{
    ResultsModel model;
    model.appendResult(makeResult(u"/a.flac"_s, LosslessVerdict::Genuine));
    model.appendResult(makeResult(u"/b.flac"_s, LosslessVerdict::LikelyTranscode, 85, 16620.0, false));
    model.appendResult(makeResult(u"/c.mp3"_s, LosslessVerdict::NotChecked));
    EXPECT_EQ(model.resultsToSave().size(), 1);
    EXPECT_EQ(model.nonWritableCount(), 1);

    QSignalSpy changed{&model, &QAbstractItemModel::dataChanged};
    model.markSaved({u"/a.flac"_s}, {{u"/a.flac"_s, u"Genuine"_s}});
    EXPECT_EQ(changed.count(), 1);
    EXPECT_TRUE(model.resultAt(0).savedTag);
    const auto tag = model.index(0, std::to_underlying(ResultsModel::Column::Tag));
    EXPECT_EQ(tag.data().toString(), u"Genuine"_s);
    EXPECT_TRUE(tag.data(Qt::FontRole).value<QFont>().italic());
    EXPECT_FALSE(tag.data(Qt::ToolTipRole).toString().isEmpty());
}

TEST(ResultsModel, SummaryAndFilter)
{
    ResultsModel model;
    model.appendResult(makeResult(u"/a.flac"_s, LosslessVerdict::Genuine));
    model.appendResult(makeResult(u"/b.flac"_s, LosslessVerdict::LikelyTranscode, 85, 16620.0));
    model.appendResult(makeResult(u"/c.flac"_s, LosslessVerdict::Uncertain, 45, 20100.0));
    model.appendResult(makeResult(u"/d.flac"_s, LosslessVerdict::Inconclusive));
    const QString summary = model.summary();
    EXPECT_TRUE(summary.contains(u"4 track(s)"_s));
    EXPECT_TRUE(summary.contains(u"1 OK"_s));
    EXPECT_TRUE(summary.contains(u"1 uncertain"_s));
    EXPECT_TRUE(summary.contains(u"1 suspicious"_s));
    EXPECT_TRUE(summary.contains(u"1 not judged"_s));

    ResultsFilterModel proxy;
    proxy.setSourceModel(&model);
    EXPECT_EQ(proxy.rowCount(), 4);
    proxy.setSuspiciousOnly(true);
    proxy.setSuspiciousOnly(true);
    EXPECT_TRUE(proxy.suspiciousOnly());
    EXPECT_EQ(proxy.rowCount(), 2);

    proxy.setSuspiciousOnly(false);
    proxy.sort(std::to_underlying(ResultsModel::Column::Verdict), Qt::DescendingOrder);
    EXPECT_EQ(proxy.index(0, 1).data().toString(), u"b.flac"_s);
}

// ---- CSV ----

TEST(Csv, EscapingAndDocument)
{
    EXPECT_EQ(csvEscape(u"plain"_s), u"plain"_s);
    EXPECT_EQ(csvEscape(u"a,b"_s), u"\"a,b\""_s);
    EXPECT_EQ(csvEscape(u"say \"hi\""_s), u"\"say \"\"hi\"\"\""_s);
    EXPECT_EQ(csvEscape(u"line\nbreak"_s), u"\"line\nbreak\""_s);

    TrackResult error;
    error.track  = Track{u"/music/x.flac"_s};
    error.status = TrackResult::Status::Error;
    error.error  = u"No decoder available"_s;
    const QString csv = resultsToCsv({makeResult(u"/music/a, b.flac"_s, LosslessVerdict::LikelyTranscode, 85, 16620.0), error});
    const QStringList lines = csv.split(u"\r\n"_s, Qt::SkipEmptyParts);
    ASSERT_EQ(lines.size(), 3);
    EXPECT_TRUE(lines[0].startsWith(u"Verdict,Hi-res,Confidence,Path"_s));
    EXPECT_TRUE(lines[1].contains(u"\"/music/a, b.flac\""_s));
    EXPECT_TRUE(lines[1].contains(u",16620,40.0,-130.0,MP3 128k,"_s));
    EXPECT_TRUE(lines[2].contains(u"No decoder available"_s));
}

TEST(Csv, WritesBomAndReportsErrors)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(u"out.csv"_s);
    EXPECT_TRUE(writeCsvFile(path, {makeResult(u"/a.flac"_s, LosslessVerdict::Genuine)}).isEmpty());
    QFile file{path};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_TRUE(file.readAll().startsWith("\xEF\xBB\xBFVerdict"));

    EXPECT_FALSE(writeCsvFile(dir.filePath(u"missing/dir/out.csv"_s), {}).isEmpty());
}

// ---- Tag writer ----

TEST(TagWriter, ReportsEveryTrack)
{
    FakeLibrary library;
    TagWriter writer{library.writer()};
    QSignalSpy finished{&writer, &TagWriter::finished};
    QSignalSpy progress{&writer, &TagWriter::progress};

    TrackList tracks;
    QHash<QString, QString> values;
    for(int i{0}; i < 40; ++i) {
        Track track{u"/t%1.flac"_s.arg(i)};
        tracks.push_back(track);
        values.insert(track.uniqueFilepath(), u"Genuine"_s);
    }
    tracks.push_back(Track{u"/no-value.flac"_s});  // ignored: no value

    writer.start(tracks, u"LOSSLESS_CHECK"_s, values);
    EXPECT_TRUE(writer.isRunning());
    writer.start(tracks, u"X"_s, values);  // ignored while running
    ASSERT_TRUE(finished.wait(5000));
    EXPECT_FALSE(writer.isRunning());

    const auto summary = finished.first().at(0).value<TagWriteSummary>();
    EXPECT_EQ(summary.total, 40);
    EXPECT_EQ(summary.succeeded, 40);
    EXPECT_EQ(summary.savedPaths.size(), 40);
    EXPECT_FALSE(summary.cancelled);
    EXPECT_EQ(library.calls, 40);
    EXPECT_EQ(library.chunks[0].front().extraTag(u"LOSSLESS_CHECK"_s).value(0), u"Genuine"_s);
    EXPECT_EQ(progress.last().at(0).toInt(), 40);
}

TEST(TagWriter, FailuresAndCancellation)
{
    FakeLibrary failing;
    failing.failEvery = 2;
    TagWriter writer{failing.writer()};
    QSignalSpy finished{&writer, &TagWriter::finished};
    TrackList tracks;
    QHash<QString, QString> values;
    for(int i{0}; i < 32; ++i) {
        tracks.push_back(Track{u"/f%1.flac"_s.arg(i)});
        values.insert(tracks.back().uniqueFilepath(), u"x"_s);
    }
    writer.start(tracks, u"TAG"_s, values);
    ASSERT_TRUE(finished.wait(5000));
    auto summary = finished.first().at(0).value<TagWriteSummary>();
    EXPECT_EQ(summary.failed, 16);
    EXPECT_EQ(summary.savedPaths.size(), 16);
    for(size_t i{0}; i < tracks.size(); ++i) {
        EXPECT_EQ(summary.savedPaths.contains(tracks[i].uniqueFilepath()), i % 2 == 0);
    }

    FakeLibrary cancelling;
    cancelling.cancelState = true;
    TagWriter cancelled{cancelling.writer()};
    QSignalSpy cancelledDone{&cancelled, &TagWriter::finished};
    cancelled.start(tracks, u"TAG"_s, values);
    cancelled.cancel();
    ASSERT_TRUE(cancelledDone.wait(5000));
    summary = cancelledDone.first().at(0).value<TagWriteSummary>();
    EXPECT_TRUE(summary.cancelled);
    EXPECT_TRUE(summary.savedPaths.contains(tracks.front().uniqueFilepath()));
    EXPECT_EQ(cancelling.calls, 1);

    TagWriter empty{cancelling.writer()};
    QSignalSpy emptyDone{&empty, &TagWriter::finished};
    empty.cancel();  // not running: no-op
    empty.start({}, u"TAG"_s, {});
    ASSERT_TRUE(emptyDone.wait(5000));
    EXPECT_EQ(emptyDone.first().at(0).value<TagWriteSummary>().total, 0);
}

// ---- Dialogs ----

class DialogTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        s_dir = std::make_unique<QTemporaryDir>();
        const auto write = [](const QString& name, const Gen::Shape& shape, uint32_t seed) {
            const auto pcm     = toS16(Gen::toStereo(Gen::shapedNoise(44100, 12.0, shape, seed)));
            const QString path = s_dir->filePath(name);
            EXPECT_TRUE(writeRawFile<int16_t>(path, 44100, 2, SampleFormat::S16, pcm));
            return makeTrack(path, 12000);
        };
        s_tracks = {write(u"fake.fbraw"_s, Gen::brickwall(16620.0), 91), write(u"real.fbraw"_s, Gen::fullBand(), 92),
                    makeTrack(s_dir->filePath(u"missing.fbraw"_s), 1000)};
    }
    static void TearDownTestSuite()
    {
        s_tracks.clear();
        s_dir.reset();
    }

    static inline std::unique_ptr<QTemporaryDir> s_dir;
    static inline TrackList s_tracks;
};

TEST_F(DialogTest, ScanShowsResultsAndSpectrogram)
{
    FakeLibrary library;
    ResultsDialog dialog{makeTestLoader(), library.writer(), s_tracks};
    dialog.show();
    QSignalSpy scanned{&dialog, &ResultsDialog::scanFinished};
    dialog.startScan();
    EXPECT_TRUE(dialog.isScanning());
    dialog.startScan();  // ignored while scanning
    ASSERT_TRUE(scanned.wait(30000));
    EXPECT_FALSE(dialog.isScanning());
    ASSERT_EQ(dialog.model()->rowCount(), 3);
    EXPECT_GT(dialog.sizeHint().width(), 800);

    // Most suspicious first; the first row is selected and its spectrogram generated.
    QSignalSpy generated{dialog.spectrogramController(), &SpectrogramController::generationFinished};
    if(dialog.spectrogramController()->isGenerating()) {
        ASSERT_TRUE(generated.wait(30000));
    }
    ASSERT_NE(dialog.spectrogram()->data(), nullptr);
    const QModelIndex first = dialog.view()->model()->index(0, 1);
    EXPECT_EQ(first.data().toString(), u"fake.fbraw"_s);

    // Selecting the error row clears the spectrogram with the error message.
    for(int row{0}; row < dialog.view()->model()->rowCount(); ++row) {
        if(dialog.view()->model()->index(row, 1).data().toString() == u"missing.fbraw"_s) {
            dialog.view()->selectRow(row);
        }
    }
    EXPECT_EQ(dialog.spectrogram()->data(), nullptr);

    // CSV of the visible rows
    const QString csv = s_dir->filePath(u"dialog.csv"_s);
    EXPECT_TRUE(dialog.exportCsv(csv).isEmpty());
    QFile file{csv};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll().count("\r\n"), 4);

    // Filter to suspicious only
    auto* filter = dialog.findChild<QComboBox*>();
    ASSERT_NE(filter, nullptr);
    filter->setCurrentIndex(1);
    EXPECT_EQ(dialog.view()->model()->rowCount(), 2);  // transcode + error
    filter->setCurrentIndex(0);
}

TEST_F(DialogTest, SavesVerdictsToTags)
{
    FakeLibrary library;
    TrackList writable;
    for(Track track : s_tracks) {
        writable.push_back(track);
    }
    ResultsDialog dialog{makeTestLoader(), library.writer(), writable};
    QSignalSpy scanned{&dialog, &ResultsDialog::scanFinished};
    dialog.startScan();
    ASSERT_TRUE(scanned.wait(30000));

    // Raw test files have no metadata reader, so nothing is writable.
    EXPECT_TRUE(dialog.model()->resultsToSave().isEmpty());
    dialog.saveToTags();
    EXPECT_FALSE(dialog.isSaving());
    EXPECT_EQ(library.calls, 0);
}

TEST_F(DialogTest, SavesWritableResultsAndReportsOutcome)
{
    const auto runSave = [](FakeLibrary& library, bool cancelImmediately) {
        auto dialog = std::make_unique<ResultsDialog>(makeTestLoader(), library.writer(), TrackList{});
        for(int i{0}; i < 20; ++i) {
            dialog->model()->appendResult(
                makeResult(u"/w%1.flac"_s.arg(i), LosslessVerdict::LikelyTranscode, 85, 16620.0));
        }
        dialog->model()->appendResult(makeResult(u"/ro.flac"_s, LosslessVerdict::Genuine, 90, {}, false));
        QSignalSpy saved{dialog.get(), &ResultsDialog::saveFinished};
        dialog->saveToTags();
        EXPECT_TRUE(dialog->isSaving());
        dialog->saveToTags();  // ignored while saving
        if(cancelImmediately) {
            dialog->cancelActive();
        }
        EXPECT_TRUE(saved.wait(5000));
        EXPECT_FALSE(dialog->isSaving());
        const auto status = dialog->findChildren<QLabel*>();
        QString text;
        for(auto* label : status) {
            text += label->text();
        }
        return std::pair{text, dialog->model()->resultAt(0).savedTag};
    };

    FakeLibrary ok;
    auto [okText, okSaved] = runSave(ok, false);
    EXPECT_TRUE(okText.contains(u"Saved 20 tag(s)"_s));
    EXPECT_TRUE(okText.contains(u"read-only"_s));
    EXPECT_TRUE(okSaved);
    EXPECT_EQ(ok.chunks.front().front().extraTag(u"LOSSLESS_CHECK"_s).value(0),
              u"Likely transcode (16.62 kHz, ≈MP3 128k)"_s);

    FakeLibrary failing;
    failing.failEvery = 1;
    auto [failText, failSaved] = runSave(failing, false);
    EXPECT_TRUE(failText.contains(u"failed"_s));
    EXPECT_FALSE(failSaved);

    FakeLibrary cancelling;
    auto [cancelText, cancelSaved] = runSave(cancelling, true);
    EXPECT_TRUE(cancelText.contains(u"cancelled"_s));
    EXPECT_EQ(cancelling.calls, 1);
    (void)cancelSaved;
}

TEST_F(DialogTest, CancelAndCloseDuringScan)
{
    FakeLibrary library;
    TrackList many;
    for(int i{0}; i < 20; ++i) {
        many.insert(many.end(), s_tracks.begin(), s_tracks.begin() + 2);
    }
    auto dialog = std::make_unique<ResultsDialog>(makeTestLoader(), library.writer(), many);
    QSignalSpy scanned{dialog.get(), &ResultsDialog::scanFinished};
    dialog->startScan();
    dialog->cancelActive();
    EXPECT_FALSE(dialog->isScanning());
    EXPECT_EQ(scanned.count(), 1);

    dialog->startScan();
    dialog->close();  // cancels the running scan and saves the splitter
    EXPECT_FALSE(dialog->isScanning());
    dialog.reset();
}

TEST_F(DialogTest, OpensViewerForSelection)
{
    FakeLibrary library;
    ResultsDialog dialog{makeTestLoader(), library.writer(), {s_tracks[0]}};
    QSignalSpy scanned{&dialog, &ResultsDialog::scanFinished};
    dialog.startScan();
    ASSERT_TRUE(scanned.wait(30000));
    dialog.view()->selectRow(0);
    dialog.openViewerForSelection();
    const auto viewers = dialog.findChildren<SpectrogramViewer*>();
    ASSERT_EQ(viewers.size(), 1);
    QSignalSpy done{viewers.front()->controller(), &SpectrogramController::generationFinished};
    ASSERT_TRUE(done.wait(30000));
    viewers.front()->close();
}

TEST(SettingsDialogTest, RoundTripAndDefaults)
{
    FakeBitrateSettings stored;
    stored.mode       = AnalysisMode::Sampled;
    stored.tagField   = u"MY_FIELD"_s;
    stored.specPalette = PaletteKind::Magma;
    stored.specEncoderLines = false;
    stored.save();

    SettingsDialog dialog;
    EXPECT_EQ(dialog.currentSettings().mode, AnalysisMode::Sampled);
    EXPECT_EQ(dialog.currentSettings().tagField, u"MY_FIELD"_s);

    // Empty fields fall back to defaults.
    for(auto* edit : dialog.findChildren<QLineEdit*>()) {
        edit->clear();
    }
    EXPECT_EQ(dialog.currentSettings().tagField, u"LOSSLESS_CHECK"_s);
    EXPECT_EQ(dialog.currentSettings().tagFormat, u"%summary%"_s);

    const auto checkBox = [&dialog](const QString& text) {
        for(auto* box : dialog.findChildren<QCheckBox*>()) {
            if(box->text().contains(text)) {
                return box;
            }
        }
        return static_cast<QCheckBox*>(nullptr);
    };
    auto* autoThreads = checkBox(u"Auto"_s);
    ASSERT_NE(autoThreads, nullptr);
    autoThreads->setChecked(false);
    EXPECT_FALSE(dialog.currentSettings().concurrencyAuto);

    auto* codecGrid = checkBox(u"frame grids"_s);
    ASSERT_NE(codecGrid, nullptr);
    EXPECT_TRUE(dialog.currentSettings().checkCodecGrid);
    codecGrid->setChecked(false);
    EXPECT_FALSE(dialog.currentSettings().checkCodecGrid);

    auto* lossprint = checkBox(u"lossprint neural"_s);
    ASSERT_NE(lossprint, nullptr);
    EXPECT_TRUE(dialog.currentSettings().useLossprint);
    lossprint->setChecked(false);
    EXPECT_FALSE(dialog.currentSettings().useLossprint);

    // The lossy-file option follows "Check lossy files".
    auto* lossprintLossy = checkBox(u"MP3 and AAC files with lossprint"_s);
    auto* checkLossy     = checkBox(u"inflated bitrates"_s);
    ASSERT_NE(lossprintLossy, nullptr);
    ASSERT_NE(checkLossy, nullptr);
    EXPECT_TRUE(dialog.currentSettings().useLossprintLossy);
    EXPECT_TRUE(lossprintLossy->isEnabled());
    lossprintLossy->setChecked(false);
    EXPECT_FALSE(dialog.currentSettings().useLossprintLossy);
    checkLossy->setChecked(false);
    EXPECT_FALSE(lossprintLossy->isEnabled());
    checkLossy->setChecked(true);
    EXPECT_TRUE(lossprintLossy->isEnabled());

    auto* encoderLines = checkBox(u"Spectrogram encoder lines"_s);
    ASSERT_NE(encoderLines, nullptr);
    EXPECT_FALSE(encoderLines->isChecked());
    EXPECT_FALSE(dialog.currentSettings().specEncoderLines);
    encoderLines->setChecked(true);
    EXPECT_TRUE(dialog.currentSettings().specEncoderLines);
    encoderLines->setChecked(false);

    // Restore defaults keeps the viewer's spectrogram preferences but resets
    // the encoder lines, which this dialog shows.
    for(auto* button : dialog.findChildren<QPushButton*>()) {
        if(button->text().contains(u"Defaults"_s, Qt::CaseInsensitive)) {
            button->click();
        }
    }
    EXPECT_EQ(dialog.currentSettings().mode, AnalysisMode::Full);
    EXPECT_EQ(dialog.currentSettings().specPalette, PaletteKind::Magma);
    EXPECT_TRUE(encoderLines->isChecked()) << "encoder lines are on by default";

    dialog.accept();
    EXPECT_EQ(FakeBitrateSettings::load().mode, AnalysisMode::Full);
}

// Breeze drops the frame of a view inside a QSplitter unless it is forced, so
// the table would lose the outline the other plugins' result tables have.
TEST(ResultsDialogLayout, TableKeepsItsFrameInsideTheSplitter)
{
    ResultsDialog dialog{std::make_shared<AudioLoader>(), {}, {}};
    QTableView* view = dialog.view();
    ASSERT_NE(view, nullptr);
    EXPECT_TRUE(view->property("_breeze_force_frame").toBool());
    EXPECT_NE(view->frameShape(), QFrame::NoFrame);
}

QCheckBox* spectrogramToggle(const QDialog& dialog)
{
    return dialog.findChild<QCheckBox*>(u"showSpectrogram"_s);
}

// The spectrogram pane can be hidden; the choice is remembered, and while it
// is hidden selecting a row generates nothing.
TEST_F(DialogTest, SpectrogramCanBeHidden)
{
    FakeLibrary library;
    {
        ResultsDialog dialog{makeTestLoader(), library.writer(), s_tracks};
        dialog.show();
        auto* toggle = spectrogramToggle(dialog);
        ASSERT_NE(toggle, nullptr);
        EXPECT_TRUE(toggle->isChecked()) << "shown by default";
        EXPECT_TRUE(dialog.spectrogram()->isVisible());

        toggle->setChecked(false);
        EXPECT_FALSE(dialog.spectrogram()->isVisible());

        QSignalSpy scanned{&dialog, &ResultsDialog::scanFinished};
        dialog.startScan();
        ASSERT_TRUE(scanned.wait(30000));
        EXPECT_FALSE(dialog.spectrogramController()->isGenerating()) << "hidden: the selected row is not rendered";
        EXPECT_EQ(dialog.spectrogram()->data(), nullptr);
        dialog.close();
    }
    {
        ResultsDialog dialog{makeTestLoader(), library.writer(), s_tracks};
        dialog.show();
        auto* toggle = spectrogramToggle(dialog);
        EXPECT_FALSE(toggle->isChecked()) << "the choice is remembered";
        EXPECT_FALSE(dialog.spectrogram()->isVisible());

        QSignalSpy scanned{&dialog, &ResultsDialog::scanFinished};
        dialog.startScan();
        ASSERT_TRUE(scanned.wait(30000));

        // Showing it again renders the selected row.
        QSignalSpy generated{dialog.spectrogramController(), &SpectrogramController::generationFinished};
        toggle->setChecked(true);
        EXPECT_TRUE(dialog.spectrogram()->isVisible());
        if(dialog.spectrogramController()->isGenerating()) {
            ASSERT_TRUE(generated.wait(30000));
        }
        EXPECT_NE(dialog.spectrogram()->data(), nullptr);
        dialog.close();
    }
    {
        ResultsDialog dialog{makeTestLoader(), library.writer(), s_tracks};
        EXPECT_TRUE(spectrogramToggle(dialog)->isChecked());
    }
}

} // namespace
} // namespace Fooyin::FakeBitrate
