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

#include "spectrogramviewer.h"

#include "scan/fakebitrateworker.h"
#include "spectrogram/palette.h"
#include "spectrogram/spectrogramcontroller.h"
#include "spectrogram/spectrogramwidget.h"
#include "ui/verdicttext.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QShortcut>
#include <QSpinBox>
#include <QStandardPaths>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {

namespace {

template <typename Enum>
void selectData(QComboBox* box, Enum value)
{
    const int index = box->findData(static_cast<int>(std::to_underlying(value)));
    box->setCurrentIndex(std::max(0, index));
}

template <typename Enum>
Enum currentEnum(const QComboBox* box)
{
    return static_cast<Enum>(box->currentData().toInt());
}

QString windowName(SpectrogramWindow window)
{
    return window == SpectrogramWindow::BlackmanHarris ? u"Blackman-Harris"_s : u"Hann"_s;
}

} // namespace

SpectrogramViewer::SpectrogramViewer(std::shared_ptr<AudioLoader> audioLoader, const Track& track,
                                     std::optional<AnalysisResult> known, QWidget* parent)
    : QWidget{parent, Qt::Window}
    , m_track{track}
    , m_known{std::move(known)}
    , m_settings{FakeBitrateSettings::load()}
    , m_spectrogram{new SpectrogramWidget(this)}
    , m_controller{new SpectrogramController(std::move(audioLoader), m_spectrogram, this)}
    , m_channel{new QComboBox(this)}
    , m_fftSize{new QComboBox(this)}
    , m_window{new QComboBox(this)}
    , m_palette{new QComboBox(this)}
    , m_minDb{new QSpinBox(this)}
    , m_maxDb{new QSpinBox(this)}
    , m_encoderLines{new QCheckBox(tr("Encoder lines"), this)}
    , m_logFrequency{new QCheckBox(tr("Log frequency"), this)}
    , m_exportButton{new QPushButton(tr("Export PNG…"), this)}
    , m_progress{new QProgressBar(this)}
    , m_status{new QLabel(this)}
{
    setWindowTitle(tr("Spectrogram — %1").arg(displayFileName(track)));
    setObjectName(u"FakeBitrateSpectrogramViewer"_s);

    m_channel->addItem(tr("Mix"), static_cast<int>(SpectrogramChannel::Mix));
    m_channel->addItem(tr("Left"), static_cast<int>(SpectrogramChannel::Left));
    m_channel->addItem(tr("Right"), static_cast<int>(SpectrogramChannel::Right));
    m_channel->addItem(tr("Side (L−R)"), static_cast<int>(SpectrogramChannel::Side));
    for(const int size : {1024, 2048, 4096, 8192, 16384}) {
        m_fftSize->addItem(QString::number(size), size);
    }
    m_window->addItem(u"Hann"_s, static_cast<int>(SpectrogramWindow::Hann));
    m_window->addItem(u"Blackman-Harris"_s, static_cast<int>(SpectrogramWindow::BlackmanHarris));
    for(const auto kind : {PaletteKind::Sox, PaletteKind::Spectrum, PaletteKind::Magma, PaletteKind::Mono}) {
        m_palette->addItem(paletteName(kind), static_cast<int>(kind));
    }
    m_minDb->setRange(-200, -10);
    m_minDb->setSuffix(u" dB"_s);
    m_maxDb->setRange(-190, 20);
    m_maxDb->setSuffix(u" dB"_s);

    selectData(m_channel, m_settings.specChannel);
    m_fftSize->setCurrentIndex(std::max(0, m_fftSize->findData(m_settings.specFftSize)));
    selectData(m_window, m_settings.specWindow);
    selectData(m_palette, m_settings.specPalette);
    m_minDb->setValue(m_settings.specMinDb);
    m_maxDb->setValue(m_settings.specMaxDb);
    m_encoderLines->setChecked(m_settings.specEncoderLines);
    m_logFrequency->setChecked(m_settings.specLogFrequency);

    m_progress->setRange(0, 100);
    m_progress->setTextVisible(false);
    m_progress->setMaximumWidth(160);
    m_status->setText(
        tr("Wheel: zoom time · Ctrl+wheel: zoom frequency · drag: pan · double-click: reset · Ctrl+S: export · Esc: close"));
    m_status->setStyleSheet(u"color: gray"_s);

    auto* toolbar = new QHBoxLayout;
    toolbar->addWidget(new QLabel(tr("Channel"), this));
    toolbar->addWidget(m_channel);
    toolbar->addWidget(new QLabel(tr("FFT"), this));
    toolbar->addWidget(m_fftSize);
    toolbar->addWidget(new QLabel(tr("Window"), this));
    toolbar->addWidget(m_window);
    toolbar->addWidget(new QLabel(tr("Palette"), this));
    toolbar->addWidget(m_palette);
    toolbar->addWidget(new QLabel(tr("Range"), this));
    toolbar->addWidget(m_minDb);
    toolbar->addWidget(new QLabel(u"…"_s, this));
    toolbar->addWidget(m_maxDb);
    toolbar->addWidget(m_encoderLines);
    toolbar->addWidget(m_logFrequency);
    toolbar->addStretch();
    toolbar->addWidget(m_exportButton);

    auto* statusRow = new QHBoxLayout;
    statusRow->addWidget(m_progress);
    statusRow->addWidget(m_status, 1);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(toolbar);
    layout->addWidget(m_spectrogram, 1);
    layout->addLayout(statusRow);

    const auto regenerateLater = [this]() {
        saveSettings();
        regenerate();
    };
    const auto rerender = [this]() {
        saveSettings();
        applyDisplaySettings();
    };
    QObject::connect(m_channel, &QComboBox::currentIndexChanged, this, regenerateLater);
    QObject::connect(m_fftSize, &QComboBox::currentIndexChanged, this, regenerateLater);
    QObject::connect(m_window, &QComboBox::currentIndexChanged, this, regenerateLater);
    QObject::connect(m_palette, &QComboBox::currentIndexChanged, this, rerender);
    QObject::connect(m_minDb, &QSpinBox::valueChanged, this, rerender);
    QObject::connect(m_maxDb, &QSpinBox::valueChanged, this, rerender);
    QObject::connect(m_encoderLines, &QCheckBox::toggled, this, rerender);
    QObject::connect(m_logFrequency, &QCheckBox::toggled, this, rerender);
    QObject::connect(m_exportButton, &QPushButton::clicked, this, &SpectrogramViewer::exportPngInteractive);
    QObject::connect(new QShortcut(QKeySequence::Save, this), &QShortcut::activated, this,
                     &SpectrogramViewer::exportPngInteractive);
    QObject::connect(new QShortcut(QKeySequence::Close, this), &QShortcut::activated, this, &QWidget::close);
    QObject::connect(new QShortcut(QKeySequence{Qt::Key_Escape}, this), &QShortcut::activated, this, &QWidget::close);

    QObject::connect(m_controller, &SpectrogramController::progressChanged, m_progress, &QProgressBar::setValue);
    QObject::connect(m_controller, &SpectrogramController::analysisReady, this, [this]() { updateHeader(); });
    QObject::connect(m_controller, &SpectrogramController::generationFinished, this, [this](const QString& error) {
        m_progress->setVisible(false);
        if(!error.isEmpty()) {
            m_status->setText(error);
        }
    });

    resize(1180, 640);
    applyDisplaySettings();
    regenerate();
}

