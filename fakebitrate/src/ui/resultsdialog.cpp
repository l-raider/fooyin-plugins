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

#include "resultsdialog.h"

#include "fakebitratedefs.h"
#include "scan/fakebitratescanner.h"
#include "spectrogram/spectrogramcontroller.h"
#include "spectrogram/spectrogramviewer.h"
#include "spectrogram/spectrogramwidget.h"
#include "ui/csvexport.h"
#include "ui/resultsmodel.h"
#include "ui/verdicttext.h"

#include <core/coresettings.h>

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QSplitter>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QUrl>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {

namespace {

constexpr int SpectrogramColumns       = 2400;
constexpr int MaxViewerWindows         = 5;
constexpr int InitialTableHeight       = 330;
constexpr int InitialSpectrogramHeight = 430;

//! Paints the confidence column as a small bar in the verdict colour.
class ConfidenceDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        // Background and selection from the style, without the text.
        QStyleOptionViewItem background = option;
        initStyleOption(&background, index);
        background.text.clear();
        const QWidget* widget = background.widget;
        (widget ? widget->style() : QApplication::style())
            ->drawControl(QStyle::CE_ItemViewItem, &background, painter, widget);

        const int confidence = index.data(ResultsModel::ConfidenceRole).toInt();
        if(confidence < 0) {
            return;
        }
        const auto severity = static_cast<Severity>(index.data(ResultsModel::SeverityRole).toInt());
        const QRect area    = option.rect.adjusted(6, 0, -6, 0);
        const QRect bar{area.left(), area.center().y() - 3, std::min(54, area.width() / 2), 7};

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(option.palette.color(QPalette::Mid));
        painter->drawRoundedRect(bar, 2, 2);
        painter->setBrush(severityColour(severity));
        painter->drawRoundedRect(QRect{bar.topLeft(), QSize{bar.width() * confidence / 100, bar.height()}}, 2, 2);
        painter->setPen(option.state.testFlag(QStyle::State_Selected) ? option.palette.color(QPalette::HighlightedText)
                                                                      : option.palette.color(QPalette::Text));
        painter->drawText(area.adjusted(bar.width() + 6, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft,
                          index.data(Qt::DisplayRole).toString());
        painter->restore();
    }

    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        size.setWidth(size.width() + 64);
        return size;
    }
};

QString formatSeconds(std::chrono::milliseconds elapsed)
{
    return QString::number(static_cast<double>(elapsed.count()) / 1000.0, 'f', 1);
}

} // namespace

