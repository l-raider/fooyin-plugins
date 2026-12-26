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

// The results window with a scan of generated files, a stand-in for the models and a stand-in library.

#include "testaudio.h"
#include "testdecoder.h"
#include "testfilemanager.h"

#include "genretaggerdefs.h"
#include "genretaggerresults.h"
#include "models/modelstore.h"
#include "tags/genretags.h"

#include <gtest/gtest.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QPromise>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>

#include <map>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {
namespace {

using namespace TestSupport;
using Column = GenreTaggerResultsModel::Column;

//! Stands in for the music library: records by ID, the files, and every write request.
struct FakeLibrary
{
    std::map<int, Track> records;
    std::map<QString, Track> files;
    std::vector<Track> writes;
    bool fail{false};
    bool deferred{false};
    int cancels{0};
    std::vector<std::unique_ptr<QPromise<WriteResult>>> promises;

    TagAccess access()
    {
        return {.write         = [this](const Track& track) { return write(track); },
                .currentRecord = [this](const Track& track) {
                    const auto record = records.find(track.id());
                    return record == records.end() ? Track{} : record->second;
                },
                .readFile = [this](const Track& track) { return files[track.filepath()]; }};
    }

    WriteRequest write(const Track& track)
    {
        writes.push_back(track);
        auto& promise = promises.emplace_back(std::make_unique<QPromise<WriteResult>>());
        promise->start();
        if(!deferred) {
            promise->addResult(fail ? WriteResult{.failed = 1} : WriteResult{.succeeded = 1});
            promise->finish();
            if(!fail) {
                records[track.id()]     = track;
                files[track.filepath()] = track;
            }
        }
        return {.cancel = [this]() { ++cancels; }, .finished = promise->future()};
    }
};

QPushButton* button(const QWidget& parent, const QString& text)
{
    for(auto* candidate : parent.findChildren<QPushButton*>()) {
        if(candidate->text() == text) {
            return candidate;
        }
    }
    ADD_FAILURE() << "no button " << text.toStdString();
    return nullptr;
}

void scan(GenreTaggerResults& dialog)
{
    QSignalSpy finished{&dialog, &GenreTaggerResults::scanFinished};
    dialog.startScan();
    ASSERT_TRUE(finished.wait(30000));
}

void save(GenreTaggerResults& dialog)
{
    button(dialog, u"&Save to Tags"_s)->click();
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
    //! An audio file and its library record holding @p stored.
    Track addFile(const QString& name, const PerField<QStringList>& stored = {})
    {
        const QString path = m_dir.filePath(name);
        EXPECT_TRUE(writeRawFile<int16_t>(path, 22050, 1, SampleFormat::S16, toS16(m_audio)));
        Track track = makeTrack(path, 4000);
        track.setId(static_cast<int>(library.records.size()) + 1);
        track.setLibraryId(0);
        track.setGenres(stored[Field::Genre]);
        for(const auto& [field, tag] : {std::pair{Field::Style, u"STYLE"_s}, std::pair{Field::Mood, u"MOOD"_s}}) {
            if(!stored[field].isEmpty()) {
                track.replaceExtraTag(tag, stored[field]);
            }
        }
        library.records[track.id()] = track;
        library.files[path]         = track;
        return track;
    }

    std::unique_ptr<GenreTaggerResults> makeDialog(const TrackList& tracks, bool withModels = true)
    {
        auto dialog = std::make_unique<GenreTaggerResults>(library.access(), m_loader, &m_models, tracks);
        if(withModels) {
            dialog->setClassifier(m_classifier);
        }
        return dialog;
    }

    static QString cell(const GenreTaggerResults& dialog, int row, Column column)
    {
        return dialog.model()->index(row, std::to_underlying(column)).data().toString();
    }

    FakeLibrary library;
    QTemporaryDir m_dir{QDir{QString::fromLatin1(GENRETAGGER_TEST_BINARY_DIR)}.filePath(u"tmp-XXXXXX"_s)};
    std::shared_ptr<AudioLoader> m_loader{makeWritableTestLoader()};
    std::shared_ptr<FakeClassifier> m_classifier{std::make_shared<FakeClassifier>()};
    ModelStore m_models{m_dir.filePath(u"models"_s), std::make_shared<QNetworkAccessManager>()};
    std::vector<float> m_audio{noise(22050, 4.0)};
};

TEST_F(DialogTest, StartsEmpty)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s)});
    EXPECT_EQ(dialog->statusText(), u"1 track(s) selected."_s);
    EXPECT_TRUE(dialog->saveInfoText().isEmpty());
    QStringList texts;
    for(const auto* child : dialog->findChildren<QPushButton*>()) {
        texts.append(child->text());
    }
    EXPECT_EQ(texts, (QStringList{u"&Analyze"_s, u"Export to &CSV…"_s, u"&Save to Tags"_s, u"Cancel"_s, u"Close"_s}));
    EXPECT_FALSE(button(*dialog, u"&Save to Tags"_s)->isEnabled());
}

