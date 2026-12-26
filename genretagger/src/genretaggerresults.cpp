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

#include "genretaggerresults.h"

#include "genredelegate.h"
#include "genretaggercsv.h"
#include "genretaggerscanner.h"
#include "models/modelstore.h"
#include "tags/genretags.h"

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
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QTableView>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

namespace {

QString formatSeconds(std::chrono::milliseconds elapsed)
{
    return QString::number(static_cast<double>(elapsed.count()) / 1000.0, 'f', 1);
}

QString fieldName(Field field)
{
    switch(field) {
        case Field::Genre:
            return GenreTaggerResults::tr("Genre");
        case Field::Style:
            return GenreTaggerResults::tr("Style");
        case Field::Mood:
            return GenreTaggerResults::tr("Mood");
    }
    std::unreachable();
}

} // namespace

GenreTaggerResults::GenreTaggerResults(TagAccess tags, std::shared_ptr<AudioLoader> audioLoader, ModelStore* models,
                                       TrackList tracks, QWidget* parent)
    : QDialog{parent}
    , m_tags{std::move(tags)}
    , m_audioLoader{std::move(audioLoader)}
    , m_models{models}
    , m_tracks{std::move(tracks)}
    , m_resultsView{new QTableView(this)}
    , m_resultsModel{new GenreTaggerResultsModel({}, this)}
    , m_proxyModel{new GenreTaggerFilterModel(this)}
    , m_status{new QLabel(this)}
    , m_saveInfo{new QLabel(this)}
    , m_progressBar{new QProgressBar(this)}
    , m_analyzeButton{new QPushButton(tr("&Analyze"), this)}
    , m_overwrite{new QCheckBox(tr("&Genre"), this), new QCheckBox(tr("S&tyle"), this),
                  new QCheckBox(tr("&Mood"), this)}
    , m_filter{new QComboBox(this)}
    , m_exportButton{new QPushButton(tr("Export to &CSV…"), this)}
    , m_saveButton{new QPushButton(tr("&Save to Tags"), this)}
    , m_cancelButton{new QPushButton(tr("Cancel"), this)}
    , m_closeButton{new QPushButton(tr("Close"), this)}
{
    setWindowTitle(tr("Genre Tagger"));
    setModal(false);

    for(size_t i{0}; i < m_tracks.size(); ++i) {
        m_trackIndexes.insert(trackIdentity(m_tracks.at(i)), i);
    }

    m_proxyModel->setSourceModel(m_resultsModel);
    m_resultsView->setModel(m_proxyModel);
    m_resultsView->setSortingEnabled(true);
    m_resultsView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_resultsView->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_resultsView->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_resultsView->setItemDelegateForColumn(GenreTaggerResultsModel::valueColumn(Field::Genre),
                                            new GenreDelegate(m_resultsView));
    m_resultsView->setWordWrap(false);
    m_resultsView->verticalHeader()->hide();
    m_resultsView->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_resultsView->horizontalHeader()->setStretchLastSection(true);
    m_resultsView->sortByColumn(std::to_underlying(GenreTaggerResultsModel::Column::Status), Qt::DescendingOrder);

    const GenreTaggerSettings settings = GenreTaggerSettings::load();
    static constexpr PerField<const char*> OverwriteNames{"genreOverwrite", "styleOverwrite", "moodOverwrite"};
    for(const Field field : AllFields) {
        m_overwrite[field]->setObjectName(QString::fromLatin1(OverwriteNames[field]));
        m_overwrite[field]->setChecked(settings.overwrite[field]);
        m_overwrite[field]->setToolTip(
            tr("New values replace the stored ones when you save. The same switch is in the settings."));
        QObject::connect(m_overwrite[field], &QCheckBox::toggled, this,
                         [this, field](bool overwrite) { setOverwrite(field, overwrite); });
    }
    m_filter->addItem(tr("Show: All"));
    m_filter->addItem(tr("Show: Changed or failed only"));
    m_saveButton->setToolTip(tr("Saves all new and changed tags, including those hidden by the filter. A track that is "
                                "playing is written when fooyin no longer uses the file."));

    m_progressBar->setTextVisible(false);
    m_progressBar->setMaximumWidth(220);
    m_progressBar->setVisible(false);
    // Enter ends the editing of a cell; pressed once more it must not close the window.
    for(QPushButton* button : {m_analyzeButton, m_exportButton, m_saveButton, m_cancelButton, m_closeButton}) {
        button->setAutoDefault(false);
    }

    auto* statusRow = new QHBoxLayout;
    statusRow->addWidget(m_progressBar);
    statusRow->addWidget(m_status, 1);
    statusRow->addWidget(m_saveInfo);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(m_analyzeButton);
    buttons->addWidget(new QLabel(tr("Overwrite existing:"), this));
    for(const Field field : AllFields) {
        buttons->addWidget(m_overwrite[field]);
    }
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

    QObject::connect(m_analyzeButton, &QPushButton::clicked, this, &GenreTaggerResults::startScan);
    QObject::connect(m_exportButton, &QPushButton::clicked, this, &GenreTaggerResults::exportCsvInteractive);
    QObject::connect(m_saveButton, &QPushButton::clicked, this, &GenreTaggerResults::saveToTags);
    QObject::connect(m_cancelButton, &QPushButton::clicked, this, &GenreTaggerResults::cancelActive);
    QObject::connect(m_closeButton, &QPushButton::clicked, this, &QDialog::close);
    QObject::connect(m_filter, &QComboBox::currentIndexChanged, this, [this](int index) {
        m_proxyModel->setChangedOnly(index == 1);
        updateSummary();
    });
    QObject::connect(m_resultsModel, &GenreTaggerResultsModel::edited, this, &GenreTaggerResults::updateSummary);
    QObject::connect(m_resultsModel, &GenreTaggerResultsModel::editRejected, this, &GenreTaggerResults::setHeadline);
    QObject::connect(m_models, &ModelStore::downloadFinished, this, &GenreTaggerResults::onModelDownloadFinished);
    QObject::connect(m_models, &ModelStore::packChanged, this, &GenreTaggerResults::updateDownloadProgress);

    setupContextMenu();
    showFields(settings.fields);
    setHeadline(tr("%1 track(s) selected.").arg(m_tracks.size()));
    resize(sizeHint());
}

