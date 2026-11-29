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

#include "bpmanalyzerresults.h"

#include "bpmanalyzercsv.h"
#include "bpmanalyzerdefs.h"
#include "bpmanalyzerresultsmodel.h"
#include "bpmanalyzerscanner.h"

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

namespace Fooyin::BpmAnalyzer {

namespace {

// Tracks per write request. Batching keeps per-item progress visible while
// avoiding one whole-library metadata commit in fooyin per saved track.
constexpr qsizetype WriteChunkSize = 16;

QString formatSeconds(std::chrono::milliseconds elapsed)
{
    return QString::number(static_cast<double>(elapsed.count()) / 1000.0, 'f', 1);
}

} // namespace

BpmAnalyzerResults::BpmAnalyzerResults(MetadataWriter writer, std::shared_ptr<AudioLoader> audioLoader,
                                       TrackList tracks, QWidget* parent)
    : QDialog{parent}
    , m_writer{std::move(writer)}
    , m_audioLoader{std::move(audioLoader)}
    , m_tracks{std::move(tracks)}
    , m_resultsView{new QTableView(this)}
    , m_resultsModel{new BpmAnalyzerResultsModel({}, this)}
    , m_proxyModel{new BpmAnalyzerFilterModel(this)}
    , m_status{new QLabel(this)}
    , m_progressBar{new QProgressBar(this)}
    , m_analyzeButton{new QPushButton(tr("&Analyze"), this)}
    , m_doubleBpmButton{new QPushButton(tr("×2 &Double BPM"), this)}
    , m_halveBpmButton{new QPushButton(tr("½ &Halve BPM"), this)}
    , m_filter{new QComboBox(this)}
    , m_exportButton{new QPushButton(tr("Export to &CSV…"), this)}
    , m_saveButton{new QPushButton(tr("&Save BPM to Tags"), this)}
    , m_cancelButton{new QPushButton(tr("Cancel"), this)}
    , m_closeButton{new QPushButton(tr("Close"), this)}
{
    setWindowTitle(tr("BPM Analyzer"));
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
    m_resultsView->sortByColumn(std::to_underlying(BpmAnalyzerResultsModel::Column::Status), Qt::DescendingOrder);

    m_filter->addItem(tr("Show: All"));
    m_filter->addItem(tr("Show: Changed or failed only"));

    m_progressBar->setTextVisible(false);
    m_progressBar->setMaximumWidth(220);
    m_progressBar->setVisible(false);
    m_closeButton->setDefault(true);

    auto* statusRow = new QHBoxLayout;
    statusRow->addWidget(m_progressBar);
    statusRow->addWidget(m_status, 1);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(m_analyzeButton);
    buttons->addWidget(m_doubleBpmButton);
    buttons->addWidget(m_halveBpmButton);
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

    QObject::connect(m_analyzeButton, &QPushButton::clicked, this, &BpmAnalyzerResults::startScan);
    QObject::connect(m_doubleBpmButton, &QPushButton::clicked, this, [this]() { scaleSelectedBpm(2.0F); });
    QObject::connect(m_halveBpmButton, &QPushButton::clicked, this, [this]() { scaleSelectedBpm(0.5F); });
    QObject::connect(m_exportButton, &QPushButton::clicked, this, &BpmAnalyzerResults::exportCsvInteractive);
    QObject::connect(m_saveButton, &QPushButton::clicked, this, &BpmAnalyzerResults::saveToTags);
    QObject::connect(m_cancelButton, &QPushButton::clicked, this, &BpmAnalyzerResults::cancelActive);
    QObject::connect(m_closeButton, &QPushButton::clicked, this, &QDialog::close);
    QObject::connect(m_filter, &QComboBox::currentIndexChanged, this,
                     [this](int index) { m_proxyModel->setChangedOnly(index == 1); });
    QObject::connect(m_resultsView->selectionModel(), &QItemSelectionModel::selectionChanged, this,
                     &BpmAnalyzerResults::updateButtons);

    setupContextMenu();
    updateButtons();
    m_status->setText(tr("%1 track(s) selected.").arg(m_tracks.size()));
    resize(sizeHint());
}

BpmAnalyzerResultsModel* BpmAnalyzerResults::model() const
{
    return m_resultsModel;
}

BpmAnalyzerFilterModel* BpmAnalyzerResults::filterModel() const
{
    return m_proxyModel;
}

QTableView* BpmAnalyzerResults::view() const
{
    return m_resultsView;
}

QString BpmAnalyzerResults::statusText() const
{
    return m_status->text();
}

bool BpmAnalyzerResults::isScanning() const
{
    return m_scanning;
}

bool BpmAnalyzerResults::isSaving() const
{
    return m_saving;
}

void BpmAnalyzerResults::startScan()
{
    if(m_scanning || m_saving || m_tracks.empty()) {
        return;
    }

    m_scanning = true;
    m_done     = 0;
    m_resultsModel->setResults({});
    m_scanStart = std::chrono::steady_clock::now();

    m_scanner = new BpmAnalyzerScanner(m_audioLoader, this);
    QObject::connect(m_scanner, &BpmAnalyzerScanner::trackScanned, this, &BpmAnalyzerResults::onTrackScanned);
    QObject::connect(m_scanner, &BpmAnalyzerScanner::scanFinished, this, &BpmAnalyzerResults::onScanFinished);

    const int threads = BpmAnalyzerSettings::load().threadCount();
    m_progressBar->setRange(0, static_cast<int>(m_tracks.size()));
    m_progressBar->setValue(0);
    m_progressBar->setVisible(true);
    m_status->setText(tr("Analysing %1 track(s) with %2 thread(s)…").arg(m_tracks.size()).arg(threads));
    m_scanner->scanTracks(m_tracks);
    updateButtons();
}

void BpmAnalyzerResults::onTrackScanned(const BpmResult& result)
{
    m_resultsModel->appendResult(result);
    ++m_done;
    m_progressBar->setValue(m_done);
    m_status->setText(tr("Analysed %1 / %2 · %3").arg(m_done).arg(m_tracks.size()).arg(m_resultsModel->summary()));
    if(m_done == 1) {
        m_resultsView->resizeColumnsToContents();
    }
}

void BpmAnalyzerResults::onScanFinished()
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

void BpmAnalyzerResults::scaleSelectedBpm(float factor)
{
    const QList<int> rows = selectedSourceRows();
    if(rows.isEmpty() || m_saving) {
        return;
    }
    m_resultsModel->scaleBpm(rows, factor);
    updateButtons();
}

void BpmAnalyzerResults::saveToTags()
{
    if(m_saving || m_scanning || !m_writer) {
        return;
    }

    QList<BpmResult> toSave = m_resultsModel->resultsToSave();
    if(toSave.isEmpty()) {
        return;
    }

    m_writeField   = QLatin1String{BpmTagField};
    m_writeSkipped = m_resultsModel->nonWritableCount();

    m_writeQueue.clear();
    m_writeIndex = 0;
    m_savedPaths.clear();
    m_processedPaths.clear();
    m_pathToBpm.clear();
    m_writeSucceeded = 0;
    m_writeFailed    = 0;
    m_writeCancelled = false;

    m_writeQueue.reserve(toSave.size());
    for(auto& result : toSave) {
        result.track.replaceExtraTag(m_writeField, result.analyzedBpm);
        m_pathToBpm.insert(result.track.uniqueFilepath(), result.analyzedBpm);
        m_writeQueue.push_back(result.track);
    }

    m_writeTotal = static_cast<int>(m_pathToBpm.size());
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

void BpmAnalyzerResults::writeNextTag()
{
    if(m_writeCancelled || m_writeIndex >= static_cast<qsizetype>(m_writeQueue.size())) {
        finishTagWrite();
        return;
    }

    const qsizetype chunkEnd =
        std::min(m_writeIndex + WriteChunkSize, static_cast<qsizetype>(m_writeQueue.size()));

    m_writeInFlightChunk.clear();
    m_writeInFlightChunk.reserve(static_cast<size_t>(chunkEnd - m_writeIndex));
    for(qsizetype i{m_writeIndex}; i < chunkEnd; ++i)
        m_writeInFlightChunk.push_back(m_writeQueue.at(i));
    m_writeIndex = chunkEnd;

    WriteRequest request = m_writer(m_writeInFlightChunk);
    m_writeCancel = request.cancel;

    // Same pattern as fooyin's PropertiesWriteProgress (propertiesdialog.cpp:141):
    // `then` with a context object delivers on the main thread and auto-disconnects
    // if the dialog is destroyed.
    request.finished.then(this, [this](const WriteResult& result) {
        if(result.state == WriteState::Cancelled)
            m_writeCancelled = true;

        m_writeSucceeded += result.succeeded;
        m_writeFailed    += result.failed;

        // The per-request result is authoritative; a chunk that completed with
        // no failures was fully saved even if cancellation was requested while
        // it was in flight.
        const bool chunkSaved = result.failed == 0 && result.state == WriteState::Completed;
        for(const Track& track : m_writeInFlightChunk) {
            const QString path = track.uniqueFilepath();
            m_processedPaths.insert(path);
            if(chunkSaved)
                m_savedPaths.insert(path);
        }

        m_progressBar->setValue(static_cast<int>(m_processedPaths.size()));
        m_status->setText(tr("Writing tags %1 / %2…")
                              .arg(static_cast<int>(m_processedPaths.size()))
                              .arg(m_writeTotal));

        // Queued hop avoids unbounded recursion when the future was already
        // finished (currently-playing / active-source tracks return an
        // immediately-completed request).
        QMetaObject::invokeMethod(this, &BpmAnalyzerResults::writeNextTag, Qt::QueuedConnection);
    });
}

void BpmAnalyzerResults::finishTagWrite()
{
    // Refresh m_tracks so the next run reads the stored BPM.
    for(Track& track : m_tracks) {
        const QString trackKey = track.uniqueFilepath();
        const auto it          = m_pathToBpm.constFind(trackKey);
        if(it != m_pathToBpm.cend() && m_savedPaths.contains(trackKey)) {
            track.replaceExtraTag(m_writeField, it.value());
        }
    }

    m_resultsModel->markSaved(m_savedPaths);

    QString text;
    if(m_writeCancelled) {
        text = tr("Tag write cancelled (%1 / %2 saved).").arg(m_savedPaths.size()).arg(m_writeTotal);
    }
    else if(m_writeFailed == 0) {
        text = tr("Saved %1 tag(s) to %2.").arg(m_savedPaths.size()).arg(m_writeField);
    }
    else {
        text = tr("Saved %1 / %2 tag(s); %3 failed.").arg(m_writeSucceeded).arg(m_writeTotal).arg(m_writeFailed);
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

QString BpmAnalyzerResults::exportCsv(const QString& path) const
{
    QList<BpmResult> rows;
    for(int row{0}; row < m_proxyModel->rowCount(); ++row) {
        rows.append(m_resultsModel->resultAt(m_proxyModel->mapToSource(m_proxyModel->index(row, 0)).row()));
    }
    return writeCsvFile(path, rows);
}

void BpmAnalyzerResults::exportCsvInteractive()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString path = QFileDialog::getSaveFileName(this, tr("Export to CSV"), QDir{dir}.filePath(u"bpmanalyzer.csv"_s),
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

void BpmAnalyzerResults::cancelActive()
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

QList<int> BpmAnalyzerResults::selectedSourceRows() const
{
    QList<int> rows;
    for(const QModelIndex& index : m_resultsView->selectionModel()->selectedRows()) {
        rows.append(m_proxyModel->mapToSource(index).row());
    }
    return rows;
}

void BpmAnalyzerResults::updateButtons()
{
    const bool busy         = m_scanning || m_saving;
    const bool hasSelection = m_resultsView->selectionModel()->hasSelection();
    m_analyzeButton->setEnabled(!busy);
    m_doubleBpmButton->setEnabled(!m_saving && hasSelection);
    m_halveBpmButton->setEnabled(!m_saving && hasSelection);
    m_cancelButton->setEnabled(m_scanning || (m_saving && !m_writeCancelled));
    m_saveButton->setEnabled(!busy && !m_resultsModel->resultsToSave().isEmpty());
    m_exportButton->setEnabled(!busy && m_resultsModel->rowCount() > 0);
}

void BpmAnalyzerResults::closeEvent(QCloseEvent* event)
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

void BpmAnalyzerResults::setupContextMenu()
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
        const QString paths    = collect([](const BpmResult& r) { return r.track.filepath(); });
        const QString analyzed = collect([](const BpmResult& r) { return r.analyzedBpm; });
        const QString stored   = collect([](const BpmResult& r) { return r.storedBpm; });

        QMenu menu{this};
        auto* doubleBpm = menu.addAction(tr("Double BPM"));
        auto* halveBpm  = menu.addAction(tr("Halve BPM"));
        doubleBpm->setEnabled(!m_saving && !analyzed.isEmpty());
        halveBpm->setEnabled(!m_saving && !analyzed.isEmpty());
        menu.addSeparator();
        auto* folder = menu.addAction(tr("Open Containing Folder"));
        menu.addSeparator();
        auto* copyPath   = menu.addAction(rows.size() > 1 ? tr("Copy File Paths") : tr("Copy File Path"));
        auto* copyBpm    = menu.addAction(tr("Copy BPM"));
        auto* copyStored = menu.addAction(tr("Copy Stored BPM"));
        copyBpm->setEnabled(!analyzed.isEmpty());
        copyStored->setEnabled(!stored.isEmpty());

        QObject::connect(doubleBpm, &QAction::triggered, this, [this]() { scaleSelectedBpm(2.0F); });
        QObject::connect(halveBpm, &QAction::triggered, this, [this]() { scaleSelectedBpm(0.5F); });
        QObject::connect(folder, &QAction::triggered, this, [this, rows]() {
            const QString dir = QFileInfo{m_resultsModel->resultAt(rows.constFirst()).track.filepath()}.absolutePath();
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
        });
        QObject::connect(copyPath, &QAction::triggered, this, [paths]() { QApplication::clipboard()->setText(paths); });
        QObject::connect(copyBpm, &QAction::triggered, this,
                         [analyzed]() { QApplication::clipboard()->setText(analyzed); });
        QObject::connect(copyStored, &QAction::triggered, this,
                         [stored]() { QApplication::clipboard()->setText(stored); });

        menu.exec(m_resultsView->viewport()->mapToGlobal(pos));
    });
}

QSize BpmAnalyzerResults::sizeHint() const
{
    return {1180, 640};
}

} // namespace Fooyin::BpmAnalyzer

#include "moc_bpmanalyzerresults.cpp"
