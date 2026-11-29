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

#pragma once

#include "fakebitratesettings.h"
#include "ui/tagwriter.h"

#include <core/track.h>

#include <QDialog>

#include <chrono>
#include <memory>

class QCheckBox;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QSplitter;
class QTableView;

namespace Fooyin {
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::FakeBitrate {

class FakeBitrateScanner;
class ResultsFilterModel;
class ResultsModel;
class SpectrogramController;
class SpectrogramWidget;
struct TrackResult;

/*!
 * Fake Bitrate Detector results dialog (layout "A").
 *
 * Results table on top, the selected row's spectrogram below in a splitter.
 * Scanning starts when the dialog opens; rows appear as tracks finish. The
 * verdict column's tooltip lists the evidence. Verdicts can be exported to
 * CSV and written to a configurable tag.
 */
class ResultsDialog : public QDialog
{
    Q_OBJECT

public:
    ResultsDialog(std::shared_ptr<AudioLoader> audioLoader, MetadataWriter writer, TrackList tracks,
                  QWidget* parent = nullptr);
    ~ResultsDialog() override;

    void startScan();
    [[nodiscard]] bool isScanning() const;
    [[nodiscard]] bool isSaving() const;

    [[nodiscard]] ResultsModel* model() const;
    [[nodiscard]] QTableView* view() const;
    [[nodiscard]] SpectrogramWidget* spectrogram() const;
    [[nodiscard]] SpectrogramController* spectrogramController() const;

    void saveToTags();
    void cancelActive();
    //! Exports the visible rows (in view order) to @p path; returns an error message or empty.
    [[nodiscard]] QString exportCsv(const QString& path) const;
    void openViewerForSelection();

    [[nodiscard]] QSize sizeHint() const override;

signals:
    void scanFinished();
    void saveFinished();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void onTrackScanned(const TrackResult& result);
    void onScanFinished();
    void onSaveFinished(const TagWriteSummary& summary);
    void showSelected();
    void setSpectrogramShown(bool shown);
    void setupContextMenu();
    void updateButtons();
    void exportCsvInteractive();
    [[nodiscard]] QList<int> selectedSourceRows() const;

    std::shared_ptr<AudioLoader> m_audioLoader;
    TrackList m_tracks;
    FakeBitrateSettings m_settings;

    ResultsModel* m_model;
    ResultsFilterModel* m_proxy;
    QTableView* m_view;
    QSplitter* m_splitter;
    SpectrogramWidget* m_spectrogram;
    SpectrogramController* m_controller;
    TagWriter* m_tagWriter;
    FakeBitrateScanner* m_scanner{nullptr};

    QLabel* m_status;
    QProgressBar* m_progress;
    QPushButton* m_analyzeButton;
    QPushButton* m_viewerButton;
    QCheckBox* m_spectrogramToggle;
    QComboBox* m_filter;
    QPushButton* m_exportButton;
    QPushButton* m_saveButton;
    QPushButton* m_cancelButton;
    QPushButton* m_closeButton;

    int m_done{0};
    std::chrono::steady_clock::time_point m_scanStart;
};

} // namespace Fooyin::FakeBitrate