GenreTaggerResults::~GenreTaggerResults()
{
    // Also reached without a close event: with Escape, or when fooyin quits.
    // Qt cancels the pending continuation of a write only after this, when the
    // members it would use are gone.
    m_saving = false;
    if(const auto cancel = std::exchange(m_writeCancel, nullptr)) {
        cancel();
    }
}

void GenreTaggerResults::setClassifier(std::shared_ptr<Classifier> classifier)
{
    m_classifier    = std::move(classifier);
    m_ownClassifier = true;
}

GenreTaggerResultsModel* GenreTaggerResults::model() const
{
    return m_resultsModel;
}

GenreTaggerFilterModel* GenreTaggerResults::filterModel() const
{
    return m_proxyModel;
}

QTableView* GenreTaggerResults::view() const
{
    return m_resultsView;
}

QString GenreTaggerResults::statusText() const
{
    return m_status->text();
}

QString GenreTaggerResults::saveInfoText() const
{
    return m_saveInfo->text();
}

bool GenreTaggerResults::isScanning() const
{
    return m_scanning;
}

bool GenreTaggerResults::isSaving() const
{
    return m_saving;
}

bool GenreTaggerResults::isDownloading() const
{
    return !m_awaitedModels.isEmpty();
}

void GenreTaggerResults::startScan()
{
    if(m_scanning || m_saving || isDownloading() || m_question || m_tracks.empty()) {
        return;
    }

    // Read once: display, export and saving use what the scan was started with.
    const GenreTaggerSettings settings = GenreTaggerSettings::load();
    if(std::ranges::none_of(AllFields, [&settings](Field field) { return settings.fields[field]; })) {
        setHeadline(tr("Genre, style and mood are all switched off in the settings."));
        return;
    }
    if(m_ownClassifier) {
        beginScan(settings);
        return;
    }

    QList<ModelPack> missing;
    if(!m_models->isInstalled(ModelPack::Effnet)) {
        missing.append(ModelPack::Effnet);
    }
    if(settings.fields[Field::Mood] && !m_models->isInstalled(ModelPack::BasicMoods)) {
        missing.append(ModelPack::BasicMoods);
    }
    if(missing.isEmpty()) {
        beginScan(settings);
    }
    else {
        askForModels(missing, settings);
    }
}

