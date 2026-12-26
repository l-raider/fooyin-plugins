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

#include "keyanalyzerresults.h"

#include "keyanalyzercsv.h"
#include "keyanalyzerdefs.h"
#include "keyanalyzerscanner.h"

#include <QApplication>
#include <QCheckBox>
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
#include <utility>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer {

namespace {

QString formatSeconds(std::chrono::milliseconds elapsed)
{
    return QString::number(static_cast<double>(elapsed.count()) / 1000.0, 'f', 1);
}

MusicalKey relativeKey(MusicalKey key)
{
    return key.relative();
}

} // namespace

KeyAnalyzerResults::KeyAnalyzerResults(TagAccess tags, std::shared_ptr<AudioLoader> audioLoader, TrackList tracks,
                                       QWidget* parent)
    : QDialog{parent}
    , m_tags{std::move(tags)}
    , m_audioLoader{std::move(audioLoader)}
    , m_tracks{std::move(tracks)}
    , m_resultsView{new QTableView(this)}
    , m_resultsModel{new KeyAnalyzerResultsModel({}, this)}
    , m_proxyModel{new KeyAnalyzerFilterModel(this)}
    , m_status{new QLabel(this)}
    , m_saveInfo{new QLabel(this)}
    , m_progressBar{new QProgressBar(this)}
    , m_analyzeButton{new QPushButton(tr("&Analyze"), this)}
    , m_relativeButton{new QPushButton(tr("&Relative major/minor"), this)}
    , m_filter{new QComboBox(this)}
    , m_conversions{new QCheckBox(tr("Include &notation conversions"), this)}
    , m_exportButton{new QPushButton(tr("Export to &CSV…"), this)}
    , m_saveButton{new QPushButton(tr("&Save Key to Tags"), this)}
    , m_cancelButton{new QPushButton(tr("Cancel"), this)}
    , m_closeButton{new QPushButton(tr("Close"), this)}
{
    setWindowTitle(tr("Key Analyzer"));
    setModal(false);

    for(size_t i{0}; i < m_tracks.size(); ++i) {
        m_trackIndexes.insert(trackIdentity(m_tracks.at(i)), i);
    }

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
    m_resultsView->sortByColumn(std::to_underlying(KeyAnalyzerResultsModel::Column::Status), Qt::DescendingOrder);

    m_relativeButton->setToolTip(tr("Changes the selected results by hand to a different key: the major or minor key "
                                    "with the same notes, such as 8A and 8B (A minor and C major). Use it where the "
                                    "detector confused the two."));
    m_filter->addItem(tr("Show: All"));
    m_filter->addItem(tr("Show: Changed or failed only"));
    m_conversions->setChecked(true);
    m_conversions->setToolTip(tr("Also save to tracks whose stored key is the same, but written in another notation."));
    m_saveButton->setToolTip(tr("Saves all new and changed keys, including those hidden by the filter. A track that is "
                                "playing is written when fooyin no longer uses the file."));

    m_progressBar->setTextVisible(false);
    m_progressBar->setMaximumWidth(220);
    m_progressBar->setVisible(false);
    m_closeButton->setDefault(true);

    auto* statusRow = new QHBoxLayout;
    statusRow->addWidget(m_progressBar);
    statusRow->addWidget(m_status, 1);
    statusRow->addWidget(m_saveInfo);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(m_analyzeButton);
    buttons->addWidget(m_relativeButton);
    buttons->addWidget(m_filter);
    buttons->addStretch();
    buttons->addWidget(m_exportButton);
    buttons->addWidget(m_conversions);
    buttons->addWidget(m_saveButton);
    buttons->addWidget(m_cancelButton);
    buttons->addWidget(m_closeButton);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(m_resultsView, 1);
    layout->addLayout(statusRow);
    layout->addLayout(buttons);

    QObject::connect(m_analyzeButton, &QPushButton::clicked, this, &KeyAnalyzerResults::startScan);
    QObject::connect(m_relativeButton, &QPushButton::clicked, this, [this]() { editSelectedKeys(relativeKey); });
    QObject::connect(m_exportButton, &QPushButton::clicked, this, &KeyAnalyzerResults::exportCsvInteractive);
    QObject::connect(m_saveButton, &QPushButton::clicked, this, &KeyAnalyzerResults::saveToTags);
    QObject::connect(m_cancelButton, &QPushButton::clicked, this, &KeyAnalyzerResults::cancelActive);
    QObject::connect(m_closeButton, &QPushButton::clicked, this, &QDialog::close);
    QObject::connect(m_filter, &QComboBox::currentIndexChanged, this, [this](int index) {
        m_proxyModel->setChangedOnly(index == 1);
        updateSummary();
    });
    QObject::connect(m_conversions, &QCheckBox::toggled, this, &KeyAnalyzerResults::updateSummary);
    QObject::connect(m_resultsView->selectionModel(), &QItemSelectionModel::selectionChanged, this,
                     &KeyAnalyzerResults::updateButtons);

    setupContextMenu();
    setHeadline(tr("%1 track(s) selected.").arg(m_tracks.size()));
    resize(sizeHint());
}

