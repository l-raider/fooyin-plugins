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

#include "audiochecksumresults.h"

#include "audiochecksumcsv.h"
#include "audiochecksumdefs.h"
#include "audiochecksumresultsmodel.h"
#include "audiochecksumscanner.h"

#include <core/library/musiclibrary.h>

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFuture>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QTableView>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Fooyin::AudioChecksum {

namespace {

QString formatSeconds(std::chrono::milliseconds elapsed)
{
    return QString::number(static_cast<double>(elapsed.count()) / 1000.0, 'f', 1);
}

} // namespace

AudioChecksumResults::AudioChecksumResults(MetadataWriter writer, std::shared_ptr<AudioLoader> audioLoader,
                                           TrackList tracks, QWidget* parent)
    : QDialog{parent}
    , m_writer{std::move(writer)}
    , m_audioLoader{std::move(audioLoader)}
    , m_tracks{std::move(tracks)}
    , m_resultsView{new QTableView(this)}
    , m_resultsModel{new AudioChecksumResultsModel({}, this)}
    , m_proxyModel{new AudioChecksumFilterModel(this)}
    , m_status{new QLabel(this)}
    , m_progressBar{new QProgressBar(this)}
    , m_calcButton{new QPushButton(tr("Calculate && &Verify"), this)}
    , m_filter{new QComboBox(this)}
    , m_exportButton{new QPushButton(tr("Export to &CSV…"), this)}
    , m_saveButton{new QPushButton(tr("&Save Checksums to Tags"), this)}
    , m_cancelButton{new QPushButton(tr("Cancel"), this)}
    , m_closeButton{new QPushButton(tr("Close"), this)}
{
    setWindowTitle(tr("Audio Checksum"));
    setModal(false);

    m_proxyModel->setSourceModel(m_resultsModel);
    m_resultsView->setModel(m_proxyModel);
    m_resultsView->setSortingEnabled(true);
    m_resultsView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_resultsView->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_resultsView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_resultsView->setWordWrap(false);
    m_resultsView->verticalHeader()->hide();
    m_resultsView->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_resultsView->horizontalHeader()->setStretchLastSection(true);
    m_resultsView->sortByColumn(std::to_underlying(AudioChecksumResultsModel::Column::Status), Qt::DescendingOrder);

    m_filter->addItem(tr("Show: All"));
    m_filter->addItem(tr("Show: Problems only"));

    m_progressBar->setTextVisible(false);
    m_progressBar->setMaximumWidth(220);
    m_progressBar->setVisible(false);
    m_closeButton->setDefault(true);

    auto* statusRow = new QHBoxLayout;
    statusRow->addWidget(m_progressBar);
    statusRow->addWidget(m_status, 1);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(m_calcButton);
    buttons->addWidget(m_filter);
    buttons->addStretch();
    buttons->addWidget(m_exportButton);
    buttons->addWidget(m_saveButton);
    buttons->addWidget(m_cancelButton);
    buttons->addWidget(m_closeButton);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(m_resultsView, 1);
    layout->addLayout(statusRow);
    layout->addLayout(buttons);

    QObject::connect(m_calcButton, &QPushButton::clicked, this, &AudioChecksumResults::startScan);
    QObject::connect(m_exportButton, &QPushButton::clicked, this, &AudioChecksumResults::exportCsvInteractive);
    QObject::connect(m_saveButton, &QPushButton::clicked, this, &AudioChecksumResults::saveToTags);
    QObject::connect(m_cancelButton, &QPushButton::clicked, this, &AudioChecksumResults::cancelActive);
    QObject::connect(m_closeButton, &QPushButton::clicked, this, &QDialog::close);
    QObject::connect(m_filter, &QComboBox::currentIndexChanged, this,
                     [this](int index) { m_proxyModel->setProblemsOnly(index == 1); });
    QObject::connect(m_resultsView->selectionModel(), &QItemSelectionModel::selectionChanged, this,
                     &AudioChecksumResults::updateButtons);

    setupContextMenu();
    updateButtons();
    m_status->setText(tr("%1 track(s) selected.").arg(m_tracks.size()));
    resize(sizeHint());
}

AudioChecksumResultsModel* AudioChecksumResults::model() const
{
    return m_resultsModel;
}

AudioChecksumFilterModel* AudioChecksumResults::filterModel() const
{
    return m_proxyModel;
}

QTableView* AudioChecksumResults::view() const
{
    return m_resultsView;
}

QString AudioChecksumResults::statusText() const
{
    return m_status->text();
}

bool AudioChecksumResults::isScanning() const
{
    return m_scanning;
}

bool AudioChecksumResults::isSaving() const
{
    return m_saving;
}

void AudioChecksumResults::startScan()
{
    if(m_scanning || m_saving || m_tracks.empty()) {
        return;
    }

    m_scanning = true;
    m_done     = 0;
    m_resultsModel->setResults({});
    m_scanStart = std::chrono::steady_clock::now();

    m_scanner = new AudioChecksumScanner(m_audioLoader, this);
    QObject::connect(m_scanner, &AudioChecksumScanner::trackScanned, this, &AudioChecksumResults::onTrackScanned);
    QObject::connect(m_scanner, &AudioChecksumScanner::scanFinished, this, &AudioChecksumResults::onScanFinished);

    const auto settings = AudioChecksumSettings::load();
    m_tagField = settings.tagField;
    const int threads = settings.threadCount();
    m_progressBar->setRange(0, static_cast<int>(m_tracks.size()));
    m_progressBar->setValue(0);
    m_progressBar->setVisible(true);
    m_status->setText(tr("Checking %1 track(s) with %2 thread(s)…").arg(m_tracks.size()).arg(threads));
    m_scanner->scanTracks(m_tracks, settings);
    updateButtons();
}

void AudioChecksumResults::onTrackScanned(const ChecksumResult& result)
{
    m_resultsModel->appendResult(result);
    ++m_done;
    m_progressBar->setValue(m_done);
    m_status->setText(tr("Checked %1 / %2 · %3").arg(m_done).arg(m_tracks.size()).arg(m_resultsModel->summary()));
    if(m_done == 1) {
        m_resultsView->resizeColumnsToContents();
    }
}

void AudioChecksumResults::onScanFinished()
{
    m_scanning = false;
    if(m_scanner) {
        m_scanner->deleteLater();
        m_scanner = nullptr;
    }

    const auto elapsed
        = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - m_scanStart);
    m_progressBar->setVisible(false);
    m_resultsView->resizeColumnsToContents();
    m_status->setText(tr("Done in %1 s · %2").arg(formatSeconds(elapsed), m_resultsModel->summary()));
    if(!m_resultsView->selectionModel()->hasSelection() && m_proxyModel->rowCount() > 0) {
        m_resultsView->selectRow(0);
    }
    updateButtons();
    emit scanFinished();
}