void GenreTaggerResults::setOverwrite(Field field, bool overwrite)
{
    GenreTaggerSettings settings = GenreTaggerSettings::load();
    settings.overwrite[field]    = overwrite;
    settings.save();

    // Other windows can change the defaults independently of this scan.
    settings.existingTags = m_existingTags;
    for(const Field current : AllFields) {
        settings.overwrite[current] = m_overwrite[current]->isChecked();
    }
    const auto existing = settings.existingTagsMode();
    m_resultsModel->setExistingTags(existing);
    const auto skipped = std::ranges::count_if(m_resultsModel->results(), [&existing](const GenreResult& result) {
        return result.status == GenreResult::Status::Skipped
            && !needsNoAnalysis(result.stored, result.usable, existing);
    });
    const bool hinting = !m_skippedHint.isEmpty() && m_headline == m_skippedHint;
    if(skipped > 0 && (overwrite || hinting)) {
        if(!hinting) {
            m_headlineBeforeHint = m_headline;
        }
        m_skippedHint = tr("Click Analyze again to include the %1 skipped track(s)").arg(skipped);
        setHeadline(m_skippedHint);
    }
    else if(hinting) {
        setHeadline(m_headlineBeforeHint);
    }
    else {
        updateSummary();
    }
}

void GenreTaggerResults::askForModels(const QList<ModelPack>& missing, const GenreTaggerSettings& settings)
{
    QStringList names;
    qint64 size{0};
    for(const ModelPack pack : missing) {
        const ModelPackInfo& info = m_models->info(pack);
        names.append(info.name);
        size += info.size() - m_models->downloadedBytes(pack);
    }

    m_question = new QMessageBox(QMessageBox::Question, tr("Download Models"),
                                 tr("The analysis needs models that are not downloaded yet: %1 (%2).")
                                     .arg(names.join(u", "_s),
                                          QLocale{}.formattedDataSize(size, 1, QLocale::DataSizeSIFormat)),
                                 QMessageBox::Cancel, this);
    m_question->setInformativeText(modelLicenceText() + u"<br><br>"_s + m_models->folderText());
    for(auto* label : m_question->findChildren<QLabel*>()) {
        // Not opened by the label itself: the folder may have to be created first.
        label->setOpenExternalLinks(false);
        QObject::connect(label, &QLabel::linkActivated, m_models, &ModelStore::openFolder);
    }
    m_question->setAttribute(Qt::WA_DeleteOnClose);
    auto* download = m_question->addButton(tr("Download"), QMessageBox::AcceptRole);
    m_question->setDefaultButton(download);
    QObject::connect(download, &QPushButton::clicked, this,
                     [this, missing, settings]() { downloadModels(missing, settings); });

    // Without Discogs-EffNet there is nothing left to do.
    if(!missing.contains(ModelPack::Effnet) && (settings.fields[Field::Genre] || settings.fields[Field::Style])) {
        auto* proceed = m_question->addButton(tr("Continue Without Mood"), QMessageBox::ActionRole);
        QObject::connect(proceed, &QPushButton::clicked, this, [this, settings]() {
            GenreTaggerSettings reduced  = settings;
            reduced.fields[Field::Mood] = false;
            beginScan(reduced);
        });
    }
    m_question->open();
}

void GenreTaggerResults::downloadModels(const QList<ModelPack>& missing, const GenreTaggerSettings& settings)
{
    m_awaitedModels         = missing;
    m_settingsAfterDownload = settings;
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setVisible(true);
    setHeadline(tr("Downloading models…"));
    for(const ModelPack pack : missing) {
        m_models->download(pack);
    }
}

void GenreTaggerResults::updateDownloadProgress()
{
    if(!isDownloading()) {
        return;
    }
    qint64 total{0};
    qint64 done{0};
    for(const ModelPack pack : m_awaitedModels) {
        total += m_models->info(pack).size();
        done += m_models->downloadedBytes(pack);
    }
    m_progressBar->setValue(static_cast<int>(done * 100 / total));
}

void GenreTaggerResults::onModelDownloadFinished(ModelPack pack, const QString& error)
{
    if(!m_awaitedModels.contains(pack)) {
        return;
    }
    if(!error.isEmpty()) {
        m_awaitedModels.clear();
        m_progressBar->setVisible(false);
        setHeadline(tr("Could not download %1: %2").arg(m_models->info(pack).name, error));
        return;
    }
    m_awaitedModels.removeOne(pack);
    if(m_awaitedModels.isEmpty()) {
        beginScan(m_settingsAfterDownload);
    }
}