KeyAnalyzerResultsModel* KeyAnalyzerResults::model() const
{
    return m_resultsModel;
}

KeyAnalyzerFilterModel* KeyAnalyzerResults::filterModel() const
{
    return m_proxyModel;
}

QTableView* KeyAnalyzerResults::view() const
{
    return m_resultsView;
}

QString KeyAnalyzerResults::statusText() const
{
    return m_status->text();
}

QString KeyAnalyzerResults::saveInfoText() const
{
    return m_saveInfo->text();
}

bool KeyAnalyzerResults::isScanning() const
{
    return m_scanning;
}

bool KeyAnalyzerResults::isSaving() const
{
    return m_saving;
}

void KeyAnalyzerResults::startScan()
{
    if(m_scanning || m_saving || m_tracks.empty()) {
        return;
    }

    // Read once: display, export and saving use what the scan was started with.
    const KeyAnalyzerSettings settings = KeyAnalyzerSettings::load();

    m_scanning = true;
    m_done     = 0;
    m_changedDuringScan.clear();
    m_resultsModel->setResults({});
    m_conversions->setChecked(true);
    m_scanStart = std::chrono::steady_clock::now();

    m_scanner = new KeyAnalyzerScanner(m_audioLoader, this);
    QObject::connect(m_scanner, &KeyAnalyzerScanner::trackScanned, this, &KeyAnalyzerResults::onTrackScanned);
    QObject::connect(m_scanner, &KeyAnalyzerScanner::scanFinished, this, &KeyAnalyzerResults::onScanFinished);

    m_progressBar->setRange(0, static_cast<int>(m_tracks.size()));
    m_progressBar->setValue(0);
    m_progressBar->setVisible(true);
    setHeadline(tr("Analysing %1 track(s) with %2 thread(s)…").arg(m_tracks.size()).arg(settings.threadCount()));
    m_scanner->scanTracks(m_tracks, settings);
}

void KeyAnalyzerResults::onTrackScanned(KeyResult result)
{
    // The scan works on copies made when it started.
    if(const auto changed = m_changedDuringScan.constFind(trackIdentity(result.track));
       changed != m_changedDuringScan.cend()) {
        result.track  = *changed;
        result.stored = keyTagsOf(*changed);
    }
    m_resultsModel->appendResult(std::move(result));
    ++m_done;
    m_progressBar->setValue(m_done);
    setHeadline(tr("Analysed %1 / %2").arg(m_done).arg(m_tracks.size()));
    if(m_done == 1) {
        m_resultsView->resizeColumnsToContents();
    }
}

void KeyAnalyzerResults::onScanFinished()
{
    stopScan();
    const auto elapsed
        = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - m_scanStart);
    m_resultsView->resizeColumnsToContents();
    if(!m_resultsView->selectionModel()->hasSelection() && m_proxyModel->rowCount() > 0) {
        m_resultsView->selectRow(0);
    }
    setHeadline(tr("Done in %1 s").arg(formatSeconds(elapsed)));
    emit scanFinished();
}