ResultsDialog::ResultsDialog(std::shared_ptr<AudioLoader> audioLoader, MetadataWriter writer, TrackList tracks,
                             QWidget* parent)
    : QDialog{parent}
    , m_audioLoader{std::move(audioLoader)}
    , m_tracks{std::move(tracks)}
    , m_settings{FakeBitrateSettings::load()}
    , m_model{new ResultsModel(this)}
    , m_proxy{new ResultsFilterModel(this)}
    , m_view{new QTableView(this)}
    , m_splitter{new QSplitter(Qt::Vertical, this)}
    , m_spectrogram{new SpectrogramWidget(this)}
    , m_controller{new SpectrogramController(m_audioLoader, m_spectrogram, this)}
    , m_tagWriter{new TagWriter(std::move(writer), this)}
    , m_status{new QLabel(this)}
    , m_progress{new QProgressBar(this)}
    , m_analyzeButton{new QPushButton(tr("&Analyze"), this)}
    , m_viewerButton{new QPushButton(tr("Open in Spectrogram &Viewer…"), this)}
    , m_spectrogramToggle{new QCheckBox(tr("Show spectro&gram"), this)}
    , m_filter{new QComboBox(this)}
    , m_exportButton{new QPushButton(tr("Export to &CSV…"), this)}
    , m_saveButton{new QPushButton(tr("&Save Verdict to Tags"), this)}
    , m_cancelButton{new QPushButton(tr("Cancel"), this)}
    , m_closeButton{new QPushButton(tr("Close"), this)}
{
    setWindowTitle(tr("Fake Bitrate Detector"));
    setModal(false);

    m_proxy->setSourceModel(m_model);
    m_view->setModel(m_proxy);
    m_view->setSortingEnabled(true);
    m_view->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setWordWrap(false);
    m_view->verticalHeader()->hide();
    m_view->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_view->horizontalHeader()->setStretchLastSection(true);
    m_view->setItemDelegateForColumn(std::to_underlying(ResultsModel::Column::Confidence), new ConfidenceDelegate(m_view));
    m_view->sortByColumn(std::to_underlying(ResultsModel::Column::Verdict), Qt::DescendingOrder);

    RenderOptions options;
    options.minDb        = m_settings.specMinDb;
    options.maxDb        = m_settings.specMaxDb;
    options.palette      = m_settings.specPalette;
    options.logFrequency = m_settings.specLogFrequency;
    m_spectrogram->setRenderOptions(options);
    m_spectrogram->setEncoderLinesVisible(m_settings.specEncoderLines);
    m_spectrogram->setMessage(tr("Select a track to show its spectrogram."));

    // Breeze drops the frame of a view inside a QSplitter; keep the table
    // outlined like the other plugins' result tables. Other styles ignore it.
    m_view->setProperty("_breeze_force_frame", true);
    m_splitter->addWidget(m_view);
    m_splitter->addWidget(m_spectrogram);
    m_splitter->setStretchFactor(0, 2);
    m_splitter->setStretchFactor(1, 3);
    m_splitter->setChildrenCollapsible(false);
    {
        const FySettings settings;
        if(!m_splitter->restoreState(settings.value(QLatin1String{SettingsKey::DialogSplitter}).toByteArray())) {
            m_splitter->setSizes({InitialTableHeight, InitialSpectrogramHeight});
        }
    }

    m_spectrogramToggle->setObjectName(u"showSpectrogram"_s);
    m_spectrogramToggle->setToolTip(tr("Show the selected track's spectrogram below the table"));
    {
        const FySettings settings;
        const bool shown = settings.value(QLatin1String{SettingsKey::DialogSpectrogram}, true).toBool();
        m_spectrogramToggle->setChecked(shown);
        m_spectrogram->setVisible(shown);
    }

    m_filter->addItem(tr("Show: All"));
    m_filter->addItem(tr("Show: Suspicious only"));

    m_progress->setTextVisible(false);
    m_progress->setMaximumWidth(220);
    m_progress->setVisible(false);
    m_closeButton->setDefault(true);
    m_cancelButton->setEnabled(false);

    auto* statusRow = new QHBoxLayout;
    statusRow->addWidget(m_progress);
    statusRow->addWidget(m_status, 1);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(m_analyzeButton);
    buttons->addWidget(m_viewerButton);
    buttons->addWidget(m_filter);
    buttons->addWidget(m_spectrogramToggle);
    buttons->addStretch();
    buttons->addWidget(m_exportButton);
    buttons->addWidget(m_saveButton);
    buttons->addWidget(m_cancelButton);
    buttons->addWidget(m_closeButton);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(m_splitter, 1);
    layout->addLayout(statusRow);
    layout->addLayout(buttons);

    QObject::connect(m_analyzeButton, &QPushButton::clicked, this, &ResultsDialog::startScan);
    QObject::connect(m_viewerButton, &QPushButton::clicked, this, &ResultsDialog::openViewerForSelection);
    QObject::connect(m_exportButton, &QPushButton::clicked, this, &ResultsDialog::exportCsvInteractive);
    QObject::connect(m_saveButton, &QPushButton::clicked, this, &ResultsDialog::saveToTags);
    QObject::connect(m_cancelButton, &QPushButton::clicked, this, &ResultsDialog::cancelActive);
    QObject::connect(m_closeButton, &QPushButton::clicked, this, &QDialog::close);
    QObject::connect(m_spectrogramToggle, &QCheckBox::toggled, this, &ResultsDialog::setSpectrogramShown);
    QObject::connect(m_filter, &QComboBox::currentIndexChanged, this,
                     [this](int index) { m_proxy->setSuspiciousOnly(index == 1); });
    QObject::connect(m_view->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this]() {
        showSelected();
        updateButtons();
    });
    QObject::connect(m_tagWriter, &TagWriter::progress, this, [this](int done, int total) {
        m_progress->setRange(0, total);
        m_progress->setValue(done);
        m_status->setText(tr("Writing tags %1 / %2…").arg(done).arg(total));
    });
    QObject::connect(m_tagWriter, &TagWriter::finished, this, &ResultsDialog::onSaveFinished);

    setupContextMenu();
    updateButtons();
    m_status->setText(tr("%1 track(s) selected.").arg(m_tracks.size()));
    resize(sizeHint());
}