void GenreTaggerResults::beginScan(const GenreTaggerSettings& settings)
{
    for(const Field field : AllFields) {
        // The settings may have been changed while this window was open.
        const QSignalBlocker blocker{m_overwrite[field]};
        m_overwrite[field]->setChecked(settings.overwrite[field]);
    }
    m_scanning     = true;
    m_existingTags = settings.existingTags;
    m_done         = 0;
    m_changedDuringScan.clear();
    m_resultsModel->setResults({});
    showFields(settings.fields);
    m_scanStart = std::chrono::steady_clock::now();

    if(!m_ownClassifier) {
        m_classifier = m_models->classifier(settings.threadCount());
    }
    m_scanner = new GenreTaggerScanner(m_audioLoader, m_classifier, m_models->lockModels(), this);
    QObject::connect(m_scanner, &GenreTaggerScanner::trackScanned, this, &GenreTaggerResults::onTrackScanned);
    QObject::connect(m_scanner, &GenreTaggerScanner::scanFinished, this, &GenreTaggerResults::onScanFinished);

    m_progressBar->setRange(0, static_cast<int>(m_tracks.size()));
    m_progressBar->setValue(0);
    m_progressBar->setVisible(true);
    setHeadline(tr("Analysing %1 track(s)…").arg(m_tracks.size()));
    m_scanner->scanTracks(m_tracks, settings);
}

void GenreTaggerResults::showFields(const PerField<bool>& fields)
{
    m_fields = fields;
    for(const Field field : AllFields) {
        m_resultsView->setColumnHidden(GenreTaggerResultsModel::valueColumn(field), !fields[field]);
        m_resultsView->setColumnHidden(GenreTaggerResultsModel::storedColumn(field), !fields[field]);
        m_overwrite[field]->setVisible(fields[field]);
    }
}

void GenreTaggerResults::onTrackScanned(GenreResult result)
{
    // The scan works on copies made when it started.
    if(const auto changed = m_changedDuringScan.constFind(trackIdentity(result.track));
       changed != m_changedDuringScan.cend()) {
        result.track  = *changed;
        result.stored = storedTags(*changed);
    }
    m_resultsModel->appendResult(std::move(result));
    ++m_done;
    m_progressBar->setValue(m_done);
    setHeadline(tr("Analysed %1 / %2").arg(m_done).arg(m_tracks.size()));
    if(m_done == 1) {
        fitColumns();
    }
}

void GenreTaggerResults::onScanFinished()
{
    stopScan();
    const auto elapsed
        = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - m_scanStart);
    fitColumns();
    if(!m_resultsView->selectionModel()->hasSelection() && m_proxyModel->rowCount() > 0) {
        m_resultsView->selectRow(0);
    }
    setHeadline(tr("Done in %1 s").arg(formatSeconds(elapsed)));
    emit scanFinished();
}

void GenreTaggerResults::stopScan()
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

void GenreTaggerResults::fitColumns()
{
    // Long lists of styles would push the other columns out of the window.
    constexpr int MaximumWidth = 260;
    m_resultsView->resizeColumnsToContents();
    for(int column{0}; column < m_resultsModel->columnCount(); ++column) {
        if(m_resultsView->columnWidth(column) > MaximumWidth) {
            m_resultsView->setColumnWidth(column, MaximumWidth);
        }
    }
}