void KeyAnalyzerResults::stopScan()
{
    if(m_scanner) {
        // Disconnect first so the watcher's queued signals cannot arrive any more.
        QObject::disconnect(m_scanner, nullptr, this, nullptr);
        m_scanner->close();
        m_scanner->deleteLater();
        m_scanner = nullptr;
    }
    m_scanning = false;
    m_changedDuringScan.clear();
    m_progressBar->setVisible(false);
}

void KeyAnalyzerResults::editSelectedKeys(const std::function<MusicalKey(MusicalKey)>& edit)
{
    const QList<int> rows = selectedSourceRows();
    if(rows.isEmpty() || m_saving) {
        return;
    }
    m_resultsModel->editKeys(rows, edit);
    updateSummary();
}

void KeyAnalyzerResults::saveToTags()
{
    if(m_saving || m_scanning || !m_tags.write || !m_tags.currentRecord) {
        return;
    }
    updateSummary();
    if(m_savePlan.rows.isEmpty()) {
        return;
    }

    m_writeQueue     = m_savePlan.rows;
    m_writeReadOnly  = m_savePlan.readOnly;
    m_writeIndex     = 0;
    m_writeSaved     = 0;
    m_writeFailed    = 0;
    m_writeUnneeded  = 0;
    m_writeCancelled = false;

    m_saving = true;
    m_progressBar->setRange(0, static_cast<int>(m_writeQueue.size()));
    m_progressBar->setValue(0);
    m_progressBar->setVisible(true);
    setHeadline(tr("Preparing to write %1 file(s)…").arg(m_writeQueue.size()));

    writeNextTag();
}

void KeyAnalyzerResults::writeNextTag()
{
    if(!m_saving) {
        return; // closed in the meantime
    }

    while(!m_writeCancelled && m_writeIndex < m_writeQueue.size()) {
        // A copy: the row is updated below.
        const KeyResult result   = m_resultsModel->resultAt(m_writeQueue.at(m_writeIndex++));
        const PreparedWrite next = prepareWrite(result, m_tags.currentRecord(result.track), m_conversions->isChecked());
        if(!next.error.isEmpty()) {
            ++m_writeFailed;
            m_resultsModel->markNotSaved(result.track, next.error);
            continue;
        }
        if(!next.track) {
            ++m_writeUnneeded;
            m_resultsModel->refreshTrack(next.current);
            replaceTrack(next.current);
            continue;
        }

        // Fooyin reports only aggregate counts. A one-track request identifies
        // which result to mark saved even if another track fails or work is cancelled.
        WriteRequest request = m_tags.write(*next.track);
        m_writeCancel        = request.cancel;
        request.finished
            .then(this, [this, track = *next.track](const WriteResult& written) { onTagWritten(track, written); })
            .onCanceled(this, [this, track = *next.track]() { onTagWritten(track, WriteResult{.failed = 1}); });
        return;
    }
    finishTagWrite();
}

void KeyAnalyzerResults::onTagWritten(const Track& track, const WriteResult& result)
{
    if(!m_saving) {
        return;
    }
    m_writeCancel = nullptr;
    if(result.state == WriteState::Cancelled) {
        m_writeCancelled = true;
    }
    if(result.succeeded > 0) {
        ++m_writeSaved;
        // From what was submitted: fooyin finishes the request before it
        // updates its library, which still has the old key here.
        m_resultsModel->markSaved(track);
        replaceTrack(track);
    }
    else if(result.state == WriteState::Completed || result.failed > 0) {
        ++m_writeFailed;
        m_resultsModel->markNotSaved(track, tr("Fooyin could not write the tags of this file."));
    }

    m_progressBar->setValue(static_cast<int>(m_writeIndex));
    if(!m_writeCancelled) {
        setHeadline(tr("Writing tags %1 / %2…").arg(m_writeIndex).arg(m_writeQueue.size()));
    }
    // Queued, so that requests that finish at once do not nest.
    QMetaObject::invokeMethod(this, &KeyAnalyzerResults::writeNextTag, Qt::QueuedConnection);
}