ResultsDialog::~ResultsDialog() = default;

ResultsModel* ResultsDialog::model() const
{
    return m_model;
}

QTableView* ResultsDialog::view() const
{
    return m_view;
}

SpectrogramWidget* ResultsDialog::spectrogram() const
{
    return m_spectrogram;
}

SpectrogramController* ResultsDialog::spectrogramController() const
{
    return m_controller;
}

bool ResultsDialog::isScanning() const
{
    return m_scanner != nullptr;
}

bool ResultsDialog::isSaving() const
{
    return m_tagWriter->isRunning();
}

void ResultsDialog::startScan()
{
    if(isScanning() || isSaving() || m_tracks.empty()) {
        return;
    }

    m_settings = FakeBitrateSettings::load();
    m_model->clear();
    m_controller->clear(tr("Select a track to show its spectrogram."));
    m_done      = 0;
    m_scanStart = std::chrono::steady_clock::now();

    m_scanner = new FakeBitrateScanner(m_audioLoader, this);
    QObject::connect(m_scanner, &FakeBitrateScanner::trackScanned, this, &ResultsDialog::onTrackScanned);
    QObject::connect(m_scanner, &FakeBitrateScanner::scanFinished, this, &ResultsDialog::onScanFinished);

    const int threads = m_settings.threadCount();
    m_progress->setRange(0, static_cast<int>(m_tracks.size()));
    m_progress->setValue(0);
    m_progress->setVisible(true);
    m_status->setText(tr("Analysing %1 track(s) with %2 thread(s)…").arg(m_tracks.size()).arg(threads));
    m_scanner->scanTracks(m_tracks, ScanOptions::fromSettings(m_settings), threads);
    updateButtons();
}

void ResultsDialog::onTrackScanned(const TrackResult& result)
{
    m_model->appendResult(result);
    ++m_done;
    m_progress->setValue(m_done);
    m_status->setText(tr("Analysed %1 / %2 · %3").arg(m_done).arg(m_tracks.size()).arg(m_model->summary()));
    if(m_done == 1) {
        m_view->resizeColumnsToContents();
    }
}

void ResultsDialog::onScanFinished()
{
    if(!m_scanner) {
        return;
    }
    m_scanner->deleteLater();
    m_scanner = nullptr;

    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - m_scanStart);
    m_progress->setVisible(false);
    m_view->resizeColumnsToContents();
    m_status->setText(tr("Done in %1 s · %2").arg(formatSeconds(elapsed), m_model->summary()));
    if(!m_view->selectionModel()->hasSelection() && m_proxy->rowCount() > 0) {
        m_view->selectRow(0);
    }
    updateButtons();
    emit scanFinished();
}

void ResultsDialog::cancelActive()
{
    if(m_scanner) {
        QObject::disconnect(m_scanner, nullptr, this, nullptr);
        m_scanner->close();
        m_scanner->deleteLater();
        m_scanner = nullptr;
        m_progress->setVisible(false);
        m_status->setText(tr("Scan cancelled · %1").arg(m_model->summary()));
        emit scanFinished();
    }
    else if(isSaving()) {
        m_tagWriter->cancel();
        m_status->setText(tr("Cancelling…"));
    }
    updateButtons();
}

QList<int> ResultsDialog::selectedSourceRows() const
{
    QList<int> rows;
    for(const QModelIndex& index : m_view->selectionModel()->selectedRows()) {
        rows.append(m_proxy->mapToSource(index).row());
    }
    return rows;
}

void ResultsDialog::setSpectrogramShown(bool shown)
{
    FySettings settings;
    settings.setValue(QLatin1String{SettingsKey::DialogSpectrogram}, shown);
    m_spectrogram->setVisible(shown);
    if(shown) {
        showSelected();
    }
    else {
        // Stop rendering a spectrogram nobody can see.
        m_controller->clear(tr("Select a track to show its spectrogram."));
    }
}