void GenreTaggerResults::saveToTags()
{
    if(m_saving || m_scanning || !m_tags.write || !m_tags.currentRecord || !m_tags.readFile) {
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
    m_writeIncomplete = 0;
    m_writeCancelled = false;

    m_saving = true;
    m_progressBar->setRange(0, static_cast<int>(m_writeQueue.size()));
    m_progressBar->setValue(0);
    m_progressBar->setVisible(true);
    setHeadline(tr("Preparing to write %1 file(s)…").arg(m_writeQueue.size()));

    writeNextTag();
}

void GenreTaggerResults::writeNextTag()
{
    if(!m_saving) {
        return; // closed in the meantime
    }

    while(!m_writeCancelled && m_writeIndex < m_writeQueue.size()) {
        // A copy: the row is updated below.
        const GenreResult result   = m_resultsModel->resultAt(m_writeQueue.at(m_writeIndex++));
        const PreparedWrite next = prepareWrite(result, m_tags);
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
            .then(this, [this, next](const WriteResult& written) { onTagWritten(next, written); })
            .onCanceled(this, [this, next]() { onTagWritten(next, WriteResult{.failed = 1}); });
        return;
    }
    finishTagWrite();
}

void GenreTaggerResults::onTagWritten(const PreparedWrite& written, const WriteResult& result)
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
        // updates its library, which still has the old tags here.
        m_resultsModel->markSaved(written);
        replaceTrack(*written.track);
        m_writeIncomplete += written.note.isEmpty() ? 0 : 1;
    }
    else if(result.state == WriteState::Completed || result.failed > 0) {
        ++m_writeFailed;
        m_resultsModel->markNotSaved(*written.track, tr("Fooyin could not write the tags of this file."));
    }

    m_progressBar->setValue(static_cast<int>(m_writeIndex));
    if(!m_writeCancelled) {
        setHeadline(tr("Writing tags %1 / %2…").arg(m_writeIndex).arg(m_writeQueue.size()));
    }
    // Queued, so that requests that finish at once do not nest.
    QMetaObject::invokeMethod(this, &GenreTaggerResults::writeNextTag, Qt::QueuedConnection);
}

