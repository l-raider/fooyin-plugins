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

#include "settingsdialog.h"

#include <core/track.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSlider>
#include <QThread>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {

SettingsDialog::SettingsDialog(QWidget* parent)
    : QDialog{parent}
    , m_loaded{FakeBitrateSettings::load()}
    , m_mode{new QComboBox(this)}
    , m_sensitivity{new QComboBox(this)}
    , m_checkLossy{new QCheckBox(tr("Check lossy files for inflated bitrates"), this)}
    , m_checkHiRes{new QCheckBox(tr("Detect upsampling and padded bit depth"), this)}
    , m_checkCodecGrid{new QCheckBox(tr("Look for MP3/AAC/Vorbis frame grids (catches full-band transcodes)"), this)}
    , m_useLossprint{new QCheckBox(tr("Use the lossprint neural classifier (catches Opus, MP2 and time-stretched "
                                      "transcodes)"),
                                   this)}
    , m_useLossprintLossy{new QCheckBox(tr("Also check MP3 and AAC files with lossprint (catches re-encodes from a "
                                           "lower bitrate)"),
                                        this)}
    , m_autoThreads{new QCheckBox(tr("Auto (one per CPU core)"), this)}
    , m_threads{new QSlider(Qt::Horizontal, this)}
    , m_threadLabel{new QLabel(this)}
    , m_tagField{new QLineEdit(this)}
    , m_tagFormat{new QLineEdit(this)}
    , m_skipTagged{new QCheckBox(tr("Skip tracks that already have the tag"), this)}
    , m_encoderLines{new QCheckBox(tr("Spectrogram encoder lines"), this)}
{
    setWindowTitle(tr("Fake Bitrate Detector Settings"));
    setModal(true);

    m_mode->addItem(tr("Full track (most accurate)"), static_cast<int>(AnalysisMode::Full));
    m_mode->addItem(tr("Sampled (%1 × %2 s windows, faster)")
                        .arg(FakeBitrateSettings::SampledWindows)
                        .arg(FakeBitrateSettings::SampledWindowSecond),
                    static_cast<int>(AnalysisMode::Sampled));
    m_sensitivity->addItem(tr("Conservative (fewer false positives)"), static_cast<int>(Sensitivity::Conservative));
    m_sensitivity->addItem(tr("Balanced"), static_cast<int>(Sensitivity::Balanced));
    m_sensitivity->addItem(tr("Aggressive (flags borderline cases)"), static_cast<int>(Sensitivity::Aggressive));

    const int maxThreads = std::max(1, QThread::idealThreadCount());
    m_threads->setRange(1, maxThreads);
    m_threads->setTickPosition(QSlider::TicksBelow);
    m_threads->setPageStep(1);

    m_tagField->setPlaceholderText(u"LOSSLESS_CHECK"_s);
    m_tagFormat->setPlaceholderText(u"%summary%"_s);
    m_tagFormat->setToolTip(tr("Tokens: %summary%, %verdict%, %cutoff%, %source%, %confidence%, %hires%"));

    auto* analysis = new QGroupBox(tr("Analysis"), this);
    auto* analysisForm = new QFormLayout(analysis);
    analysisForm->addRow(tr("Mode:"), m_mode);
    analysisForm->addRow(tr("Sensitivity:"), m_sensitivity);
    analysisForm->addRow(m_checkLossy);
    analysisForm->addRow(m_checkHiRes);
    analysisForm->addRow(m_checkCodecGrid);
    m_useLossprint->setToolTip(tr("lossprint 1.0 by Max Johnson (MIT): a small neural network that reads six 14.5 s "
                                  "windows of each lossless track. Adds about two seconds of CPU time per track."));
    analysisForm->addRow(m_useLossprint);
    m_useLossprintLossy->setToolTip(tr("Compares lossprint's estimate of the bitrate the audio really carries with "
                                       "the bitrate the file declares, catching e.g. a 128 kbps MP3 re-encoded at "
                                       "320 kbps that shows no low cutoff. Adds about two seconds per MP3/AAC "
                                       "track."));
    analysisForm->addRow(m_useLossprintLossy);

    auto* threadRow = new QHBoxLayout;
    threadRow->addWidget(m_threads, 1);
    threadRow->addWidget(m_threadLabel);
    auto* performance = new QGroupBox(tr("Performance"), this);
    auto* performanceForm = new QFormLayout(performance);
    performanceForm->addRow(m_autoThreads);
    performanceForm->addRow(tr("Files at once:"), threadRow);

    auto* tokens = new QLabel(tr("Tokens: %summary% %verdict% %cutoff% %source% %confidence% %hires%"), this);
    tokens->setStyleSheet(u"color: gray"_s);
    tokens->setWordWrap(true);
    auto* tagging = new QGroupBox(tr("Tagging"), this);
    auto* taggingForm = new QFormLayout(tagging);
    taggingForm->addRow(tr("Tag field:"), m_tagField);
    taggingForm->addRow(tr("Value format:"), m_tagFormat);
    taggingForm->addRow(QString{}, tokens);
    taggingForm->addRow(m_skipTagged);

    m_encoderLines->setToolTip(tr("Mark the cutoff frequencies of common MP3/AAC/Vorbis/Opus encoder settings on "
                                  "spectrograms"));
    auto* spectrogram     = new QGroupBox(tr("Spectrogram"), this);
    auto* spectrogramForm = new QFormLayout(spectrogram);
    spectrogramForm->addRow(m_encoderLines);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, this);
    QObject::connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);
    QObject::connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this,
                     &SettingsDialog::restoreDefaults);
    QObject::connect(m_autoThreads, &QCheckBox::toggled, this, &SettingsDialog::updateThreadLabel);
    QObject::connect(m_checkLossy, &QCheckBox::toggled, m_useLossprintLossy, &QWidget::setEnabled);
    QObject::connect(m_threads, &QSlider::valueChanged, this, &SettingsDialog::updateThreadLabel);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(analysis);
    layout->addWidget(performance);
    layout->addWidget(tagging);
    layout->addWidget(spectrogram);
    layout->addStretch();
    layout->addWidget(buttons);

    setSettings(m_loaded);
}