void AudioChecksumResults::saveToTags()
{
    if(m_saving || m_scanning || !m_writer) {
        return;
    }

    QList<ChecksumResult> toSave = m_resultsModel->resultsToSave();
    if(toSave.isEmpty()) {
        return;
    }

    m_writeSkipped = m_resultsModel->nonWritableCount();

    m_writeQueue.clear();
    m_writeIndex = 0;
    m_savedPaths.clear();
    m_pathToHash.clear();
    m_writeFailed    = 0;
    m_writeCancelled = false;

    m_writeQueue.reserve(toSave.size());
    for(auto& result : toSave) {
        const QString path = result.track.uniqueFilepath();
        if(m_pathToHash.contains(path)) {
            continue;
        }
        m_pathToHash.insert(path, result.computedHash);
        m_writeQueue.push_back(result.track);
    }

    m_writeTotal = static_cast<int>(m_pathToHash.size());
    if(m_writeTotal <= 0) {
        return;
    }

    m_saving = true;
    m_progressBar->setRange(0, m_writeTotal);
    m_progressBar->setValue(0);
    m_progressBar->setVisible(true);
    m_status->setText(tr("Preparing to write %1 tag(s)…").arg(m_writeTotal));
    updateButtons();

    writeNextTag();
}

void AudioChecksumResults::writeNextTag()
{
    if(m_writeCancelled || m_writeIndex >= static_cast<qsizetype>(m_writeQueue.size())) {
        finishTagWrite();
        return;
    }

    // Fooyin reports only aggregate counts. A one-track request identifies
    // which result to mark saved even if another track fails or work is cancelled.
    const Track& track = m_writeQueue.at(m_writeIndex++);
    const QString path = track.uniqueFilepath();
    WriteRequest request = m_writer(track, m_tagField, m_pathToHash.value(path));
    m_writeCancel = request.cancel;

    request.finished.then(this, [this, path](const WriteResult& result) {
        m_writeCancel = nullptr;
        if(result.state == WriteState::Cancelled) {
            m_writeCancelled = true;
        }
        if(result.succeeded > 0) {
            m_savedPaths.insert(path);
        }
        else if(result.state == WriteState::Completed || result.failed > 0) {
            ++m_writeFailed;
        }

        m_progressBar->setValue(static_cast<int>(m_writeIndex));
        m_status->setText(tr("Writing tags %1 / %2…").arg(m_writeIndex).arg(m_writeTotal));
        QMetaObject::invokeMethod(this, &AudioChecksumResults::writeNextTag, Qt::QueuedConnection);
    });
}