void GenreTaggerResults::finishTagWrite()
{
    QStringList parts;
    if(m_writeCancelled) {
        parts.append(tr("Save cancelled (%1 / %2 saved).").arg(m_writeSaved).arg(m_writeQueue.size()));
    }
    else {
        parts.append(tr("Saved the tags of %1 file(s).").arg(m_writeSaved));
    }
    if(m_writeFailed > 0) {
        parts.append(tr("%1 not saved, see the status column.").arg(m_writeFailed));
    }
    if(m_writeIncomplete > 0) {
        parts.append(tr("%1 without mood and further genres, because fooyin is set to write ID3v2.3 tags.")
                         .arg(m_writeIncomplete));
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

void GenreTaggerResults::onTracksMetadataChanged(const TrackList& tracks)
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

void GenreTaggerResults::replaceTrack(const Track& track)
{
    const QList<size_t> indexes = m_trackIndexes.values(trackIdentity(track));
    for(const size_t index : indexes) {
        m_tracks.at(index) = track;
    }
}

QString GenreTaggerResults::exportCsv(const QString& path) const
{
    QList<GenreResult> rows;
    for(int row{0}; row < m_proxyModel->rowCount(); ++row) {
        rows.append(m_resultsModel->resultAt(m_proxyModel->mapToSource(m_proxyModel->index(row, 0)).row()));
    }
    return writeCsvFile(path, rows, m_fields);
}

void GenreTaggerResults::exportCsvInteractive()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString path = QFileDialog::getSaveFileName(this, tr("Export to CSV"), QDir{dir}.filePath(u"genretagger.csv"_s),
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

void GenreTaggerResults::cancelActive()
{
    if(m_scanning) {
        stopScan();
        setHeadline(tr("Scan cancelled"));
        emit scanFinished();
    }
    else if(isDownloading()) {
        const auto awaited = std::exchange(m_awaitedModels, {});
        for(const ModelPack pack : awaited) {
            m_models->cancelDownload(pack);
        }
        m_progressBar->setVisible(false);
        setHeadline(tr("Download cancelled"));
    }
    else if(m_saving) {
        m_writeCancelled = true;
        setHeadline(tr("Cancelling…"));
        if(m_writeCancel) {
            m_writeCancel();
        }
    }
}

QList<int> GenreTaggerResults::selectedSourceRows() const
{
    QList<int> rows;
    for(const QModelIndex& index : m_resultsView->selectionModel()->selectedRows()) {
        rows.append(m_proxyModel->mapToSource(index).row());
    }
    return rows;
}

void GenreTaggerResults::setHeadline(const QString& headline)
{
    m_headline = headline;
    updateSummary();
}

void GenreTaggerResults::updateSummary()
{
    m_status->setText(m_saving || m_resultsModel->rowCount() == 0
                          ? m_headline
                          : m_headline + u" · " + m_resultsModel->summary());

    m_savePlan = {};
    QString info;
    if(!m_scanning && !m_saving) {
        m_savePlan = m_resultsModel->savePlan();
        if(const auto files = m_savePlan.rows.size(); files > 0) {
            const auto hidden = std::ranges::count_if(m_savePlan.rows, [this](int row) {
                return !m_proxyModel->mapFromSource(m_resultsModel->index(row, 0)).isValid();
            });
            info = tr("Save writes %1 file(s)").arg(files);
            if(hidden > 0) {
                info += u" (" + tr("%1 hidden by the filter").arg(hidden) + u')';
            }
        }
    }
    m_saveInfo->setText(info);
    if(!m_scanning && !m_saving) {
        fitStatusColumn();
    }
    updateButtons();
}

void GenreTaggerResults::fitStatusColumn()
{
    constexpr int Column = std::to_underlying(GenreTaggerResultsModel::Column::Status);
    // Through the base class: QTableView makes the function protected.
    const QAbstractItemView* view = m_resultsView;
    if(const int needed = view->sizeHintForColumn(Column); needed > m_resultsView->columnWidth(Column)) {
        m_resultsView->setColumnWidth(Column, needed);
    }
}

void GenreTaggerResults::updateButtons()
{
    const bool busy = m_scanning || m_saving || isDownloading();
    m_analyzeButton->setEnabled(!busy);
    for(const Field field : AllFields) {
        m_overwrite[field]->setEnabled(!busy);
    }
    m_cancelButton->setEnabled(m_scanning || isDownloading() || (m_saving && !m_writeCancelled));
    m_saveButton->setEnabled(!busy && !m_savePlan.rows.isEmpty());
    m_exportButton->setEnabled(!busy && m_resultsModel->rowCount() > 0);
    // The files being saved were chosen when saving started.
    m_resultsView->setEditTriggers(m_saving ? QAbstractItemView::NoEditTriggers
                                            : QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
}

void GenreTaggerResults::closeEvent(QCloseEvent* event)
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

void GenreTaggerResults::setupContextMenu()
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
        const QString paths = collect([](const GenreResult& r) { return r.track.filepath(); });

        QMenu menu{this};
        for(const Field field : AllFields) {
            if(m_fields[field]) {
                addFieldMenu(menu, field, rows);
            }
        }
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
        for(const Field field : AllFields) {
            if(m_fields[field]) {
                addCopy(tr("Copy %1").arg(fieldName(field)),
                        collect([field](const GenreResult& r) { return joinValues(r.changes[field].shown); }));
            }
        }

        menu.exec(m_resultsView->viewport()->mapToGlobal(pos));
    });
}

void GenreTaggerResults::addFieldMenu(QMenu& menu, Field field, const QList<int>& rows)
{
    QMenu* fieldMenu    = menu.addMenu(fieldName(field));
    const auto editable = [this, field](int row) {
        return m_resultsModel->index(row, GenreTaggerResultsModel::valueColumn(field)).flags()
            .testFlag(Qt::ItemIsEditable);
    };
    fieldMenu->setEnabled(!m_saving && std::ranges::any_of(rows, editable));

    if(const int row = rows.constFirst(); rows.size() == 1) {
        const GenreResult& result = m_resultsModel->resultAt(row);
        for(const ScoredName& suggestion :
            result.suggestions[field].first(std::min(SuggestionsShown, result.suggestions[field].size()))) {
            QString text = suggestionText(suggestion);
            auto* action = fieldMenu->addAction(text.replace(u'&', u"&&"_s));
            action->setCheckable(true);
            action->setChecked(result.changes[field].shown.contains(suggestion.name));
            QObject::connect(action, &QAction::triggered, m_resultsModel, [this, row, field, name = suggestion.name]() {
                m_resultsModel->toggleValue(row, field, name);
            });
        }
        fieldMenu->addSeparator();
    }
    auto* clear = fieldMenu->addAction(tr("Clear (Do Not Write)"));
    QObject::connect(clear, &QAction::triggered, m_resultsModel, [this, rows, field, editable]() {
        QList<int> cleared;
        std::ranges::copy_if(rows, std::back_inserter(cleared), editable);
        m_resultsModel->editRows(cleared, field, {});
    });
}

QSize GenreTaggerResults::sizeHint() const
{
    return {1180, 640};
}

} // namespace Fooyin::GenreTagger

#include "moc_genretaggerresults.cpp"
