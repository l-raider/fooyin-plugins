/*
 * Fooyin AudioChecksum Plugin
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

#include "audiochecksumcsv.h"
#include "audiochecksumresults.h"
#include "audiochecksumresultsmodel.h"
#include "audiochecksumdefs.h"
#include "testsupport.h"

#include <core/engine/audioloader.h>

#include <gtest/gtest.h>

#include <vector>

#include <QComboBox>
#include <QDir>
#include <QPromise>
#include <QTest>
#include <QFile>
#include <QHeaderView>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTableView>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace Fooyin::AudioChecksum {
namespace {

ChecksumResult makeResult(const QString& path, ChecksumResult::Status status, const QString& computed = {},
                          const QString& stored = {})
{
    ChecksumResult result;
    result.track        = Track{path};
    result.algorithm    = u"MD5"_s;
    result.computedHash = computed;
    result.storedHash   = stored;
    result.status       = status;
    return result;
}

TEST(Csv, EscapesFieldsThatNeedIt)
{
    EXPECT_EQ(csvEscape(u"plain"_s), u"plain"_s);
    EXPECT_EQ(csvEscape(u"a,b"_s), u"\"a,b\""_s);
    EXPECT_EQ(csvEscape(u"say \"hi\""_s), u"\"say \"\"hi\"\"\""_s);
    EXPECT_EQ(csvEscape(u"two\nlines"_s), u"\"two\nlines\""_s);
}

TEST(Csv, OneLinePerResultWithFullPaths)
{
    auto error        = makeResult(u"/m/b, c.mp3"_s, ChecksumResult::Status::Error);
    error.errorString = u"No decoder available"_s;
    const QString csv = resultsToCsv({makeResult(u"/m/a.mp3"_s, ChecksumResult::Status::Match, u"aa"_s, u"aa"_s), error});
    const QStringList lines = csv.split(u"\r\n"_s);
    ASSERT_EQ(lines.size(), 4);  // header, two rows, trailing empty
    EXPECT_EQ(lines.at(0), u"Status,Path,Algorithm,Computed checksum,Stored checksum,Error"_s);
    EXPECT_EQ(lines.at(1), u"Match,/m/a.mp3,MD5,aa,aa,"_s);
    EXPECT_EQ(lines.at(2), u"Error,\"/m/b, c.mp3\",MD5,,,No decoder available"_s);
    EXPECT_TRUE(lines.at(3).isEmpty());
}

TEST(Csv, WritesUtf8WithBom)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(u"out.csv"_s);
    EXPECT_TRUE(writeCsvFile(path, {makeResult(u"/m/ä.mp3"_s, ChecksumResult::Status::New, u"aa"_s)}).isEmpty());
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
    AudioChecksumResults dialog{nullptr, std::make_shared<AudioLoader>(), {Track{u"/m/a.mp3"_s}, Track{u"/m/b.mp3"_s}}};
    EXPECT_EQ(dialog.statusText(), u"2 track(s) selected."_s);
    EXPECT_EQ(buttonTexts(dialog),
              (QStringList{u"Calculate && &Verify"_s, u"Export to &CSV…"_s, u"&Save Checksums to Tags"_s,
                           u"Cancel"_s, u"Close"_s}));
    const auto* filter = dialog.findChild<QComboBox*>();
    ASSERT_NE(filter, nullptr);
    EXPECT_EQ(filter->itemText(0), u"Show: All"_s);
    EXPECT_EQ(filter->itemText(1), u"Show: Problems only"_s);
    EXPECT_EQ(dialog.view()->horizontalHeader()->sortIndicatorSection(),
              std::to_underlying(AudioChecksumResultsModel::Column::Status));
    EXPECT_EQ(dialog.view()->horizontalHeader()->sortIndicatorOrder(), Qt::DescendingOrder);
}

TEST(Dialog, ScanReportsProgressAndASummary)
{
    // No decoders registered: every track fails, which exercises the whole
    // scan path without audio files.
    AudioChecksumResults dialog{nullptr, std::make_shared<AudioLoader>(), {Track{u"/m/a.mp3"_s}, Track{u"/m/b.mp3"_s}}};
    QSignalSpy finished{&dialog, &AudioChecksumResults::scanFinished};
    dialog.startScan();
    EXPECT_TRUE(dialog.isScanning());
    ASSERT_TRUE(finished.wait(10000));
    EXPECT_FALSE(dialog.isScanning());
    EXPECT_EQ(dialog.model()->rowCount(), 2);
    EXPECT_TRUE(dialog.statusText().startsWith(u"Done in "_s));
    EXPECT_TRUE(dialog.statusText().endsWith(u" · 2 track(s) · 2 failed"_s));

    auto* filter = dialog.findChild<QComboBox*>();
    filter->setCurrentIndex(1);
    EXPECT_TRUE(dialog.filterModel()->problemsOnly());
    EXPECT_EQ(dialog.filterModel()->rowCount(), 2);  // errors are problems

    QTemporaryDir dir;
    const QString path = dir.filePath(u"out.csv"_s);
    EXPECT_TRUE(dialog.exportCsv(path).isEmpty());
    QFile file{path};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(QString::fromUtf8(file.readAll()).count(u"\r\n"_s), 3);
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
            const WriteResult result{.state     = WriteState::Completed,
                                     .succeeded = fail ? 0 : static_cast<int>(tracks.size()),
                                     .failed    = fail ? static_cast<int>(tracks.size()) : 0};
            if(deferred) {
                pending = promise.get();
            }
            else {
                promise->addResult(result);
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
        m_loader = TestSupport::makeTestLoader();
    }

    Track makeFile(const QString& name, int frames = 4410)
    {
        std::vector<int16_t> pcm(static_cast<size_t>(frames) * 2);
        for(size_t i{0}; i < pcm.size(); ++i) {
            pcm[i] = static_cast<int16_t>((i * 31 + static_cast<size_t>(name.size())) % 20000);
        }
        const QString path = m_dir.filePath(name);
        EXPECT_TRUE(TestSupport::writeRawFile(path, 44100, 2, SampleFormat::S16,
                                              std::as_bytes(std::span{pcm.data(), pcm.size()})));
        Track track{path};
        track.setCodec(u"PCM"_s);
        track.setBitDepth(16);
        track.setSampleRate(44100);
        track.setDuration(static_cast<uint64_t>(frames) * 1000 / 44100);
        return track;
    }

    static void scan(AudioChecksumResults& dialog)
    {
        QSignalSpy finished{&dialog, &AudioChecksumResults::scanFinished};
        dialog.startScan();
        ASSERT_TRUE(finished.wait(10000));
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

    QTemporaryDir m_dir{QDir{QString::fromLatin1(AUDIOCHECKSUM_TEST_BINARY_DIR)}.filePath(u"tmp-XXXXXX"_s)};
    std::shared_ptr<AudioLoader> m_loader;
};

// Scan, save the new checksums, and scan again: the second run verifies them.
TEST_F(DialogFlowTest, SavedChecksumsVerifyOnTheNextScan)
{
    FakeWriter fake;
    AudioChecksumResults dialog{fake.writer(), m_loader, {makeFile(u"a.acraw"_s), makeFile(u"bb.acraw"_s)}};
    auto* save = button(dialog, u"&Save Checksums to Tags"_s);
    ASSERT_NE(save, nullptr);
    EXPECT_FALSE(save->isEnabled());

    scan(dialog);
    EXPECT_TRUE(dialog.statusText().endsWith(u" · 2 track(s) · 2 new"_s)) << dialog.statusText().toStdString();
    EXPECT_TRUE(save->isEnabled());

    button(dialog, u"&Save Checksums to Tags"_s)->click();
    ASSERT_TRUE(QTest::qWaitFor([&dialog] { return !dialog.isSaving(); }, 5000));
    ASSERT_EQ(fake.chunks.size(), 2U);
    const QString field = QString::fromLatin1(DefaultTagFieldName);
    for(const auto& request : fake.chunks) {
        ASSERT_EQ(request.size(), 1U);
        const Track& written = request.front();
        ASSERT_FALSE(written.extraTag(field).isEmpty());
        EXPECT_EQ(written.extraTag(field).constFirst().size(), 32);
    }
    EXPECT_EQ(dialog.statusText(), u"Saved 2 tag(s) to %1."_s.arg(field));
    EXPECT_FALSE(save->isEnabled()) << "nothing left to save";

    scan(dialog);
    EXPECT_TRUE(dialog.statusText().endsWith(u" · 2 track(s) · 2 OK"_s)) << dialog.statusText().toStdString();
}

TEST_F(DialogFlowTest, FailedWritesAreReported)
{
    FakeWriter fake;
    fake.failChunk = 0;
    AudioChecksumResults dialog{fake.writer(), m_loader, {makeFile(u"a.acraw"_s), makeFile(u"b.acraw"_s)}};
    scan(dialog);
    button(dialog, u"&Save Checksums to Tags"_s)->click();
    ASSERT_TRUE(QTest::qWaitFor([&dialog] { return !dialog.isSaving(); }, 5000));
    EXPECT_EQ(dialog.statusText(), u"Saved 1 / 2 tag(s); 1 failed. "_s + failedTagWriteHint());
    ASSERT_EQ(fake.chunks.size(), 2U);
    const auto remaining = dialog.model()->resultsToSave();
    ASSERT_EQ(remaining.size(), 1);
    EXPECT_EQ(remaining.front().track.filepath(), fake.chunks.front().front().filepath());
    EXPECT_TRUE(button(dialog, u"&Save Checksums to Tags"_s)->isEnabled()) << "the failed track can be retried";
}

TEST_F(DialogFlowTest, SaveUsesTheTagFieldFromTheScan)
{
    const auto previous = AudioChecksumSettings::load();
    const auto restore = qScopeGuard([&] { previous.save(); });
    auto settings = previous;
    settings.tagField = u"CHECKSUM_A"_s;
    settings.save();

    FakeWriter fake;
    AudioChecksumResults dialog{fake.writer(), m_loader, {makeFile(u"a.acraw"_s)}};
    scan(dialog);
    settings.tagField = u"CHECKSUM_B"_s;
    settings.save();

    button(dialog, u"&Save Checksums to Tags"_s)->click();
    ASSERT_TRUE(QTest::qWaitFor([&dialog] { return !dialog.isSaving(); }, 5000));
    ASSERT_EQ(fake.chunks.size(), 1U);
    const auto& written = fake.chunks.front().front();
    EXPECT_FALSE(written.extraTag(u"CHECKSUM_A"_s).isEmpty());
    EXPECT_TRUE(written.extraTag(u"CHECKSUM_B"_s).isEmpty());
}

TEST_F(DialogFlowTest, LargeSavesReportEveryTrack)
{
    FakeWriter fake;
    TrackList tracks;
    for(int i{0}; i < 40; ++i) {
        tracks.push_back(makeFile(u"t%1.acraw"_s.arg(i), 441));
    }
    AudioChecksumResults dialog{fake.writer(), m_loader, tracks};
    scan(dialog);
    button(dialog, u"&Save Checksums to Tags"_s)->click();
    ASSERT_TRUE(QTest::qWaitFor([&dialog] { return !dialog.isSaving(); }, 5000));
    ASSERT_GT(fake.chunks.size(), 1U);
    size_t total{0};
    for(const auto& chunk : fake.chunks) {
        total += chunk.size();
    }
    EXPECT_EQ(total, 40U);
    EXPECT_EQ(dialog.statusText(), u"Saved 40 tag(s) to %1."_s.arg(QString::fromLatin1(DefaultTagFieldName)));
}

TEST_F(DialogFlowTest, CancellingASaveStopsAfterTheRequestInFlight)
{
    FakeWriter fake;
    fake.deferred = true;
    TrackList tracks;
    for(int i{0}; i < 40; ++i) {
        tracks.push_back(makeFile(u"t%1.acraw"_s.arg(i), 441));
    }
    AudioChecksumResults dialog{fake.writer(), m_loader, tracks};
    scan(dialog);
    button(dialog, u"&Save Checksums to Tags"_s)->click();
    ASSERT_TRUE(dialog.isSaving());
    ASSERT_EQ(fake.chunks.size(), 1U);

    button(dialog, u"Cancel"_s)->click();
    EXPECT_EQ(fake.cancels, 1);
    EXPECT_EQ(dialog.statusText(), u"Cancelling…"_s);

    // The library reports the in-flight chunk as cancelled.
    fake.pending->addResult(WriteResult{.state = WriteState::Cancelled, .succeeded = 0, .failed = 0});
    fake.pending->finish();
    ASSERT_TRUE(QTest::qWaitFor([&dialog] { return !dialog.isSaving(); }, 5000));
    EXPECT_EQ(fake.chunks.size(), 1U) << "no further chunks after a cancel";
    EXPECT_EQ(dialog.statusText(), u"Tag write cancelled (0 / 40 saved)."_s);
}

TEST_F(DialogFlowTest, CancellingAScanKeepsWhatWasChecked)
{
    TrackList tracks;
    for(int i{0}; i < 200; ++i) {
        tracks.push_back(makeFile(u"t%1.acraw"_s.arg(i), 44100));
    }
    FakeWriter fake;
    AudioChecksumResults dialog{fake.writer(), m_loader, tracks};
    QSignalSpy finished{&dialog, &AudioChecksumResults::scanFinished};
    dialog.startScan();
    ASSERT_TRUE(dialog.isScanning());
    button(dialog, u"Cancel"_s)->click();
    EXPECT_FALSE(dialog.isScanning());
    EXPECT_EQ(finished.count(), 1);
    EXPECT_TRUE(dialog.statusText().startsWith(u"Scan cancelled"_s)) << dialog.statusText().toStdString();
    EXPECT_LT(dialog.model()->rowCount(), 200);
    EXPECT_TRUE(button(dialog, u"Calculate && &Verify"_s)->isEnabled());
}

TEST_F(DialogFlowTest, ClosingDuringAScanIsSafe)
{
    TrackList tracks;
    for(int i{0}; i < 100; ++i) {
        tracks.push_back(makeFile(u"t%1.acraw"_s.arg(i), 44100));
    }
    FakeWriter fake;
    auto* dialog = new AudioChecksumResults{fake.writer(), m_loader, tracks};
    dialog->show();
    dialog->startScan();
    dialog->close();
    EXPECT_FALSE(dialog->isScanning());
    delete dialog;
    QCoreApplication::processEvents(); // queued scanner signals must not reach the deleted dialog
}

TEST_F(DialogFlowTest, WithoutAWriterSavingDoesNothing)
{
    AudioChecksumResults dialog{nullptr, m_loader, {makeFile(u"a.acraw"_s)}};
    scan(dialog);
    button(dialog, u"&Save Checksums to Tags"_s)->click();
    EXPECT_FALSE(dialog.isSaving());
}

} // namespace
} // namespace Fooyin::AudioChecksum
