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

// The results window with a scan of generated files and a stand-in library.

#include "signalgen.h"
#include "testdecoder.h"

#include "keyanalyzercsv.h"
#include "keyanalyzerdefs.h"
#include "keyanalyzerresults.h"

#include <gtest/gtest.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QHeaderView>
#include <QPromise>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>

#include <map>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer {
namespace {

using namespace TestSupport;

constexpr MusicalKey AMinor{9, false};

//! Stands in for the music library: records by ID, and every write request.
struct FakeLibrary
{
    std::map<int, Track> records;
    std::vector<Track> writes;
    bool fail{false};
    bool deferred{false};
    //! Like fooyin, which finishes a request before it updates its library.
    bool updateRecords{false};
    int cancels{0};
    std::vector<std::unique_ptr<QPromise<WriteResult>>> promises;

    TagAccess access()
    {
        return {.write         = [this](const Track& track) { return write(track); },
                .currentRecord = [this](const Track& track) {
                    const auto record = records.find(track.id());
                    return record == records.end() ? Track{} : record->second;
                }};
    }

    WriteRequest write(const Track& track)
    {
        writes.push_back(track);
        auto& promise = promises.emplace_back(std::make_unique<QPromise<WriteResult>>());
        promise->start();
        if(!deferred) {
            finish(fail ? WriteResult{.failed = 1} : WriteResult{.succeeded = 1});
            if(!fail && updateRecords) {
                records[track.id()] = track;
            }
        }
        return {.cancel = [this]() { ++cancels; }, .finished = promise->future()};
    }

    void finish(const WriteResult& result) const
    {
        promises.back()->addResult(result);
        promises.back()->finish();
    }
};

KeyTags tags(const QStringList& initialKey, const QStringList& key = {})
{
    return {.initialKey = initialKey, .key = key};
}

QPushButton* button(const QDialog& dialog, const QString& text)
{
    for(auto* candidate : dialog.findChildren<QPushButton*>()) {
        if(candidate->text() == text) {
            return candidate;
        }
    }
    ADD_FAILURE() << "no button " << text.toStdString();
    return nullptr;
}

QPushButton* saveButton(const QDialog& dialog)
{
    return button(dialog, u"&Save Key to Tags"_s);
}

void scan(KeyAnalyzerResults& dialog)
{
    QSignalSpy finished{&dialog, &KeyAnalyzerResults::scanFinished};
    dialog.startScan();
    ASSERT_TRUE(finished.wait(30000));
}

void save(KeyAnalyzerResults& dialog)
{
    saveButton(dialog)->click();
    // Not qWaitFor(): it sleeps between rounds, and every file takes one.
    const QDeadlineTimer deadline{10000};
    while(dialog.isSaving() && !deadline.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
    }
    ASSERT_FALSE(dialog.isSaving());
}

class DialogTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_dir.isValid());
        // Most tests compare keys with stored ones.
        KeyAnalyzerSettings{.skipExisting = false}.save();
    }

    //! A file with an A minor cadence and a library record holding @p stored.
    Track addFile(const QString& name, const KeyTags& stored = {})
    {
        const QString path = m_dir.filePath(name);
        const auto pcm     = toS16(m_audio);
        EXPECT_TRUE(writeRawFile<int16_t>(path, 22050, 1, SampleFormat::S16, pcm));
        Track track = makeTrack(path, 8000);
        track.setId(static_cast<int>(library.records.size()) + 1);
        track.setLibraryId(0);
        setTags(track, stored);
        library.records[track.id()] = track;
        return track;
    }

    static void setTags(Track& track, const KeyTags& stored)
    {
        if(!stored.initialKey.isEmpty()) {
            track.replaceExtraTag(QLatin1String{InitialKeyField}, stored.initialKey);
        }
        if(!stored.key.isEmpty()) {
            track.replaceExtraTag(QLatin1String{KeyField}, stored.key);
        }
    }

    std::unique_ptr<KeyAnalyzerResults> makeDialog(const TrackList& tracks)
    {
        return std::make_unique<KeyAnalyzerResults>(library.access(), m_loader, tracks);
    }

    FakeLibrary library;
    QTemporaryDir m_dir{QDir{QString::fromLatin1(KEYANALYZER_TEST_BINARY_DIR)}.filePath(u"tmp-XXXXXX"_s)};
    std::shared_ptr<AudioLoader> m_loader{makeWritableTestLoader()};
    std::vector<float> m_audio{cadence(AMinor, 22050, 8.0)};
};

