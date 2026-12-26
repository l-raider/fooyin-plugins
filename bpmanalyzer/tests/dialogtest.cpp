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

#include "bpmanalyzercsv.h"
#include "bpmanalyzerresults.h"
#include "bpmanalyzerresultsmodel.h"
#include "bpmanalyzerdefs.h"
#include "signalgen.h"
#include "testdecoder.h"

#include <core/engine/audioloader.h>

#include <gtest/gtest.h>

#include <QComboBox>
#include <QDir>
#include <QPromise>
#include <QTest>
#include <QFile>
#include <QHeaderView>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableView>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace Fooyin::BpmAnalyzer {
namespace {

BpmResult makeResult(const QString& path, BpmResult::Status status, const QString& analyzed = {},
                     const QString& stored = {})
{
    BpmResult result;
    result.track       = Track{path};
    result.analyzedBpm = analyzed;
    result.storedBpm   = stored;
    result.status      = status;
    return result;
}

TEST(Csv, OneLinePerResultWithFullPaths)
{
    auto error        = makeResult(u"/m/b, c.mp3"_s, BpmResult::Status::Error);
    error.errorString = u"No decoder available"_s;
    const QString csv = resultsToCsv({makeResult(u"/m/a.mp3"_s, BpmResult::Status::New, u"128"_s, u"64"_s), error});
    const QStringList lines = csv.split(u"\r\n"_s);
    ASSERT_EQ(lines.size(), 4);
    EXPECT_EQ(lines.at(0), u"Status,Path,BPM,Stored BPM,Algorithm,Error"_s);
    EXPECT_EQ(lines.at(1), u"Changed,/m/a.mp3,128,64,,"_s);
    EXPECT_EQ(lines.at(2), u"Error,\"/m/b, c.mp3\",,,,No decoder available"_s);
    EXPECT_EQ(csvEscape(u"say \"hi\""_s), u"\"say \"\"hi\"\"\""_s);
}

TEST(Csv, WritesUtf8WithBom)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(u"out.csv"_s);
    EXPECT_TRUE(writeCsvFile(path, {makeResult(u"/m/ä.mp3"_s, BpmResult::Status::New, u"120"_s)}).isEmpty());
    QFile file{path};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    EXPECT_TRUE(bytes.startsWith("\xEF\xBB\xBF"));
    EXPECT_TRUE(QString::fromUtf8(bytes).contains(u"/m/ä.mp3"_s));
    EXPECT_FALSE(writeCsvFile(dir.filePath(u"missing/out.csv"_s), {}).isEmpty());
}

QStringList buttonTexts(const QDialog& dialog)
{
    QStringList texts;
    for(const auto* button : dialog.findChildren<QPushButton*>()) {
        texts.append(button->text());
    }
    return texts;
}

TEST(Dialog, LaidOutLikeTheOtherPlugins)
{
    BpmAnalyzerResults dialog{nullptr, std::make_shared<AudioLoader>(), {Track{u"/m/a.mp3"_s}}};
    EXPECT_EQ(dialog.statusText(), u"1 track(s) selected."_s);
    EXPECT_EQ(buttonTexts(dialog),
              (QStringList{u"&Analyze"_s, u"×2 &Double BPM"_s, u"½ &Halve BPM"_s, u"Export to &CSV…"_s,
                           u"&Save BPM to Tags"_s, u"Cancel"_s, u"Close"_s}));
    const auto* filter = dialog.findChild<QComboBox*>();
    ASSERT_NE(filter, nullptr);
    EXPECT_EQ(filter->itemText(0), u"Show: All"_s);
    EXPECT_EQ(filter->itemText(1), u"Show: Changed or failed only"_s);
    EXPECT_EQ(dialog.view()->horizontalHeader()->sortIndicatorSection(),
              std::to_underlying(BpmAnalyzerResultsModel::Column::Status));
    EXPECT_EQ(dialog.view()->horizontalHeader()->sortIndicatorOrder(), Qt::DescendingOrder);
}