void ResultsDialog::showSelected()
{
    if(!m_spectrogramToggle->isChecked()) {
        return;
    }

    const QModelIndex current = m_view->selectionModel()->currentIndex();
    const QList<int> rows     = selectedSourceRows();
    const int row = current.isValid() && m_view->selectionModel()->isRowSelected(current.row())
                      ? m_proxy->mapToSource(current).row()
                      : (rows.isEmpty() ? -1 : rows.constFirst());
    if(row < 0) {
        return;
    }

    const TrackResult& result = m_model->resultAt(row);
    if(result.status != TrackResult::Status::Analysed && result.status != TrackResult::Status::Skipped) {
        m_controller->clear(result.error.isEmpty() ? combinedVerdictText(result) : result.error);
        return;
    }

    QStringList description{result.formatDescription, combinedVerdictText(result)};
    if(result.analysis.confidence > 0) {
        description.append(tr("confidence %1%").arg(result.analysis.confidence));
    }
    m_spectrogram->setHeader(displayFileName(result.track), description.join(u" · "_s));

    const SpectrogramParams params{.fftSize = m_settings.specFftSize,
                                   .window  = m_settings.specWindow,
                                   .channel = m_settings.specChannel,
                                   .columns = SpectrogramColumns};
    std::optional<AnalysisResult> known;
    if(result.status == TrackResult::Status::Analysed) {
        known = result.analysis;
    }
    m_controller->show(result.track, params, ScanOptions::fromSettings(m_settings).analysis, known);
}

void ResultsDialog::openViewerForSelection()
{
    int opened{0};
    for(const int row : selectedSourceRows()) {
        if(opened == MaxViewerWindows) {
            break;
        }
        const TrackResult& result = m_model->resultAt(row);
        std::optional<AnalysisResult> known;
        if(result.status == TrackResult::Status::Analysed) {
            known = result.analysis;
        }
        auto* viewer = new SpectrogramViewer(m_audioLoader, result.track, known, this);
        viewer->setAttribute(Qt::WA_DeleteOnClose);
        viewer->show();
        ++opened;
    }
}

void ResultsDialog::saveToTags()
{
    if(isSaving() || isScanning()) {
        return;
    }
    const QList<TrackResult> toSave = m_model->resultsToSave();
    if(toSave.isEmpty()) {
        return;
    }

    TrackList tracks;
    QHash<QString, QString> values;
    for(const auto& result : toSave) {
        tracks.push_back(result.track);
        values.insert(result.track.uniqueFilepath(), formatTagValue(m_settings.tagFormat, result));
    }

    m_progress->setRange(0, static_cast<int>(values.size()));
    m_progress->setValue(0);
    m_progress->setVisible(true);
    m_status->setText(tr("Preparing to write %1 tag(s)…").arg(values.size()));
    m_tagWriter->start(tracks, m_settings.tagField, values);
    updateButtons();
}

void ResultsDialog::onSaveFinished(const TagWriteSummary& summary)
{
    m_model->markSaved(summary.savedPaths, summary.values);

    // Keep the dialog's tracks in sync so a re-scan sees the stored tag.
    for(Track& track : m_tracks) {
        const QString key = track.uniqueFilepath();
        if(summary.savedPaths.contains(key)) {
            track.replaceExtraTag(m_settings.tagField, summary.values.value(key));
        }
    }

    const int skipped = m_model->nonWritableCount();
    QString text;
    if(summary.cancelled) {
        text = tr("Tag write cancelled (%1 / %2 saved).").arg(summary.savedPaths.size()).arg(summary.total);
    }
    else if(summary.failed == 0) {
        text = tr("Saved %1 tag(s) to %2.").arg(summary.savedPaths.size()).arg(m_settings.tagField);
    }
    else {
        text = tr("Saved %1 / %2 tag(s); %3 failed.").arg(summary.succeeded).arg(summary.total).arg(summary.failed);
        text += u' ' + failedTagWriteHint();
    }
    if(skipped > 0) {
        text += u' ' + tr("Skipped %1 read-only track(s).").arg(skipped);
    }
    m_status->setText(text);
    m_progress->setVisible(false);
    updateButtons();
    emit saveFinished();
}

