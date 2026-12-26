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

#pragma once

#include "genretaggerdefs.h"
#include "genretaggerresult.h"
#include "genretaggerresultsmodel.h"
#include "models/modelcatalogue.h"
#include "tags/genretagwriter.h"

#include <core/track.h>

#include <QDialog>
#include <QHash>
#include <QList>
#include <QMultiHash>
#include <QPointer>

#include <chrono>
#include <functional>
#include <memory>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QLabel;
class QMenu;
class QMessageBox;
class QProgressBar;
class QPushButton;
class QTableView;

namespace Fooyin {
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::GenreTagger {

class Classifier;
class GenreTaggerScanner;
class ModelStore;

/*!
 * Non-modal dialog for suggesting genre, style and mood of selected tracks and
 * writing them to their tags.
 *
 * Opens with an empty table. The user clicks "Analyze" to run the scan, which
 * first offers to download the models if they are missing; results populate the
 * table as each track is processed. The new values can be changed by hand; tags
 * are only written when "Save to Tags" is clicked.
 */
class GenreTaggerResults : public QDialog
{
    Q_OBJECT

public:
    GenreTaggerResults(TagAccess tags, std::shared_ptr<AudioLoader> audioLoader, ModelStore* models, TrackList tracks,
                       QWidget* parent = nullptr);
    ~GenreTaggerResults() override;

    //! For tests: analyses with @p classifier instead of the downloaded models.
    void setClassifier(std::shared_ptr<Classifier> classifier);

    [[nodiscard]] QSize sizeHint() const override;

    [[nodiscard]] GenreTaggerResultsModel* model() const;
    [[nodiscard]] GenreTaggerFilterModel* filterModel() const;
    [[nodiscard]] QTableView* view() const;
    [[nodiscard]] QString statusText() const;
    //! What Save would write, empty when that is nothing.
    [[nodiscard]] QString saveInfoText() const;
    [[nodiscard]] bool isScanning() const;
    [[nodiscard]] bool isSaving() const;
    //! True while a scan waits for its models.
    [[nodiscard]] bool isDownloading() const;

    //! Starts analysing the dialog's tracks, or offers to download the models that takes.
    void startScan();
    //! Writes the visible rows (in view order) to @p path; returns an error message, empty on success.
    [[nodiscard]] QString exportCsv(const QString& path) const;

    //! For MusicLibrary::tracksMetadataChanged: takes over tags that were changed elsewhere.
    void onTracksMetadataChanged(const TrackList& tracks);

signals:
    void scanFinished();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    //! Stores the choice and applies it to the results in the table.
    void setOverwrite(Field field, bool overwrite);
    void askForModels(const QList<ModelPack>& missing, const GenreTaggerSettings& settings);
    void downloadModels(const QList<ModelPack>& missing, const GenreTaggerSettings& settings);
    void onModelDownloadFinished(ModelPack pack, const QString& error);
    void updateDownloadProgress();
    void beginScan(const GenreTaggerSettings& settings);
    //! Shows the columns of the tags that are to be filled.
    void showFields(const PerField<bool>& fields);
    void onTrackScanned(GenreResult result);
    void onScanFinished();
    void stopScan();
    void saveToTags();
    void writeNextTag();
    void onTagWritten(const PreparedWrite& written, const WriteResult& result);
    void finishTagWrite();
    void exportCsvInteractive();
    void cancelActive();
    void setupContextMenu();
    //! Sets the first part of the status line; the counts follow it.
    void setHeadline(const QString& headline);
    //! Recomputes what Save would write, and everything that depends on the results.
    void updateSummary();
    void fitColumns();
    //! Widens the status column when a save or an edit brought a longer text.
    void fitStatusColumn();
    void updateButtons();
    void replaceTrack(const Track& track);
    [[nodiscard]] QList<int> selectedSourceRows() const;
    void addFieldMenu(QMenu& menu, Field field, const QList<int>& rows);

    TagAccess m_tags;
    std::shared_ptr<AudioLoader> m_audioLoader;
    ModelStore* m_models;
    std::shared_ptr<Classifier> m_classifier; //!< Keeps the models loaded until the window closes
    bool m_ownClassifier{false};
    TrackList m_tracks;
    QMultiHash<QString, size_t> m_trackIndexes; //!< trackIdentity() -> index in m_tracks
    GenreTaggerScanner* m_scanner{nullptr};

    QTableView* m_resultsView;
    GenreTaggerResultsModel* m_resultsModel;
    GenreTaggerFilterModel* m_proxyModel;
    QLabel* m_status;
    QLabel* m_saveInfo;
    QProgressBar* m_progressBar;
    QPushButton* m_analyzeButton;
    PerField<QCheckBox*> m_overwrite;
    QComboBox* m_filter;
    QPushButton* m_exportButton;
    QPushButton* m_saveButton;
    QPushButton* m_cancelButton;
    QPushButton* m_closeButton;

    PerField<bool> m_fields; //!< The tags of the last scan
    ExistingTags m_existingTags{ExistingTags::FillIn};
    QPointer<QMessageBox> m_question;
    QList<ModelPack> m_awaitedModels;       //!< Being downloaded for a scan
    GenreTaggerSettings m_settingsAfterDownload;

    QString m_headline;
    QString m_skippedHint;        //!< The headline that offers to analyse skipped tracks
    QString m_headlineBeforeHint; //!< Comes back when the hint no longer applies
    SavePlan m_savePlan;
    QHash<QString, Track> m_changedDuringScan; //!< Tracks changed elsewhere, by trackIdentity()

    QList<int> m_writeQueue; //!< Source rows; they stay valid because a save blocks scans
    qsizetype m_writeIndex{0};
    int m_writeSaved{0};
    int m_writeFailed{0};
    int m_writeUnneeded{0};
    int m_writeIncomplete{0};
    int m_writeReadOnly{0};
    bool m_writeCancelled{false};
    std::function<void()> m_writeCancel;

    std::chrono::steady_clock::time_point m_scanStart;
    int m_done{0};
    bool m_scanning{false};
    bool m_saving{false};
};

} // namespace Fooyin::GenreTagger