TEST_F(DialogTest, LaidOutLikeTheBpmAnalyzer)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s)});
    EXPECT_EQ(dialog->statusText(), u"1 track(s) selected."_s);
    EXPECT_TRUE(dialog->saveInfoText().isEmpty());
    QStringList texts;
    for(const auto* child : dialog->findChildren<QPushButton*>()) {
        texts.append(child->text());
    }
    EXPECT_EQ(texts, (QStringList{u"&Analyze"_s, u"&Relative major/minor"_s, u"Export to &CSV…"_s,
                                  u"&Save Key to Tags"_s, u"Cancel"_s, u"Close"_s}));
    EXPECT_FALSE(saveButton(*dialog)->isEnabled());
    EXPECT_TRUE(dialog->findChild<QCheckBox*>()->isChecked());
    EXPECT_EQ(dialog->view()->horizontalHeader()->sortIndicatorOrder(), Qt::DescendingOrder);
}

TEST_F(DialogTest, SavesOnceAndFindsTheKeyAgain)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s), addFile(u"b.flac"_s)});
    scan(*dialog);
    EXPECT_TRUE(dialog->statusText().startsWith(u"Done in "_s));
    EXPECT_TRUE(dialog->statusText().endsWith(u" · 2 track(s) · 2 OK"_s)) << dialog->statusText().toStdString();
    EXPECT_EQ(dialog->saveInfoText(), u"Save writes 2 file(s)"_s);

    save(*dialog);
    ASSERT_EQ(library.writes.size(), 2U);
    for(const Track& written : library.writes) {
        EXPECT_EQ(keyTagsOf(written), tags({u"8A"_s}));
    }
    EXPECT_EQ(dialog->statusText(), u"Saved the key to 2 file(s). · 2 track(s) · 2 OK"_s);

    // The library still has the old records, but nothing is saved twice.
    EXPECT_FALSE(saveButton(*dialog)->isEnabled());
    EXPECT_TRUE(dialog->saveInfoText().isEmpty());
    save(*dialog);
    EXPECT_EQ(library.writes.size(), 2U);

    scan(*dialog);
    for(const KeyResult& result : dialog->model()->results()) {
        EXPECT_EQ(stateOf(result), KeyState::Unchanged);
    }
}

TEST_F(DialogTest, SavesToTheFieldsOfTheFormat)
{
    struct Case
    {
        QString name;
        KeyTags stored;
        std::optional<KeyTags> written;
    };
    const std::vector<Case> cases{
        {u"1.mp3"_s, tags({}), tags({u"8A"_s})},
        {u"2.mp3"_s, tags({u"8A"_s}, {u"9A"_s}), {}},
        {u"3.flac"_s, tags({u"8A"_s}, {u"9A"_s}), tags({u"8A"_s}, {u"8A"_s})},
        {u"4.flac"_s, tags({}, {u"8A"_s}), tags({u"8A"_s}, {u"8A"_s})},
        {u"5.flac"_s, tags({u"8A"_s}, {u"8A"_s}), {}},
        {u"6.mp3"_s, tags({u"Am"_s}), tags({u"8A"_s})},
        {u"7.mp3"_s, tags({}, {u"9A"_s}), tags({u"8A"_s}, {u"9A"_s})},
        {u"8.flac"_s, tags({u"1A"_s}), tags({u"8A"_s})},
    };
    TrackList tracks;
    std::map<QString, KeyTags> expected;
    for(const Case& file : cases) {
        tracks.push_back(addFile(file.name, file.stored));
        if(file.written) {
            expected[tracks.back().filepath()] = *file.written;
        }
    }
    const auto dialog = makeDialog(tracks);
    scan(*dialog);
    save(*dialog);
    std::map<QString, KeyTags> written;
    for(const Track& track : library.writes) {
        written[track.filepath()] = keyTagsOf(track);
    }
    EXPECT_EQ(written, expected);
    EXPECT_FALSE(saveButton(*dialog)->isEnabled());
}