SpectrogramViewer::~SpectrogramViewer() = default;

SpectrogramWidget* SpectrogramViewer::spectrogram() const
{
    return m_spectrogram;
}

SpectrogramController* SpectrogramViewer::controller() const
{
    return m_controller;
}

void SpectrogramViewer::regenerate()
{
    const SpectrogramParams params{.fftSize = m_fftSize->currentData().toInt(),
                                   .window  = currentEnum<SpectrogramWindow>(m_window),
                                   .channel = currentEnum<SpectrogramChannel>(m_channel)};
    m_progress->setVisible(true);
    m_progress->setValue(0);
    m_controller->show(m_track, params, ScanOptions::fromSettings(m_settings).analysis, m_known);
    updateHeader();
}

void SpectrogramViewer::applyDisplaySettings()
{
    RenderOptions options  = m_spectrogram->renderOptions();
    options.minDb          = m_minDb->value();
    options.maxDb          = std::max(m_maxDb->value(), m_minDb->value() + 10);
    options.palette        = currentEnum<PaletteKind>(m_palette);
    options.logFrequency   = m_logFrequency->isChecked();
    m_spectrogram->setRenderOptions(options);
    m_spectrogram->setEncoderLinesVisible(m_encoderLines->isChecked());
}

void SpectrogramViewer::saveSettings()
{
    m_settings.specChannel      = currentEnum<SpectrogramChannel>(m_channel);
    m_settings.specFftSize      = m_fftSize->currentData().toInt();
    m_settings.specWindow       = currentEnum<SpectrogramWindow>(m_window);
    m_settings.specPalette      = currentEnum<PaletteKind>(m_palette);
    m_settings.specMinDb        = m_minDb->value();
    m_settings.specMaxDb        = m_maxDb->value();
    m_settings.specEncoderLines = m_encoderLines->isChecked();
    m_settings.specLogFrequency = m_logFrequency->isChecked();

    FakeBitrateSettings stored = FakeBitrateSettings::load();
    stored.specChannel         = m_settings.specChannel;
    stored.specFftSize         = m_settings.specFftSize;
    stored.specWindow          = m_settings.specWindow;
    stored.specPalette         = m_settings.specPalette;
    stored.specMinDb           = m_settings.specMinDb;
    stored.specMaxDb           = m_settings.specMaxDb;
    stored.specEncoderLines    = m_settings.specEncoderLines;
    stored.specLogFrequency    = m_settings.specLogFrequency;
    stored.save();
}

