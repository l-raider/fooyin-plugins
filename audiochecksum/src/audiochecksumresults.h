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

#pragma once

#include "audiochecksumresult.h"

#include <core/track.h>

#include <QDialog>
#include <QHash>
#include <QList>
#include <QSet>

#include <chrono>
#include <functional>
#include <memory>

class QCloseEvent;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QTableView;

#include <core/library/musiclibrary.h>

#include <functional>

namespace Fooyin {
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::AudioChecksum {

class AudioChecksumFilterModel;
class AudioChecksumResultsModel;
class AudioChecksumScanner;

//! Writes track metadata (MusicLibrary::writeTrackMetadata in production).
using MetadataWriter = std::function<WriteRequest(const TrackList&)>;

/*!
 * Non-modal dialog for computing and verifying audio checksums.
 *
 * Opens with an empty table. The user clicks "Calculate" or "Verify" to run
 * the scan; results populate the table when the scan completes.
 * "Save to Tags" is always visible and becomes enabled once there are
 * New or Mismatch results to write.
 */
class AudioChecksumResults : public QDialog
{
    Q_OBJECT

public:
    AudioChecksumResults(MetadataWriter writer,
                         std::shared_ptr<AudioLoader> audioLoader,
                         TrackList tracks,
                         QWidget* parent = nullptr);

    [[nodiscard]] QSize sizeHint() const override;

    [[nodiscard]] AudioChecksumResultsModel* model() const;
    [[nodiscard]] AudioChecksumFilterModel* filterModel() const;
    [[nodiscard]] QTableView* view() const;
    [[nodiscard]] QString statusText() const;
    [[nodiscard]] bool isScanning() const;
    [[nodiscard]] bool isSaving() const;

    //! Starts calculating the checksums of the dialog's tracks.
    void startScan();
    //! Writes the visible rows (in view order) to @p path; returns an error message, empty on success.
    [[nodiscard]] QString exportCsv(const QString& path) const;

signals:
    void scanFinished();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void onTrackScanned(const ChecksumResult& result);
    void onScanFinished();
    void saveToTags();
    void writeNextTag();
    void finishTagWrite();
    void exportCsvInteractive();
    void cancelActive();
    void setupContextMenu();
    void updateButtons();
    [[nodiscard]] QList<int> selectedSourceRows() const;

    MetadataWriter m_writer;
    std::shared_ptr<AudioLoader> m_audioLoader;
    TrackList m_tracks;
    AudioChecksumScanner* m_scanner{nullptr};

    QTableView* m_resultsView;
    AudioChecksumResultsModel* m_resultsModel;
    AudioChecksumFilterModel* m_proxyModel;
    QLabel* m_status;
    QProgressBar* m_progressBar;
    QPushButton* m_calcButton;
    QComboBox* m_filter;
    QPushButton* m_exportButton;
    QPushButton* m_saveButton;
    QPushButton* m_cancelButton;
    QPushButton* m_closeButton;

    std::function<void()> m_writeCancel;

    TrackList m_writeQueue;                  // tracks still to write (same order as before)
    qsizetype m_writeIndex{0};
    TrackList m_writeInFlightChunk;          // tracks of the write request in flight
    QString m_writeField;                    // tag field being written
    QHash<QString, QString> m_pathToHash;    // uniqueFilepath -> value
    QSet<QString> m_savedPaths;
    QSet<QString> m_processedPaths;
    int m_writeTotal{0};
    int m_writeSkipped{0};
    int m_writeSucceeded{0};
    int m_writeFailed{0};
    bool m_writeCancelled{false};

    std::chrono::steady_clock::time_point m_scanStart;
    int m_done{0};
    bool m_scanning{false};
    bool m_saving{false};
};

} // namespace Fooyin::AudioChecksum