TEST_F(DialogTest, BuildsTheRequestFromTheCurrentRecord)
{
    const Track added    = addFile(u"added.flac"_s);
    const Track removed  = addFile(u"removed.flac"_s, tags({u"9A"_s}, {u"9A"_s}));
    const Track finished = addFile(u"finished.flac"_s, tags({u"9A"_s}));
    const auto dialog    = makeDialog({added, removed, finished});
    scan(*dialog);
    EXPECT_EQ(dialog->saveInfoText(), u"Save writes 3 file(s)"_s);

    // Changed after the scan, without the window hearing about it.
    setTags(library.records[added.id()], tags({}, {u"1A"_s}));
    library.records[added.id()].setTitle(u"New title"_s);
    library.records[removed.id()].removeExtraTag(QLatin1String{KeyField});
    setTags(library.records[finished.id()], tags({u"8A"_s}));

    save(*dialog);
    ASSERT_EQ(library.writes.size(), 2U);
    std::map<int, Track> written;
    for(const Track& track : library.writes) {
        written[track.id()] = track;
    }
    EXPECT_EQ(keyTagsOf(written[added.id()]), tags({u"8A"_s}, {u"8A"_s}));
    EXPECT_EQ(written[added.id()].title(), u"New title"_s);
    EXPECT_EQ(keyTagsOf(written[removed.id()]), tags({u"8A"_s})) << "a removed KEY stays absent";
    EXPECT_TRUE(dialog->statusText().startsWith(u"Saved the key to 2 file(s). 1 changed elsewhere and left alone."_s))
        << dialog->statusText().toStdString();
    EXPECT_FALSE(saveButton(*dialog)->isEnabled());
}

TEST_F(DialogTest, FailedSavesCanBeRetriedWithTheCurrentRecord)
{
    const Track track = addFile(u"a.flac"_s);
    const auto dialog = makeDialog({track});
    dialog->show();
    scan(*dialog);
    library.fail = true;
    save(*dialog);
    EXPECT_EQ(stateOf(dialog->model()->resultAt(0)), KeyState::NotSaved);
    EXPECT_TRUE(dialog->statusText().startsWith(u"Saved the key to 0 file(s). 1 not saved"_s));
    EXPECT_TRUE(dialog->model()->resultAt(0).stored.isEmpty());
    const QAbstractItemView* view = dialog->view();
    EXPECT_GE(dialog->view()->columnWidth(0), view->sizeHintForColumn(0)) << "wide enough for the longer status";
    ASSERT_TRUE(saveButton(*dialog)->isEnabled());

    library.fail = false;
    setTags(library.records[track.id()], tags({}, {u"1A"_s}));
    save(*dialog);
    ASSERT_EQ(library.writes.size(), 2U);
    EXPECT_EQ(keyTagsOf(library.writes.back()), tags({u"8A"_s}, {u"8A"_s}));
    EXPECT_EQ(stateOf(dialog->model()->resultAt(0)), KeyState::Unchanged);
}