void SettingsDialog::setSettings(const FakeBitrateSettings& settings)
{
    m_mode->setCurrentIndex(std::max(0, m_mode->findData(static_cast<int>(settings.mode))));
    m_sensitivity->setCurrentIndex(std::max(0, m_sensitivity->findData(static_cast<int>(settings.sensitivity))));
    m_checkLossy->setChecked(settings.checkLossy);
    m_checkHiRes->setChecked(settings.checkHiRes);
    m_checkCodecGrid->setChecked(settings.checkCodecGrid);
    m_useLossprint->setChecked(settings.useLossprint);
    m_useLossprintLossy->setChecked(settings.useLossprintLossy);
    m_useLossprintLossy->setEnabled(settings.checkLossy);
    m_autoThreads->setChecked(settings.concurrencyAuto);
    m_threads->setValue(std::clamp(settings.concurrencyCount, m_threads->minimum(), m_threads->maximum()));
    m_tagField->setText(settings.tagField);
    m_tagFormat->setText(settings.tagFormat);
    m_skipTagged->setChecked(settings.skipTagged);
    m_encoderLines->setChecked(settings.specEncoderLines);
    updateThreadLabel();
}

FakeBitrateSettings SettingsDialog::currentSettings() const
{
    FakeBitrateSettings settings = m_loaded;
    settings.mode             = static_cast<AnalysisMode>(m_mode->currentData().toInt());
    settings.sensitivity      = static_cast<Sensitivity>(m_sensitivity->currentData().toInt());
    settings.checkLossy       = m_checkLossy->isChecked();
    settings.checkHiRes       = m_checkHiRes->isChecked();
    settings.checkCodecGrid   = m_checkCodecGrid->isChecked();
    settings.useLossprint     = m_useLossprint->isChecked();
    settings.useLossprintLossy = m_useLossprintLossy->isChecked();
    settings.concurrencyAuto  = m_autoThreads->isChecked();
    settings.concurrencyCount = m_threads->value();
    settings.tagField  = m_tagField->text().trimmed().isEmpty() ? FakeBitrateSettings{}.tagField : m_tagField->text().trimmed();
    settings.tagFormat = m_tagFormat->text().trimmed().isEmpty() ? FakeBitrateSettings{}.tagFormat : m_tagFormat->text().trimmed();
    settings.skipTagged = m_skipTagged->isChecked();
    settings.specEncoderLines = m_encoderLines->isChecked();
    return settings;
}

void SettingsDialog::restoreDefaults()
{
    FakeBitrateSettings defaults;
    // The viewer's other spectrogram preferences are not shown here; keep them.
    defaults.specFftSize      = m_loaded.specFftSize;
    defaults.specWindow       = m_loaded.specWindow;
    defaults.specPalette      = m_loaded.specPalette;
    defaults.specChannel      = m_loaded.specChannel;
    defaults.specMinDb        = m_loaded.specMinDb;
    defaults.specMaxDb        = m_loaded.specMaxDb;
    defaults.specLogFrequency = m_loaded.specLogFrequency;
    setSettings(defaults);
}

void SettingsDialog::updateThreadLabel()
{
    m_threads->setEnabled(!m_autoThreads->isChecked());
    const int value = m_autoThreads->isChecked() ? m_threads->maximum() : m_threads->value();
    m_threadLabel->setText(u"%1 / %2"_s.arg(value).arg(m_threads->maximum()));
}

void SettingsDialog::accept()
{
    const QString field = m_tagField->text().trimmed();
    if(!field.isEmpty() && !Track::isExtraTag(field)) {
        QMessageBox::warning(this, tr("Tag field"),
                             tr("%1 is a built-in field and cannot be used for the verdict. Choose a custom tag "
                                "name such as LOSSLESS_CHECK.")
                                 .arg(field));
        m_tagField->setFocus();
        return;
    }
    currentSettings().save();
    QDialog::accept();
}

} // namespace Fooyin::FakeBitrate

#include "moc_settingsdialog.cpp"