void AudioChecksumResults::finishTagWrite()
{
    // Refresh m_tracks so the next run reads the stored hash.
    for(Track& track : m_tracks) {
        const QString trackKey = track.uniqueFilepath();
        const auto it          = m_pathToHash.constFind(trackKey);
        if(it != m_pathToHash.cend() && m_savedPaths.contains(trackKey)) {
            track.replaceExtraTag(m_tagField, it.value());
        }
    }

    m_resultsModel->markSaved(m_savedPaths);

    QString text;
    if(m_writeCancelled) {
        text = tr("Tag write cancelled (%1 / %2 saved).").arg(m_savedPaths.size()).arg(m_writeTotal);
    }
    else if(m_writeFailed == 0) {
        text = tr("Saved %1 tag(s) to %2.").arg(m_savedPaths.size()).arg(m_tagField);
    }
    else {
        text = tr("Saved %1 / %2 tag(s); %3 failed.").arg(m_savedPaths.size()).arg(m_writeTotal).arg(m_writeFailed);
        text += u' ' + failedTagWriteHint();
    }
    if(m_writeSkipped > 0) {
        text += u' ' + tr("Skipped %1 read-only track(s).").arg(m_writeSkipped);
    }
    m_status->setText(text);

    m_progressBar->setVisible(false);
    m_saving      = false;
    m_writeCancel = nullptr;
    m_writeQueue.clear();
    updateButtons();
}

QString AudioChecksumResults::exportCsv(const QString& path) const
{
    QList<ChecksumResult> rows;
    for(int row{0}; row < m_proxyModel->rowCount(); ++row) {
        rows.append(m_resultsModel->resultAt(m_proxyModel->mapToSource(m_proxyModel->index(row, 0)).row()));
    }
    return writeCsvFile(path, rows);
}

void AudioChecksumResults::exportCsvInteractive()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString path = QFileDialog::getSaveFileName(this, tr("Export to CSV"), QDir{dir}.filePath(u"audiochecksum.csv"_s),
                                                tr("CSV files (*.csv);;All files (*)"));
    if(path.isEmpty()) {
        return;
    }
    if(!path.endsWith(u".csv"_s, Qt::CaseInsensitive)) {
        // The file dialog only confirmed overwriting the name without the suffix.
        path += u".csv"_s;
        if(QFileInfo::exists(path)
           && QMessageBox::question(this, tr("Export to CSV"), tr("%1 already exists. Overwrite it?").arg(path))
                  != QMessageBox::Yes) {
            return;
        }
    }
    if(const QString error = exportCsv(path); !error.isEmpty()) {
        QMessageBox::warning(this, tr("Export to CSV"), tr("Could not write %1: %2").arg(path, error));
    }
    else {
        m_status->setText(tr("Exported %1 row(s) to %2.").arg(m_proxyModel->rowCount()).arg(QFileInfo{path}.fileName()));
    }
}