TEST_F(DialogTest, KeysRemovedEarlierNeedAReload)
{
    const Track track = addFile(u"a.mp3"_s, tags({u"9A"_s}));
    const auto dialog = makeDialog({track});
    scan(*dialog);
    library.records[track.id()].removeExtraTag(QLatin1String{InitialKeyField});
    dialog->onTracksMetadataChanged({library.records[track.id()]});
    EXPECT_EQ(stateOf(dialog->model()->resultAt(0)), KeyState::New);

    save(*dialog);
    EXPECT_TRUE(library.writes.empty());
    EXPECT_EQ(dialog->model()->resultAt(0).saveError,
              u"This key was removed earlier in this session. Use Reload tags from files, then save again."_s);
    EXPECT_TRUE(saveButton(*dialog)->isEnabled());

    // Reloading replaces the record by one without the marker.
    Track reloaded = makeTrack(track.filepath(), 8000);
    reloaded.setId(track.id());
    reloaded.setLibraryId(0);
    library.records[track.id()] = reloaded;
    dialog->onTracksMetadataChanged({reloaded});
    EXPECT_EQ(stateOf(dialog->model()->resultAt(0)), KeyState::New) << "the error is gone";
    save(*dialog);
    ASSERT_EQ(library.writes.size(), 1U);
    EXPECT_EQ(stateOf(dialog->model()->resultAt(0)), KeyState::Unchanged);
}

TEST_F(DialogTest, RefusesRecordsThatNoLongerMatch)
{
    const Track gone    = addFile(u"gone.mp3"_s);
    const Track renamed = addFile(u"renamed.mp3"_s);
    Track playlistOnly  = addFile(u"playlist.mp3"_s);
    library.records.erase(playlistOnly.id());
    playlistOnly.setId(-1);
    playlistOnly.setLibraryId(-1);
    const auto dialog = makeDialog({gone, renamed, playlistOnly});
    scan(*dialog);
    library.records.erase(gone.id());
    library.records[renamed.id()].setFilePath(u"/elsewhere/renamed.mp3"_s);
    save(*dialog);
    ASSERT_EQ(library.writes.size(), 1U);
    EXPECT_EQ(library.writes.front().filepath(), playlistOnly.filepath());
    EXPECT_TRUE(dialog->statusText().contains(u"2 not saved"_s)) << dialog->statusText().toStdString();
}

TEST_F(DialogTest, FollowsChangesMadeElsewhere)
{
    Track track       = addFile(u"a.flac"_s, tags({u"8A"_s}));
    const auto dialog = makeDialog({track});
    scan(*dialog);
    dialog->findChild<QComboBox*>()->setCurrentIndex(1); // changed or failed only
    EXPECT_EQ(dialog->filterModel()->rowCount(), 0);
    EXPECT_FALSE(saveButton(*dialog)->isEnabled());

    setTags(track, tags({}, {u"9A"_s}));
    dialog->onTracksMetadataChanged({track});
    EXPECT_TRUE(saveButton(*dialog)->isEnabled());
    EXPECT_EQ(dialog->filterModel()->rowCount(), 1);
    EXPECT_TRUE(dialog->statusText().endsWith(u"1 changed"_s));

    dialog->onTracksMetadataChanged({}); // fooyin does send this
    dialog->onTracksMetadataChanged({makeTrack(u"/other/file.flac"_s, 1000)});
    EXPECT_TRUE(saveButton(*dialog)->isEnabled());

    track.removeExtraTag(QLatin1String{KeyField});
    dialog->onTracksMetadataChanged({track});
    EXPECT_FALSE(saveButton(*dialog)->isEnabled());
    EXPECT_EQ(dialog->filterModel()->rowCount(), 0);
    EXPECT_TRUE(dialog->statusText().endsWith(u"1 OK"_s));
}