TEST_F(DialogTest, SavesAllFieldsInOneRequest)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s), addFile(u"b.flac"_s, {{u"Rock"_s}, {}, {}})});
    scan(*dialog);
    EXPECT_TRUE(dialog->statusText().endsWith(u" · 2 track(s) · 2 new"_s)) << dialog->statusText().toStdString();
    EXPECT_EQ(dialog->saveInfoText(), u"Save writes 2 file(s)"_s);

    save(*dialog);
    ASSERT_EQ(library.writes.size(), 2U);
    std::map<int, PerField<QStringList>> written;
    for(const Track& track : library.writes) {
        written[track.id()] = storedTags(track);
    }
    const QStringList style{u"Deep House"_s, u"House"_s, u"Prog Rock"_s};
    const QStringList mood{u"Happy"_s, u"Party"_s};
    EXPECT_EQ(written[1], (PerField<QStringList>{{u"Deep House"_s, u"House"_s}, style, mood}));
    EXPECT_EQ(written[2], (PerField<QStringList>{{u"Rock"_s}, style, mood})) << "only what was missing";
    EXPECT_EQ(dialog->statusText(), u"Saved the tags of 2 file(s). · 2 track(s) · 2 unchanged"_s);
    EXPECT_FALSE(button(*dialog, u"&Save to Tags"_s)->isEnabled());

    // The next scan has nothing to do.
    m_classifier->calls = 0;
    scan(*dialog);
    EXPECT_EQ(m_classifier->calls, 0);
    EXPECT_EQ(cell(*dialog, 0, Column::Status), u"Skipped"_s);
}

TEST_F(DialogTest, OverwriteCanBeSwitchedInTheWindow)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s, {{u"Rock"_s}, {}, {}}),
                                    addFile(u"b.mp3"_s, {{u"Rock"_s}, {u"Rock"_s}, {u"Sad"_s}})});
    scan(*dialog);
    // The complete one needs no analysis and is done first, or not: two are worked on at once.
    const int row = cell(*dialog, 0, Column::Status) == u"Skipped"_s ? 1 : 0;
    EXPECT_EQ(cell(*dialog, 1 - row, Column::Status), u"Skipped"_s);
    EXPECT_EQ(cell(*dialog, row, Column::Genre), QString{});

    auto* genre = dialog->findChild<QCheckBox*>(u"genreOverwrite"_s);
    auto* mood  = dialog->findChild<QCheckBox*>(u"moodOverwrite"_s);
    ASSERT_TRUE(genre && mood && !genre->isChecked() && !mood->isChecked());
    genre->click();
    EXPECT_EQ(GenreTaggerSettings::load().overwrite, (PerField<bool>{true, false, false}));
    EXPECT_EQ(cell(*dialog, row, Column::Genre), u"Deep House; House"_s) << "at once, without another scan";
    EXPECT_EQ(cell(*dialog, row, Column::Status), u"Changed"_s);
    EXPECT_TRUE(dialog->statusText().contains(u"1 skipped track(s)"_s)) << dialog->statusText().toStdString();
    genre->click();
    EXPECT_EQ(cell(*dialog, row, Column::Genre), QString{});

    // Changed in the settings instead
    GenreTaggerSettings{.overwrite = {false, false, true}}.save();
    scan(*dialog);
    EXPECT_FALSE(genre->isChecked());
    EXPECT_TRUE(mood->isChecked());
    save(*dialog);
    for(const int id : {1, 2}) {
        EXPECT_EQ(library.records[id].genres(), QStringList{u"Rock"_s}) << "only the mood is overwritten";
        EXPECT_EQ(library.records[id].extraTag(u"MOOD"_s), (QStringList{u"Happy"_s, u"Party"_s}));
    }
    EXPECT_EQ(library.records[2].extraTag(u"STYLE"_s), QStringList{u"Rock"_s});
}

