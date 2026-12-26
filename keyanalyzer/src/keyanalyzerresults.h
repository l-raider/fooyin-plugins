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

#pragma once

#include "keyanalyzerresult.h"
#include "keyanalyzerresultsmodel.h"
#include "keytagwriter.h"

#include <core/track.h>

#include <QDialog>
#include <QHash>
#include <QList>
#include <QMultiHash>

#include <chrono>
#include <functional>
#include <memory>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QTableView;

namespace Fooyin {
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::KeyAnalyzer {

class KeyAnalyzerScanner;

/*!
 * Non-modal dialog for detecting the keys of selected tracks and writing them
 * to their tags.
 *
 * Opens with an empty table. The user clicks "Analyze" to run the scan;
 * results populate the table as each track is processed. The key can be
 * changed by hand; tags are only written when "Save Key to Tags" is clicked.
 */
class KeyAnalyzerResults : public QDialog
{
    Q_OBJECT

public:
    KeyAnalyzerResults(TagAccess tags, std::shared_ptr<AudioLoader> audioLoader, TrackList tracks,
                       QWidget* parent = nullptr);

    [[nodiscard]] QSize sizeHint() const override;

    [[nodiscard]] KeyAnalyzerResultsModel* model() const;
    [[nodiscard]] KeyAnalyzerFilterModel* filterModel() const;
    [[nodiscard]] QTableView* view() const;
    [[nodiscard]] QString statusText() const;
    //! What Save would write, empty when that is nothing.
    [[nodiscard]] QString saveInfoText() const;
    [[nodiscard]] bool isScanning() const;
    [[nodiscard]] bool isSaving() const;

    //! Starts analysing the dialog's tracks.
    void startScan();
    //! Replaces the keys of the selected rows by @p edit of them.
    void editSelectedKeys(const std::function<MusicalKey(MusicalKey)>& edit);
    //! Writes the visible rows (in view order) to @p path; returns an error message, empty on success.
    [[nodiscard]] QString exportCsv(const QString& path) const;

    //! For MusicLibrary::tracksMetadataChanged: takes over tags that were changed elsewhere.
    void onTracksMetadataChanged(const TrackList& tracks);

signals:
    void scanFinished();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void onTrackScanned(KeyResult result);
    void onScanFinished();
    void stopScan();
    void saveToTags();
    void writeNextTag();
    void onTagWritten(const Track& track, const WriteResult& result);
    void finishTagWrite();
    void exportCsvInteractive();
    void cancelActive();
    void setupContextMenu();
    //! Sets the first part of the status line; the counts follow it.
    void setHeadline(const QString& headline);
    //! Recomputes what Save would write, and everything that depends on the results.
    void updateSummary();
    //! Widens the status column when a save or an edit brought a longer text.
    void fitStatusColumn();
    void updateButtons();
    void replaceTrack(const Track& track);
    [[nodiscard]] QList<int> selectedSourceRows() const;

    TagAccess m_tags;
    std::shared_ptr<AudioLoader> m_audioLoader;
    TrackList m_tracks;
    QMultiHash<QString, size_t> m_trackIndexes; //!< trackIdentity() -> index in m_tracks
    KeyAnalyzerScanner* m_scanner{nullptr};

    QTableView* m_resultsView;
    KeyAnalyzerResultsModel* m_resultsModel;
    KeyAnalyzerFilterModel* m_proxyModel;
    QLabel* m_status;
    QLabel* m_saveInfo;
    QProgressBar* m_progressBar;
    QPushButton* m_analyzeButton;
    QPushButton* m_relativeButton;
    QComboBox* m_filter;
    QCheckBox* m_conversions;
    QPushButton* m_exportButton;
    QPushButton* m_saveButton;
    QPushButton* m_cancelButton;
    QPushButton* m_closeButton;

    QString m_headline;
    SavePlan m_savePlan;
    QHash<QString, Track> m_changedDuringScan; //!< Tracks changed elsewhere, by trackIdentity()

    QList<int> m_writeQueue; //!< Source rows; they stay valid because a save blocks scans
    qsizetype m_writeIndex{0};
    int m_writeSaved{0};
    int m_writeFailed{0};
    int m_writeUnneeded{0};
    int m_writeReadOnly{0};
    bool m_writeCancelled{false};
    std::function<void()> m_writeCancel;

    std::chrono::steady_clock::time_point m_scanStart;
    int m_done{0};
    bool m_scanning{false};
    bool m_saving{false};
};

} // namespace Fooyin::KeyAnalyzer