TEST(Dialog, ScanReportsProgressAndASummary)
{
    // No decoders registered: every track fails, which exercises the whole
    // scan path without audio files.
    BpmAnalyzerResults dialog{nullptr, std::make_shared<AudioLoader>(), {Track{u"/m/a.mp3"_s}, Track{u"/m/b.mp3"_s}}};
    QSignalSpy finished{&dialog, &BpmAnalyzerResults::scanFinished};
    dialog.startScan();
    EXPECT_TRUE(dialog.isScanning());
    ASSERT_TRUE(finished.wait(10000));
    EXPECT_FALSE(dialog.isScanning());
    EXPECT_EQ(dialog.model()->rowCount(), 2);
    EXPECT_TRUE(dialog.statusText().startsWith(u"Done in "_s));
    EXPECT_TRUE(dialog.statusText().endsWith(u" · 2 track(s) · 2 failed"_s));

    dialog.findChild<QComboBox*>()->setCurrentIndex(1);
    EXPECT_TRUE(dialog.filterModel()->changedOnly());
    EXPECT_EQ(dialog.filterModel()->rowCount(), 2);

    QTemporaryDir dir;
    const QString path = dir.filePath(u"out.csv"_s);
    EXPECT_TRUE(dialog.exportCsv(path).isEmpty());
    QFile file{path};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(QString::fromUtf8(file.readAll()).count(u"\r\n"_s), 3);
}

TEST(Dialog, DoublesTheSelectedRows)
{
    BpmAnalyzerResults dialog{nullptr, std::make_shared<AudioLoader>(), {}};
    dialog.model()->setResults({makeResult(u"/m/a.mp3"_s, BpmResult::Status::New, u"64"_s),
                                makeResult(u"/m/b.mp3"_s, BpmResult::Status::New, u"90"_s)});
    dialog.view()->selectRow(0);
    const QString file = dialog.view()->model()->index(0, 1).data().toString();
    dialog.scaleSelectedBpm(2.0F);
    const auto& results = dialog.model()->results();
    const int changed   = file == u"a.mp3"_s ? 0 : 1;
    EXPECT_EQ(results.at(changed).analyzedBpm, changed == 0 ? u"128"_s : u"180"_s);
    EXPECT_EQ(results.at(1 - changed).analyzedBpm, changed == 0 ? u"90"_s : u"64"_s);
}

//! Records every chunk the dialog writes and answers with a ready result.
struct FakeWriter
{
    std::vector<TrackList> chunks;
    int failChunk{-1}; // index of a chunk that fails (-1: none)
    bool deferred{false};
    QPromise<WriteResult>* pending{nullptr};
    std::vector<std::unique_ptr<QPromise<WriteResult>>> promises;
    int cancels{0};

    MetadataWriter writer()
    {
        return [this](Track track, const QString& field, const QString& value) {
            track.replaceExtraTag(field, value);
            const TrackList tracks{track};
            const bool fail = std::cmp_equal(chunks.size(), failChunk);
            chunks.push_back(tracks);
            auto& promise = promises.emplace_back(std::make_unique<QPromise<WriteResult>>());
            promise->start();
            if(deferred) {
                pending = promise.get();
            }
            else {
                promise->addResult(WriteResult{.state     = WriteState::Completed,
                                               .succeeded = fail ? 0 : static_cast<int>(tracks.size()),
                                               .failed    = fail ? static_cast<int>(tracks.size()) : 0});
                promise->finish();
            }
            return WriteRequest{.cancel = [this]() { ++cancels; }, .finished = promise->future()};
        };
    }
};

class DialogFlowTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_dir.isValid());
        m_loader = TestSupport::makeWritableTestLoader();
        // SoundTouch: fast, and exact on a click track.
        BpmAnalyzerSettings settings = BpmAnalyzerSettings::load();
        settings.algorithm           = BpmAlgorithm::SoundTouch;
        settings.skipExisting        = false;
        settings.sampleLength        = 60;
        settings.save();
    }

    Track makeFile(const QString& name, double seconds = 15.0)
    {
        const auto pcm     = TestSupport::toS16(TestSupport::interleave(TestSupport::clicks(44100, seconds, 120.0), 2));
        const QString path = m_dir.filePath(name);
        EXPECT_TRUE(TestSupport::writeRawFile(path, 44100, 2, SampleFormat::S16, std::span{pcm}));
        return TestSupport::makeTrack(path, static_cast<uint64_t>(seconds * 1000.0));
    }

    TrackList makeFiles(int count, double seconds)
    {
        TrackList tracks;
        for(int i{0}; i < count; ++i) {
            tracks.push_back(makeFile(u"t%1.fbraw"_s.arg(i), seconds));
        }
        return tracks;
    }

    static void scan(BpmAnalyzerResults& dialog)
    {
        QSignalSpy finished{&dialog, &BpmAnalyzerResults::scanFinished};
        dialog.startScan();
        ASSERT_TRUE(finished.wait(30000));
    }

    static QPushButton* button(const QDialog& dialog, const QString& text)
    {
        for(auto* b : dialog.findChildren<QPushButton*>()) {
            if(b->text() == text) {
                return b;
            }
        }
        return nullptr;
    }

    static void save(BpmAnalyzerResults& dialog)
    {
        button(dialog, u"&Save BPM to Tags"_s)->click();
        ASSERT_TRUE(QTest::qWaitFor([&dialog] { return !dialog.isSaving(); }, 5000));
    }

    QTemporaryDir m_dir{QDir{QString::fromLatin1(BPMANALYZER_TEST_BINARY_DIR)}.filePath(u"tmp-XXXXXX"_s)};
    std::shared_ptr<AudioLoader> m_loader;
};

// Analyse, save, analyse again: the second run finds the saved tempo.
TEST_F(DialogFlowTest, SavedBpmIsUnchangedOnTheNextScan)
{
    FakeWriter fake;
    BpmAnalyzerResults dialog{fake.writer(), m_loader, {makeFile(u"a.fbraw"_s), makeFile(u"b.fbraw"_s)}};
    auto* saveButton = button(dialog, u"&Save BPM to Tags"_s);
    ASSERT_NE(saveButton, nullptr);
    EXPECT_FALSE(saveButton->isEnabled());

    scan(dialog);
    EXPECT_TRUE(dialog.statusText().endsWith(u" · 2 track(s) · 2 OK"_s)) << dialog.statusText().toStdString();
    ASSERT_TRUE(saveButton->isEnabled());

    save(dialog);
    ASSERT_EQ(fake.chunks.size(), 2U);
    const QString field = QLatin1String{BpmTagField};
    for(const auto& request : fake.chunks) {
        ASSERT_EQ(request.size(), 1U);
        EXPECT_EQ(request.front().extraTag(field), QStringList{u"120"_s});
    }
    EXPECT_EQ(dialog.statusText(), u"Saved 2 tag(s) to %1."_s.arg(field));
    EXPECT_FALSE(saveButton->isEnabled());

    scan(dialog);
    for(const BpmResult& result : dialog.model()->results()) {
        EXPECT_EQ(result.storedBpm, u"120"_s);
        EXPECT_EQ(result.analyzedBpm, u"120"_s);
    }
    EXPECT_FALSE(saveButton->isEnabled()) << "nothing changed, nothing to save";
}

// Doubling a result before saving writes the doubled tempo.
TEST_F(DialogFlowTest, DoubledBpmIsWhatGetsSaved)
{
    FakeWriter fake;
    BpmAnalyzerResults dialog{fake.writer(), m_loader, {makeFile(u"a.fbraw"_s)}};
    scan(dialog);
    dialog.view()->selectRow(0);
    button(dialog, u"×2 &Double BPM"_s)->click();
    save(dialog);
    ASSERT_EQ(fake.chunks.size(), 1U);
    EXPECT_EQ(fake.chunks.front().front().extraTag(QLatin1String{BpmTagField}), QStringList{u"240"_s});
}