void KeyAnalyzerResults::finishTagWrite()
{
    QStringList parts;
    if(m_writeCancelled) {
        parts.append(tr("Save cancelled (%1 / %2 saved).").arg(m_writeSaved).arg(m_writeQueue.size()));
    }
    else {
        parts.append(tr("Saved the key to %1 file(s).").arg(m_writeSaved));
    }
    if(m_writeFailed > 0) {
        parts.append(tr("%1 not saved, see the status column.").arg(m_writeFailed));
    }
    if(m_writeUnneeded > 0) {
        parts.append(tr("%1 changed elsewhere and left alone.").arg(m_writeUnneeded));
    }
    if(m_writeReadOnly > 0) {
        parts.append(tr("Skipped %1 read-only track(s).").arg(m_writeReadOnly));
    }

    m_saving      = false;
    m_writeCancel = nullptr;
    m_writeQueue.clear();
    m_progressBar->setVisible(false);
    setHeadline(parts.join(u' '));
}

void KeyAnalyzerResults::onTracksMetadataChanged(const TrackList& tracks)
{
    bool affected{false};
    for(const Track& track : tracks) {
        const QString identity = trackIdentity(track);
        if(!m_trackIndexes.contains(identity)) {
            continue;
        }
        affected = true;
        replaceTrack(track);
        m_resultsModel->refreshTrack(track);
        if(m_scanning) {
            m_changedDuringScan.insert(identity, track);
        }
    }
    // During a save, which causes this for every file, the end of it updates the rest.
    if(affected && !m_saving) {
        updateSummary();
    }
}

void KeyAnalyzerResults::replaceTrack(const Track& track)
{
    const QList<size_t> indexes = m_trackIndexes.values(trackIdentity(track));
    for(const size_t index : indexes) {
        m_tracks.at(index) = track;
    }
}

QString KeyAnalyzerResults::exportCsv(const QString& path) const
{
    QList<KeyResult> rows;
    for(int row{0}; row < m_proxyModel->rowCount(); ++row) {
        rows.append(m_resultsModel->resultAt(m_proxyModel->mapToSource(m_proxyModel->index(row, 0)).row()));
    }
    return writeCsvFile(path, rows);
}

void KeyAnalyzerResults::exportCsvInteractive()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString path = QFileDialog::getSaveFileName(this, tr("Export to CSV"), QDir{dir}.filePath(u"keyanalyzer.csv"_s),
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
        setHeadline(tr("Exported %1 row(s) to %2.").arg(m_proxyModel->rowCount()).arg(QFileInfo{path}.fileName()));
    }
}

void KeyAnalyzerResults::cancelActive()
{
    if(m_scanning) {
        stopScan();
        setHeadline(tr("Scan cancelled"));
        emit scanFinished();
    }
    else if(m_saving) {
        m_writeCancelled = true;
        setHeadline(tr("Cancelling…"));
        if(m_writeCancel) {
            m_writeCancel();
        }
    }
}

QList<int> KeyAnalyzerResults::selectedSourceRows() const
{
    QList<int> rows;
    for(const QModelIndex& index : m_resultsView->selectionModel()->selectedRows()) {
        rows.append(m_proxyModel->mapToSource(index).row());
    }
    return rows;
}

void KeyAnalyzerResults::setHeadline(const QString& headline)
{
    m_headline = headline;
    updateSummary();
}

void KeyAnalyzerResults::updateSummary()
{
    m_status->setText(m_saving || m_resultsModel->rowCount() == 0
                          ? m_headline
                          : m_headline + u" · " + m_resultsModel->summary());

    m_savePlan = {};
    QString info;
    if(!m_scanning && !m_saving) {
        m_savePlan = m_resultsModel->savePlan(m_conversions->isChecked());
        if(const auto files = m_savePlan.rows.size(); files > 0) {
            const auto hidden = std::ranges::count_if(m_savePlan.rows, [this](int row) {
                return !m_proxyModel->mapFromSource(m_resultsModel->index(row, 0)).isValid();
            });
            info = tr("Save writes %1 file(s)").arg(files);
            QStringList details;
            if(hidden > 0) {
                details.append(tr("%1 hidden by the filter").arg(hidden));
            }
            if(m_savePlan.conversions > 0) {
                details.append(tr("%1 notation only").arg(m_savePlan.conversions));
            }
            if(!details.isEmpty()) {
                info += u" (" + details.join(u", "_s) + u')';
            }
        }
    }
    m_saveInfo->setText(info);
    if(!m_scanning && !m_saving) {
        fitStatusColumn();
    }
    updateButtons();
}