TEST_F(DialogTest, ChangesElsewhereKeepEditsAndSkips)
{
    KeyAnalyzerSettings{.skipExisting = true}.save();
    Track edited      = addFile(u"a.mp3"_s);
    Track skippedOne  = addFile(u"b.mp3"_s, tags({u"1A"_s}));
    const auto dialog = makeDialog({edited, skippedOne});
    scan(*dialog);
    dialog->view()->selectAll();
    button(*dialog, u"&Relative major/minor"_s)->click();

    setTags(edited, tags({u"8B"_s}));
    skippedOne.removeExtraTag(QLatin1String{InitialKeyField});
    dialog->onTracksMetadataChanged({edited, skippedOne});
    for(const KeyResult& result : dialog->model()->results()) {
        if(result.track.filepath() == edited.filepath()) {
            EXPECT_EQ(result.keyText(), u"8B"_s);
            EXPECT_EQ(stateOf(result), KeyState::Unchanged);
        }
        else {
            EXPECT_EQ(stateOf(result), KeyState::Skipped);
        }
    }
    EXPECT_FALSE(saveButton(*dialog)->isEnabled());
}

TEST_F(DialogTest, TagsChangedDuringAScanAreUsed)
{
    Track track       = addFile(u"a.flac"_s);
    const auto dialog = makeDialog({track});
    QSignalSpy finished{dialog.get(), &KeyAnalyzerResults::scanFinished};
    dialog->startScan();
    setTags(track, tags({u"8A"_s}));
    dialog->onTracksMetadataChanged({track}); // before the result arrives in this thread
    ASSERT_TRUE(finished.wait(30000));
    EXPECT_EQ(stateOf(dialog->model()->resultAt(0)), KeyState::Unchanged);
}

TEST_F(DialogTest, ManualChangesAreWhatGetsSaved)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s)});
    scan(*dialog);
    dialog->view()->selectRow(0);
    button(*dialog, u"&Relative major/minor"_s)->click();
    dialog->editSelectedKeys([](MusicalKey key) { return key.movedOnWheel(-1); });
    save(*dialog);
    ASSERT_EQ(library.writes.size(), 1U);
    EXPECT_EQ(keyTagsOf(library.writes.front()), tags({u"7B"_s}));
}

TEST_F(DialogTest, UsesTheSettingsFromTheStartOfTheScan)
{
    KeyAnalyzerSettings{.notation = KeyNotation::Traditional}.save();
    const auto dialog = makeDialog({addFile(u"a.mp3"_s), addFile(u"b.mp3"_s)});
    QSignalSpy finished{dialog.get(), &KeyAnalyzerResults::scanFinished};
    dialog->startScan();
    EXPECT_EQ(dialog->statusText(), u"Analysing 2 track(s) with 1 thread(s)…"_s);
    KeyAnalyzerSettings{.notation = KeyNotation::OpenKey}.save();
    ASSERT_TRUE(finished.wait(30000));
    save(*dialog);
    ASSERT_EQ(library.writes.size(), 2U);
    EXPECT_EQ(keyTagsOf(library.writes.front()), tags({u"Am"_s}));
    EXPECT_EQ(keyTagsOf(library.writes.back()), tags({u"Am"_s}));
}

// One visible change and 999 hidden notation conversions.
TEST_F(DialogTest, SaveCoversRowsHiddenByTheFilter)
{
    const auto fill = [](KeyAnalyzerResults& dialog) {
        QList<KeyResult> results;
        for(int i{0}; i < 1000; ++i) {
            KeyResult result;
            result.track = Track{u"/m/%1.mp3"_s.arg(i)};
            setTags(result.track, tags({i == 0 ? u"9A"_s : u"Am"_s}));
            result.stored = keyTagsOf(result.track);
            result.key    = AMinor;
            results.append(result);
        }
        dialog.model()->setResults(results);
        dialog.findChild<QComboBox*>()->setCurrentIndex(1);
    };

    const auto dialog = makeDialog({addFile(u"a.mp3"_s)});
    fill(*dialog);
    EXPECT_EQ(dialog->filterModel()->rowCount(), 1);
    EXPECT_EQ(dialog->saveInfoText(), u"Save writes 1000 file(s) (999 hidden by the filter, 999 notation only)"_s);
    auto* conversions = dialog->findChild<QCheckBox*>();
    conversions->setChecked(false);
    EXPECT_EQ(dialog->saveInfoText(), u"Save writes 1 file(s)"_s);
    save(*dialog);
    EXPECT_EQ(library.writes.size(), 1U);
    EXPECT_FALSE(saveButton(*dialog)->isEnabled());

    conversions->setChecked(true);
    EXPECT_EQ(dialog->saveInfoText(), u"Save writes 999 file(s) (999 hidden by the filter, 999 notation only)"_s);

    library.writes.clear();
    const auto second = makeDialog({addFile(u"b.mp3"_s)});
    fill(*second);
    save(*second);
    EXPECT_EQ(library.writes.size(), 1000U);
}