TEST_F(DialogTest, OverwriteUsesTheSwitchesOfThisScan)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s, {{u"Rock"_s}, {}, {}})});
    scan(*dialog);
    GenreTaggerSettings{.overwrite = {true, false, false}}.save();
    dialog->findChild<QCheckBox*>(u"moodOverwrite"_s)->click();
    EXPECT_FALSE(dialog->findChild<QCheckBox*>(u"genreOverwrite"_s)->isChecked());
    EXPECT_EQ(cell(*dialog, 0, Column::Genre), QString{});
    save(*dialog);
    EXPECT_EQ(library.records[1].genres(), QStringList{u"Rock"_s});
}

TEST_F(DialogTest, RejectedScanKeepsPreviousOverwriteSwitches)
{
    GenreTaggerSettings{.overwrite = {true, false, false}}.save();
    const auto dialog = makeDialog({addFile(u"a.mp3"_s, {{u"Rock"_s}, {}, {}})});
    scan(*dialog);
    GenreTaggerSettings{.fields = {false, false, false}}.save();
    dialog->startScan();
    EXPECT_TRUE(dialog->findChild<QCheckBox*>(u"genreOverwrite"_s)->isChecked());
    EXPECT_EQ(cell(*dialog, 0, Column::Genre), u"Deep House; House"_s);
}

TEST_F(DialogTest, TheHintAboutSkippedTracksGoesWithTheSwitch)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s, {{u"Rock"_s}, {u"Rock"_s}, {u"Sad"_s}})});
    scan(*dialog);
    const QString done = dialog->statusText();
    auto* genre        = dialog->findChild<QCheckBox*>(u"genreOverwrite"_s);
    auto* mood         = dialog->findChild<QCheckBox*>(u"moodOverwrite"_s);
    genre->click();
    mood->click();
    genre->click();
    EXPECT_TRUE(dialog->statusText().contains(u"1 skipped track(s)"_s)) << "the mood is still overwritten";
    mood->click();
    EXPECT_EQ(dialog->statusText(), done);
}

TEST_F(DialogTest, HidesTheColumnsOfDisabledFields)
{
    GenreTaggerSettings{.fields = {true, false, true}}.save();
    const auto dialog = makeDialog({addFile(u"a.mp3"_s)});
    scan(*dialog);
    const auto hidden = [&dialog](Column column) { return dialog->view()->isColumnHidden(std::to_underlying(column)); };
    EXPECT_TRUE(dialog->findChild<QCheckBox*>(u"styleOverwrite"_s)->isHidden());
    EXPECT_FALSE(dialog->findChild<QCheckBox*>(u"moodOverwrite"_s)->isHidden());
    EXPECT_FALSE(hidden(Column::Genre));
    EXPECT_TRUE(hidden(Column::Style));
    EXPECT_TRUE(hidden(Column::StoredStyle));
    EXPECT_FALSE(hidden(Column::StoredMood));
    save(*dialog);
    EXPECT_FALSE(library.writes.at(0).hasExtraTag(u"STYLE"_s));

    GenreTaggerSettings{.fields = {false, false, false}}.save();
    dialog->startScan();
    EXPECT_FALSE(dialog->isScanning());
    EXPECT_TRUE(dialog->statusText().contains(u"switched off"_s));
}