TEST_F(DialogFlowTest, FailedWritesAreReported)
{
    FakeWriter fake;
    fake.failChunk = 0;
    BpmAnalyzerResults dialog{fake.writer(), m_loader, {makeFile(u"a.fbraw"_s), makeFile(u"b.fbraw"_s)}};
    scan(dialog);
    save(dialog);
    EXPECT_EQ(dialog.statusText(), u"Saved 1 / 2 tag(s); 1 failed. "_s + failedTagWriteHint());
    ASSERT_EQ(fake.chunks.size(), 2U);
    const auto remaining = dialog.model()->resultsToSave();
    ASSERT_EQ(remaining.size(), 1);
    EXPECT_EQ(remaining.front().track.filepath(), fake.chunks.front().front().filepath());
    EXPECT_TRUE(button(dialog, u"&Save BPM to Tags"_s)->isEnabled()) << "the failed track can be retried";
}

TEST_F(DialogFlowTest, LargeSavesReportEveryTrack)
{
    FakeWriter fake;
    BpmAnalyzerResults dialog{fake.writer(), m_loader, makeFiles(40, 6.0)};
    scan(dialog);
    save(dialog);
    ASSERT_GT(fake.chunks.size(), 1U);
    size_t total{0};
    for(const auto& chunk : fake.chunks) {
        total += chunk.size();
    }
    EXPECT_EQ(total, 40U);
    EXPECT_EQ(dialog.statusText(), u"Saved 40 tag(s) to %1."_s.arg(QLatin1String{BpmTagField}));
}

TEST_F(DialogFlowTest, CancellingASaveStopsAfterTheRequestInFlight)
{
    FakeWriter fake;
    fake.deferred = true;
    BpmAnalyzerResults dialog{fake.writer(), m_loader, makeFiles(40, 6.0)};
    scan(dialog);
    button(dialog, u"&Save BPM to Tags"_s)->click();
    ASSERT_TRUE(dialog.isSaving());
    ASSERT_EQ(fake.chunks.size(), 1U);

    button(dialog, u"Cancel"_s)->click();
    EXPECT_EQ(fake.cancels, 1);
    EXPECT_EQ(dialog.statusText(), u"Cancelling…"_s);

    fake.pending->addResult(WriteResult{.state = WriteState::Cancelled, .succeeded = 0, .failed = 0});
    fake.pending->finish();
    ASSERT_TRUE(QTest::qWaitFor([&dialog] { return !dialog.isSaving(); }, 5000));
    EXPECT_EQ(fake.chunks.size(), 1U) << "no further chunks after a cancel";
    EXPECT_EQ(dialog.statusText(), u"Tag write cancelled (0 / 40 saved)."_s);
}

TEST_F(DialogFlowTest, CancellingAScanKeepsWhatWasAnalysed)
{
    FakeWriter fake;
    BpmAnalyzerResults dialog{fake.writer(), m_loader, makeFiles(60, 15.0)};
    QSignalSpy finished{&dialog, &BpmAnalyzerResults::scanFinished};
    dialog.startScan();
    ASSERT_TRUE(dialog.isScanning());
    button(dialog, u"Cancel"_s)->click();
    EXPECT_FALSE(dialog.isScanning());
    EXPECT_EQ(finished.count(), 1);
    EXPECT_TRUE(dialog.statusText().startsWith(u"Scan cancelled"_s)) << dialog.statusText().toStdString();
    EXPECT_LT(dialog.model()->rowCount(), 60);
    EXPECT_TRUE(button(dialog, u"&Analyze"_s)->isEnabled());
}

TEST_F(DialogFlowTest, ClosingDuringAScanIsSafe)
{
    FakeWriter fake;
    auto* dialog = new BpmAnalyzerResults{fake.writer(), m_loader, makeFiles(30, 15.0)};
    dialog->show();
    dialog->startScan();
    dialog->close();
    EXPECT_FALSE(dialog->isScanning());
    delete dialog;
    QCoreApplication::processEvents(); // queued scanner signals must not reach the deleted dialog
}

TEST_F(DialogFlowTest, WithoutAWriterSavingDoesNothing)
{
    BpmAnalyzerResults dialog{nullptr, m_loader, {makeFile(u"a.fbraw"_s)}};
    scan(dialog);
    button(dialog, u"&Save BPM to Tags"_s)->click();
    EXPECT_FALSE(dialog.isSaving());
}

} // namespace
} // namespace Fooyin::BpmAnalyzer