void SpectrogramViewer::updateHeader()
{
    StreamInfo stream{.sampleRate    = m_track.sampleRate(),
                      .channels      = m_track.channels(),
                      .containerBits = m_track.bitDepth(),
                      .lossless      = m_track.encoding().compare(u"Lossy"_s, Qt::CaseInsensitive) != 0,
                      .declaredKbps  = m_track.bitrate()};
    QStringList parts{describeFormat(m_track, stream)};
    if(stream.lossless && m_track.bitrate() > 0) {
        parts.append(tr("%1 kbps").arg(m_track.bitrate()));
    }
    parts.append(m_channel->currentText());
    parts.append(u"W:%1"_s.arg(m_fftSize->currentText()));
    parts.append(u"F:%1"_s.arg(windowName(currentEnum<SpectrogramWindow>(m_window))));
    if(const auto analysis = m_controller->currentAnalysis()) {
        TrackResult result;
        result.status   = TrackResult::Status::Analysed;
        result.analysis = *analysis;
        parts.append(combinedVerdictText(result));
    }
    m_spectrogram->setHeader(displayFileName(m_track), parts.join(u" · "_s));
}

bool SpectrogramViewer::exportPng(const QString& path) const
{
    const QImage image = m_spectrogram->renderImage(m_spectrogram->size(), std::max<qreal>(1.0, devicePixelRatioF()));
    return image.save(path, "PNG");
}

void SpectrogramViewer::exportPngInteractive()
{
    const QString dir      = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString suggested = QDir{dir}.filePath(QFileInfo{displayFileName(m_track)}.completeBaseName() + u".png"_s);
    QString path = QFileDialog::getSaveFileName(this, tr("Export Spectrogram"), suggested, tr("PNG images (*.png)"));
    if(path.isEmpty()) {
        return;
    }
    if(!path.endsWith(u".png"_s, Qt::CaseInsensitive)) {
        // The dialog only confirmed overwriting the name without the suffix.
        path += u".png"_s;
        if(QFileInfo::exists(path)
           && QMessageBox::question(this, tr("Export Spectrogram"), tr("%1 already exists. Overwrite it?").arg(path))
                  != QMessageBox::Yes) {
            return;
        }
    }
    if(!exportPng(path)) {
        QMessageBox::warning(this, tr("Export Spectrogram"), tr("Could not write %1.").arg(path));
    }
}

} // namespace Fooyin::FakeBitrate

#include "moc_spectrogramviewer.cpp"