TEST_F(DialogTest, CellsAreEditedInPlace)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s)});
    dialog->show();
    scan(*dialog);
    const auto edit = [&dialog](const QString& text) {
        const QModelIndex index = dialog->filterModel()->index(0, std::to_underlying(Column::Genre));
        dialog->view()->setCurrentIndex(index);
        dialog->view()->edit(index);
        auto* editor = dialog->view()->findChild<QLineEdit*>();
        ASSERT_TRUE(editor);
        editor->setText(text);
        QTest::keyClick(editor, Qt::Key_Return);
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    };
    edit(u"uk garage"_s);
    EXPECT_EQ(cell(*dialog, 0, Column::Genre), u"UK Garage"_s);
    edit(u"No such genre"_s);
    EXPECT_EQ(cell(*dialog, 0, Column::Genre), u"UK Garage"_s);
    EXPECT_TRUE(dialog->statusText().contains(u"No such genre"_s)) << "says why";
    save(*dialog);
    EXPECT_EQ(library.writes.at(0).genres(), QStringList{u"UK Garage"_s});
}

// A second Enter after editing a cell must not close the window.
TEST_F(DialogTest, EnterInTheTableDoesNotPressAButton)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s)});
    dialog->show();
    scan(*dialog);
    dialog->view()->setFocus();
    QTest::keyClick(dialog->view(), Qt::Key_Return);
    QCoreApplication::processEvents();
    EXPECT_TRUE(dialog->isVisible());
    EXPECT_FALSE(dialog->isScanning());
}

TEST_F(DialogTest, FailedSavesCanBeRetried)
{
    const Track track = addFile(u"a.flac"_s);
    const auto dialog = makeDialog({track, addFile(u"b.flac"_s)});
    scan(*dialog);

    // One was changed by another program, the other cannot be written.
    library.files[track.filepath()].setGenres({u"Techno"_s});
    library.fail = true;
    save(*dialog);
    EXPECT_EQ(library.writes.size(), 1U);
    EXPECT_TRUE(dialog->statusText().startsWith(u"Saved the tags of 0 file(s). 2 not saved"_s))
        << dialog->statusText().toStdString();
    EXPECT_EQ(cell(*dialog, 0, Column::Status), u"Not saved"_s);

    // "Reload tags from files" updates the record; its genre is not missing any more.
    library.fail                = false;
    library.records[track.id()] = library.files[track.filepath()];
    dialog->onTracksMetadataChanged({library.records[track.id()]});
    save(*dialog);
    EXPECT_EQ(library.writes.size(), 3U);
    EXPECT_EQ(library.records[track.id()].genres(), QStringList{u"Techno"_s});
    EXPECT_TRUE(library.records[track.id()].hasExtraTag(u"STYLE"_s));
    EXPECT_TRUE(dialog->saveInfoText().isEmpty());
}

TEST_F(DialogTest, Id3v23IsMentioned)
{
    FySettings{}.setValue(u"Tagging/Id3v2WriteVersion"_s, 3);
    const auto dialog = makeDialog({addFile(u"a.mp3"_s)});
    scan(*dialog);
    save(*dialog);
    EXPECT_EQ(library.writes.at(0).genres(), QStringList{u"Deep House"_s});
    EXPECT_TRUE(dialog->statusText().contains(u"ID3v2.3"_s)) << dialog->statusText().toStdString();
    EXPECT_TRUE(dialog->saveInfoText().isEmpty()) << "what was left out is not offered again";
}

TEST_F(DialogTest, ChangesDuringAScanAreTakenOver)
{
    const Track track = addFile(u"a.flac"_s);
    const auto dialog = makeDialog({track});
    QSignalSpy finished{dialog.get(), &GenreTaggerResults::scanFinished};
    dialog->startScan();
    Track changed = track;
    changed.setGenres({u"Rock"_s});
    dialog->onTracksMetadataChanged({changed});
    ASSERT_TRUE(finished.wait(30000));
    EXPECT_EQ(cell(*dialog, 0, Column::StoredGenre), u"Rock"_s);
}

TEST_F(DialogTest, ScansAndSavesCanBeCancelled)
{
    const auto dialog = makeDialog({addFile(u"a.block"_s), addFile(u"b.flac"_s)});
    dialog->startScan();
    EXPECT_TRUE(dialog->isScanning());
    button(*dialog, u"Cancel"_s)->click();
    EXPECT_FALSE(dialog->isScanning());
    EXPECT_TRUE(dialog->statusText().startsWith(u"Scan cancelled"_s));

    const auto second = makeDialog({addFile(u"c.flac"_s), addFile(u"d.flac"_s)});
    scan(*second);
    library.deferred = true;
    button(*second, u"&Save to Tags"_s)->click();
    EXPECT_TRUE(second->isSaving());
    EXPECT_EQ(second->view()->editTriggers(), QAbstractItemView::NoEditTriggers);
    button(*second, u"Cancel"_s)->click();
    EXPECT_EQ(library.cancels, 1);
    library.promises.back()->addResult(WriteResult{.state = WriteState::Cancelled});
    library.promises.back()->finish();
    EXPECT_TRUE(QTest::qWaitFor([&] { return !second->isSaving(); }));
    EXPECT_EQ(library.writes.size(), 1U);
}