TEST_F(DialogTest, AScanTicksNotationConversionsAgain)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s, tags({u"Am"_s}))});
    auto* conversions = dialog->findChild<QCheckBox*>();
    conversions->setChecked(false);
    scan(*dialog);
    EXPECT_TRUE(conversions->isChecked());
    EXPECT_TRUE(dialog->statusText().endsWith(u"1 in other notation"_s)) << dialog->statusText().toStdString();
    EXPECT_TRUE(saveButton(*dialog)->isEnabled());
}

TEST_F(DialogTest, CancellingASaveStopsAfterTheRequestInFlight)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s), addFile(u"b.mp3"_s), addFile(u"c.mp3"_s)});
    scan(*dialog);
    library.deferred = true;
    saveButton(*dialog)->click();
    ASSERT_TRUE(dialog->isSaving());
    ASSERT_EQ(library.writes.size(), 1U);
    EXPECT_FALSE(dialog->findChild<QCheckBox*>()->isEnabled());

    button(*dialog, u"Cancel"_s)->click();
    EXPECT_EQ(library.cancels, 1);
    EXPECT_EQ(dialog->statusText(), u"Cancelling…"_s);
    library.finish({.state = WriteState::Cancelled});
    ASSERT_TRUE(QTest::qWaitFor([&] { return !dialog->isSaving(); }, 5000));
    EXPECT_EQ(library.writes.size(), 1U);
    EXPECT_TRUE(dialog->statusText().startsWith(u"Save cancelled (0 / 3 saved)."_s));
    EXPECT_TRUE(saveButton(*dialog)->isEnabled());
}

TEST_F(DialogTest, ARequestThatIsDroppedCountsAsFailed)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s)});
    scan(*dialog);
    library.deferred = true;
    saveButton(*dialog)->click();
    library.promises.clear(); // an unfinished promise cancels its future
    ASSERT_TRUE(QTest::qWaitFor([&] { return !dialog->isSaving(); }, 5000));
    EXPECT_EQ(stateOf(dialog->model()->resultAt(0)), KeyState::NotSaved);
}

TEST_F(DialogTest, ClosingDuringASaveIsSafe)
{
    auto dialog = makeDialog({addFile(u"a.mp3"_s), addFile(u"b.mp3"_s)});
    scan(*dialog);
    library.deferred = true;
    saveButton(*dialog)->click();
    dialog->show();
    dialog->close();
    EXPECT_EQ(library.cancels, 1);
    library.finish({.succeeded = 1});
    QCoreApplication::processEvents();
    EXPECT_EQ(library.writes.size(), 1U);
    dialog.reset();
    QCoreApplication::processEvents();
}