void AudioChecksumResults::cancelActive()
{
    if(m_scanning && m_scanner) {
        QObject::disconnect(m_scanner, nullptr, this, nullptr);
        m_scanner->close();
        m_scanner->deleteLater();
        m_scanner  = nullptr;
        m_scanning = false;
        m_progressBar->setVisible(false);
        m_status->setText(tr("Scan cancelled · %1").arg(m_resultsModel->summary()));
        emit scanFinished();
    }
    else if(m_saving) {
        m_writeCancelled = true;
        if(m_writeCancel) {
            m_writeCancel();
        }
        m_status->setText(tr("Cancelling…"));
    }
    updateButtons();
}

QList<int> AudioChecksumResults::selectedSourceRows() const
{
    QList<int> rows;
    for(const QModelIndex& index : m_resultsView->selectionModel()->selectedRows()) {
        rows.append(m_proxyModel->mapToSource(index).row());
    }
    return rows;
}

void AudioChecksumResults::updateButtons()
{
    const bool busy = m_scanning || m_saving;
    m_calcButton->setEnabled(!busy);
    m_cancelButton->setEnabled(m_scanning || (m_saving && !m_writeCancelled));
    m_saveButton->setEnabled(!busy && !m_resultsModel->resultsToSave().isEmpty());
    m_exportButton->setEnabled(!busy && m_resultsModel->rowCount() > 0);
}

void AudioChecksumResults::closeEvent(QCloseEvent* event)
{
    if(m_scanning && m_scanner) {
        // Disconnect first so the watcher's queued finished signal can't
        // reach onScanFinished after we null the pointer.
        QObject::disconnect(m_scanner, nullptr, this, nullptr);
        m_scanner->close();
        m_scanner->deleteLater();
        m_scanner  = nullptr;
        m_scanning = false;
    }
    if(m_saving) {
        // The dialog is closing (and will be deleted), so cancel the in-flight
        // tag write instead of losing track of it.
        m_writeCancelled = true;
        if(m_writeCancel) {
            m_writeCancel();
        }
        m_writeCancel = nullptr;
        m_saving      = false;
        m_writeQueue.clear();
    }
    QDialog::closeEvent(event);
}

void AudioChecksumResults::setupContextMenu()
{
    m_resultsView->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(m_resultsView, &QTableView::customContextMenuRequested, this, [this](const QPoint& pos) {
        if(!m_resultsView->indexAt(pos).isValid()) {
            return;
        }
        const QList<int> rows = selectedSourceRows();
        if(rows.isEmpty()) {
            return;
        }

        const auto collect = [this, rows](auto field) {
            QStringList values;
            for(const int row : rows) {
                const QString value = field(m_resultsModel->resultAt(row));
                if(!value.isEmpty() && !values.contains(value)) {
                    values.append(value);
                }
            }
            return values.join(u'\n');
        };
        const QString paths    = collect([](const ChecksumResult& r) { return r.track.filepath(); });
        const QString computed = collect([](const ChecksumResult& r) { return r.computedHash; });
        const QString stored   = collect([](const ChecksumResult& r) { return r.storedHash; });

        QMenu menu{this};
        auto* folder   = menu.addAction(tr("Open Containing Folder"));
        menu.addSeparator();
        auto* copyPath = menu.addAction(rows.size() > 1 ? tr("Copy File Paths") : tr("Copy File Path"));
        auto* copyComputed = menu.addAction(tr("Copy Computed Checksum"));
        auto* copyStored   = menu.addAction(tr("Copy Stored Checksum"));
        copyComputed->setEnabled(!computed.isEmpty());
        copyStored->setEnabled(!stored.isEmpty());

        QObject::connect(folder, &QAction::triggered, this, [this, rows]() {
            const QString dir = QFileInfo{m_resultsModel->resultAt(rows.constFirst()).track.filepath()}.absolutePath();
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
        });
        QObject::connect(copyPath, &QAction::triggered, this, [paths]() { QApplication::clipboard()->setText(paths); });
        QObject::connect(copyComputed, &QAction::triggered, this,
                         [computed]() { QApplication::clipboard()->setText(computed); });
        QObject::connect(copyStored, &QAction::triggered, this,
                         [stored]() { QApplication::clipboard()->setText(stored); });

        menu.exec(m_resultsView->viewport()->mapToGlobal(pos));
    });
}

QSize AudioChecksumResults::sizeHint() const
{
    return {1180, 640};
}

} // namespace Fooyin::AudioChecksum

#include "moc_audiochecksumresults.cpp"