TEST_F(DialogTest, ClosingStopsEverything)
{
    const int before = RawTestDecoder::instances;
    {
        const auto dialog = makeDialog({addFile(u"a.block"_s), addFile(u"b.block"_s)});
        dialog->show();
        dialog->startScan();
        dialog->close();
        EXPECT_FALSE(dialog->isScanning());
    }
    EXPECT_EQ(RawTestDecoder::instances, before);
    EXPECT_EQ(m_models.remove(ModelPack::Effnet), QString{}) << "the models are free again";
}

// Escape hides and deletes the window without a close event.
TEST_F(DialogTest, EscapeDuringASaveCancelsIt)
{
    library.deferred = true;
    auto* dialog     = makeDialog({addFile(u"a.flac"_s)}).release();
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
    scan(*dialog);
    button(*dialog, u"&Save to Tags"_s)->click();
    ASSERT_TRUE(dialog->isSaving());
    const QPointer<GenreTaggerResults> window{dialog};
    QTest::keyClick(dialog, Qt::Key_Escape);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT_FALSE(window);
    EXPECT_EQ(library.cancels, 1);
    QCoreApplication::processEvents();
}

TEST_F(DialogTest, OffersToDownloadMissingModels)
{
    const auto dialog = makeDialog({addFile(u"a.mp3"_s)}, false);
    const auto ask    = [&dialog]() {
        dialog->startScan();
        auto* question = dialog->findChild<QMessageBox*>();
        EXPECT_TRUE(question);
        return question;
    };
    const auto close = [](QMessageBox* question, const QString& text) {
        button(*question, text)->click();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    };

    auto* question = ask();
    ASSERT_TRUE(question);
    EXPECT_FALSE(dialog->isScanning());
    EXPECT_TRUE(question->text().contains(u"Discogs-EffNet"_s));
    EXPECT_TRUE(question->informativeText().contains(u"CC BY-NC-SA 4.0"_s));
    const QString folder = m_dir.filePath(u"models"_s);
    EXPECT_TRUE(question->informativeText().contains(folder)) << "says where they go";
    FileManager manager;
    for(auto* label : question->findChildren<QLabel*>()) {
        if(label->text().contains(folder)) {
            emit label->linkActivated({});
        }
    }
    EXPECT_EQ(manager.opened, QList<QUrl>{QUrl::fromLocalFile(folder)});
    EXPECT_EQ(question->buttons().size(), 2) << "nothing can be done without that model";
    question->button(QMessageBox::Cancel)->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT_FALSE(dialog->isScanning());

    // With only the moods missing, the rest can be done without them.
    ASSERT_TRUE(QDir{}.mkpath(m_dir.filePath(u"models"_s)));
    const ModelFile effnet = m_models.info(ModelPack::Effnet).files.constFirst();
    QFile file{m_dir.filePath(u"models/"_s + effnet.name)};
    ASSERT_TRUE(file.open(QIODevice::WriteOnly) && file.resize(effnet.size));
    file.close();
    question = ask();
    ASSERT_TRUE(question);
    EXPECT_EQ(question->buttons().size(), 3);
    QSignalSpy finished{dialog.get(), &GenreTaggerResults::scanFinished};
    close(question, u"Continue Without Mood"_s);
    EXPECT_TRUE(dialog->isScanning());
    EXPECT_TRUE(dialog->view()->isColumnHidden(std::to_underlying(Column::Mood)));
    ASSERT_TRUE(finished.wait(30000));
    EXPECT_EQ(cell(*dialog, 0, Column::Status), u"Error"_s) << "the file is no real model";
}

} // namespace
} // namespace Fooyin::GenreTagger