TEST_F(DialogTest, CancellingAParallelScanKeepsWhatWasAnalysed)
{
    KeyAnalyzerSettings{.concurrencyAuto = true}.save();
    TrackList tracks;
    for(int i{0}; i < 60; ++i) {
        tracks.push_back(addFile(u"%1.mp3"_s.arg(i)));
    }
    tracks.insert(tracks.begin() + 5, addFile(u"slow.keyblock"_s));
    const auto dialog = makeDialog(tracks);
    QSignalSpy finished{dialog.get(), &KeyAnalyzerResults::scanFinished};
    dialog->startScan();
    ASSERT_TRUE(QTest::qWaitFor([&] { return dialog->model()->rowCount() > 0; }, 10000));
    EXPECT_FALSE(saveButton(*dialog)->isEnabled());
    dialog->view()->selectRow(0);
    EXPECT_FALSE(saveButton(*dialog)->isEnabled()) << "selecting a row must not enable Save during a scan";
    button(*dialog, u"Cancel"_s)->click();
    EXPECT_FALSE(dialog->isScanning());
    EXPECT_EQ(finished.count(), 1);
    EXPECT_TRUE(dialog->statusText().startsWith(u"Scan cancelled · "_s));
    EXPECT_TRUE(saveButton(*dialog)->isEnabled());
    const int rows = dialog->model()->rowCount();
    QTest::qWait(50);
    EXPECT_EQ(dialog->model()->rowCount(), rows);
}

TEST_F(DialogTest, ClosingDuringAParallelScanIsSafe)
{
    KeyAnalyzerSettings{.concurrencyAuto = true}.save();
    TrackList tracks{addFile(u"slow.keyblock"_s)};
    for(int i{0}; i < 30; ++i) {
        tracks.push_back(addFile(u"%1.mp3"_s.arg(i)));
    }
    auto dialog = makeDialog(tracks);
    dialog->show();
    dialog->startScan();
    QTest::qWait(10);
    dialog->close();
    EXPECT_FALSE(dialog->isScanning());
    dialog.reset();
    QCoreApplication::processEvents();
}

TEST_F(DialogTest, ExportsTheVisibleRows)
{
    const auto dialog = makeDialog({addFile(u"a, b.mp3"_s, tags({u"9A"_s})), addFile(u"c.mp3"_s), addFile(u"d.fberr"_s)});
    scan(*dialog);
    const auto exported = [&] {
        const QString path = m_dir.filePath(u"out.csv"_s);
        EXPECT_TRUE(dialog->exportCsv(path).isEmpty());
        QFile file{path};
        EXPECT_TRUE(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        EXPECT_TRUE(bytes.startsWith("\xEF\xBB\xBF"));
        return QString::fromUtf8(bytes.mid(3)).split(u"\r\n"_s);
    };
    QStringList lines = exported();
    ASSERT_EQ(lines.size(), 5);
    EXPECT_EQ(lines.front(), u"Status,Path,Key,Stored key,Algorithm,Error"_s);
    const QString algorithm = algorithmName(DefaultAlgorithm);
    EXPECT_TRUE(lines.contains(u"Changed,\"%1\",8A,9A,%2,"_s.arg(m_dir.filePath(u"a, b.mp3"_s), algorithm)));
    EXPECT_TRUE(lines.contains(u"New,%1,8A,,%2,"_s.arg(m_dir.filePath(u"c.mp3"_s), algorithm)));
    EXPECT_TRUE(lines.contains(u"Error,%1,,,%2,Simulated decoder failure"_s.arg(m_dir.filePath(u"d.fberr"_s), algorithm)));

    dialog->findChild<QComboBox*>()->setCurrentIndex(1);
    lines = exported();
    EXPECT_EQ(lines.size(), 4) << "without the new key";
    EXPECT_FALSE(dialog->exportCsv(m_dir.filePath(u"missing/out.csv"_s)).isEmpty());
}

TEST_F(DialogTest, WithoutAccessToTheLibrarySavingDoesNothing)
{
    KeyAnalyzerResults dialog{{}, m_loader, {addFile(u"a.mp3"_s)}};
    scan(dialog);
    saveButton(dialog)->click();
    EXPECT_FALSE(dialog.isSaving());
}

TEST(Csv, EscapesFields)
{
    EXPECT_EQ(csvEscape(u"plain"_s), u"plain"_s);
    EXPECT_EQ(csvEscape(u"say \"hi\""_s), u"\"say \"\"hi\"\"\""_s);
    EXPECT_EQ(csvEscape(u"a\nb"_s), u"\"a\nb\""_s);
}

} // namespace
} // namespace Fooyin::KeyAnalyzer