QString ResultsDialog::exportCsv(const QString& path) const
{
    QList<TrackResult> rows;
    for(int row{0}; row < m_proxy->rowCount(); ++row) {
        rows.append(m_model->resultAt(m_proxy->mapToSource(m_proxy->index(row, 0)).row()));
    }
    return writeCsvFile(path, rows);
}

void ResultsDialog::exportCsvInteractive()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString path = QFileDialog::getSaveFileName(this, tr("Export to CSV"), QDir{dir}.filePath(u"fakebitrate.csv"_s),
                                                tr("CSV files (*.csv);;All files (*)"));
    if(path.isEmpty()) {
        return;
    }
    if(!path.endsWith(u".csv"_s, Qt::CaseInsensitive)) {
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
        m_status->setText(tr("Exported %1 row(s) to %2.").arg(m_proxy->rowCount()).arg(QFileInfo{path}.fileName()));
    }
}

void ResultsDialog::setupContextMenu()
{
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(m_view, &QTableView::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QModelIndex index = m_view->indexAt(pos);
        if(!index.isValid()) {
            return;
        }
        const QList<int> rows = selectedSourceRows();
        if(rows.isEmpty()) {
            return;
        }

        QMenu menu{this};
        auto* viewer   = menu.addAction(tr("Open in Spectrogram Viewer…"));
        auto* folder   = menu.addAction(tr("Open Containing Folder"));
        menu.addSeparator();
        auto* copyPath = menu.addAction(rows.size() > 1 ? tr("Copy File Paths") : tr("Copy File Path"));
        auto* copyTag  = menu.addAction(tr("Copy Verdict"));

        QObject::connect(viewer, &QAction::triggered, this, &ResultsDialog::openViewerForSelection);
        QObject::connect(folder, &QAction::triggered, this, [this, rows]() {
            const QString dir = QFileInfo{m_model->resultAt(rows.constFirst()).track.filepath()}.absolutePath();
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
        });
        QObject::connect(copyPath, &QAction::triggered, this, [this, rows]() {
            QStringList paths;
            for(const int row : rows) {
                const QString path = m_model->resultAt(row).track.filepath();
                if(!paths.contains(path)) {
                    paths.append(path);
                }
            }
            QApplication::clipboard()->setText(paths.join(u'\n'));
        });
        QObject::connect(copyTag, &QAction::triggered, this, [this, rows]() {
            QStringList values;
            for(const int row : rows) {
                const TrackResult& result = m_model->resultAt(row);
                if(result.status == TrackResult::Status::Analysed) {
                    values.append(formatTagValue(m_settings.tagFormat, result));
                }
                else if(result.status == TrackResult::Status::Skipped && !result.storedTag.isEmpty()) {
                    values.append(result.storedTag);
                }
                else {
                    values.append(combinedVerdictText(result));
                }
            }
            QApplication::clipboard()->setText(values.join(u'\n'));
        });

        menu.exec(m_view->viewport()->mapToGlobal(pos));
    });
}

void ResultsDialog::updateButtons()
{
    const bool busy         = isScanning() || isSaving();
    const bool hasSelection = m_view->selectionModel()->hasSelection();
    m_analyzeButton->setEnabled(!busy);
    m_cancelButton->setEnabled(busy);
    m_saveButton->setEnabled(!busy && !m_model->resultsToSave().isEmpty());
    m_exportButton->setEnabled(!busy && m_model->rowCount() > 0);
    m_viewerButton->setEnabled(hasSelection);
}

void ResultsDialog::closeEvent(QCloseEvent* event)
{
    if(m_scanner) {
        QObject::disconnect(m_scanner, nullptr, this, nullptr);
        m_scanner->close();
        m_scanner->deleteLater();
        m_scanner = nullptr;
    }
    if(isSaving()) {
        m_tagWriter->cancel();
    }
    if(m_spectrogramToggle->isChecked()) {
        // Hidden, the pane has no size worth restoring.
        FySettings settings;
        settings.setValue(QLatin1String{SettingsKey::DialogSplitter}, m_splitter->saveState());
    }
    QDialog::closeEvent(event);
}

QSize ResultsDialog::sizeHint() const
{
    return {1180, 820};
}

} // namespace Fooyin::FakeBitrate

#include "moc_resultsdialog.cpp"