void KeyAnalyzerResults::fitStatusColumn()
{
    constexpr int Column = std::to_underlying(KeyAnalyzerResultsModel::Column::Status);
    // Through the base class: QTableView makes the function protected.
    const QAbstractItemView* view = m_resultsView;
    if(const int needed = view->sizeHintForColumn(Column); needed > m_resultsView->columnWidth(Column)) {
        m_resultsView->setColumnWidth(Column, needed);
    }
}

void KeyAnalyzerResults::updateButtons()
{
    const bool busy = m_scanning || m_saving;
    m_analyzeButton->setEnabled(!busy);
    m_relativeButton->setEnabled(!m_saving && m_resultsView->selectionModel()->hasSelection());
    m_conversions->setEnabled(!m_saving);
    m_cancelButton->setEnabled(m_scanning || (m_saving && !m_writeCancelled));
    m_saveButton->setEnabled(!busy && !m_savePlan.rows.isEmpty());
    m_exportButton->setEnabled(!busy && m_resultsModel->rowCount() > 0);
}

void KeyAnalyzerResults::closeEvent(QCloseEvent* event)
{
    if(m_scanning) {
        stopScan();
    }
    if(m_saving) {
        // The dialog is closing (and will be deleted), so cancel the in-flight
        // tag write instead of losing track of it.
        m_saving = false;
        m_writeQueue.clear();
        if(const auto cancel = std::exchange(m_writeCancel, nullptr)) {
            cancel();
        }
    }
    QDialog::closeEvent(event);
}

void KeyAnalyzerResults::setupContextMenu()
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
        const QString paths  = collect([](const KeyResult& r) { return r.track.filepath(); });
        const QString keys   = collect([](const KeyResult& r) { return r.keyText(); });
        const QString stored = collect([](const KeyResult& r) { return storedKeyText(r.stored); });

        QMenu menu{this};
        const auto addEdit = [this, &menu, &keys](const QString& text, std::function<MusicalKey(MusicalKey)> edit) {
            auto* action = menu.addAction(text);
            action->setEnabled(!m_saving && !keys.isEmpty());
            QObject::connect(action, &QAction::triggered, this,
                             [this, edit = std::move(edit)]() { editSelectedKeys(edit); });
        };
        addEdit(tr("Relative Major/Minor"), relativeKey);
        addEdit(tr("One Step Up the Wheel"), [](MusicalKey key) { return key.movedOnWheel(1); });
        addEdit(tr("One Step Down the Wheel"), [](MusicalKey key) { return key.movedOnWheel(-1); });
        menu.addSeparator();
        auto* folder = menu.addAction(tr("Open Containing Folder"));
        QObject::connect(folder, &QAction::triggered, this, [this, rows]() {
            const QString dir = QFileInfo{m_resultsModel->resultAt(rows.constFirst()).track.filepath()}.absolutePath();
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
        });
        menu.addSeparator();
        const auto addCopy = [this, &menu](const QString& text, const QString& content) {
            auto* action = menu.addAction(text);
            action->setEnabled(!content.isEmpty());
            QObject::connect(action, &QAction::triggered, this,
                             [content]() { QApplication::clipboard()->setText(content); });
        };
        addCopy(rows.size() > 1 ? tr("Copy File Paths") : tr("Copy File Path"), paths);
        addCopy(tr("Copy Key"), keys);
        addCopy(tr("Copy Stored Key"), stored);

        menu.exec(m_resultsView->viewport()->mapToGlobal(pos));
    });
}

QSize KeyAnalyzerResults::sizeHint() const
{
    return {1180, 640};
}

} // namespace Fooyin::KeyAnalyzer

#include "moc_keyanalyzerresults.cpp"
