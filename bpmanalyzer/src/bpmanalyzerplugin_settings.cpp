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

#include "bpmanalyzerplugin_settings.h"

#include "bpmanalyzerdefs.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSlider>
#include <QSpinBox>
#include <QThread>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Fooyin::BpmAnalyzer {

namespace {

QString algorithmLabel(BpmAlgorithm algorithm)
{
    switch(algorithm) {
        case BpmAlgorithm::SoundTouch:
            return BpmAnalyzerSettingsDialog::tr("SoundTouch (fastest)");
        case BpmAlgorithm::QueenMary:
            return BpmAnalyzerSettingsDialog::tr("Queen Mary (qm-dsp)");
        case BpmAlgorithm::BeatThis:
            return BpmAnalyzerSettingsDialog::tr("Beat This! (neural, most accurate)");
    }
    return algorithmName(algorithm);
}

QString algorithmHint(BpmAlgorithm algorithm)
{
    switch(algorithm) {
        case BpmAlgorithm::SoundTouch:
            return BpmAnalyzerSettingsDialog::tr("Autocorrelation of the beat envelope. Fastest, but right on only "
                                                 "a third to a half of the tracks, and often finds no tempo.");
        case BpmAlgorithm::QueenMary:
            return BpmAnalyzerSettingsDialog::tr("Onset detection and beat tracking from Queen Mary University of "
                                                 "London, as in Mixxx. Ten times faster; often off by an octave.");
        case BpmAlgorithm::BeatThis:
            return BpmAnalyzerSettingsDialog::tr("A neural beat tracker (CPJKU, ISMIR 2024). Right on 86% of the "
                                                 "GiantSteps and 80% of the GTZAN tracks; about 2 s per track.");
    }
    return {};
}

} // namespace

BpmAnalyzerSettingsDialog::BpmAnalyzerSettingsDialog(QWidget* parent)
    : QDialog{parent}
    , m_algorithm{new QComboBox(this)}
    , m_algorithmHint{new QLabel(this)}
    , m_sampleLength{new QSpinBox(this)}
    , m_skipExisting{new QCheckBox(tr("Skip tracks that already have a BPM tag"), this)}
    , m_bpmPrecision{new QComboBox(this)}
    , m_autoConcurrency{new QCheckBox(tr("Auto (use all CPU cores)"), this)}
    , m_concurrencySlider{new QSlider(Qt::Horizontal, this)}
    , m_concurrencyValueLabel{new QLabel(this)}
{
    setWindowTitle(tr("BPM Analyzer Settings"));
    setModal(true);

    const BpmAnalyzerSettings settings = BpmAnalyzerSettings::load();

    // ---- Detection group ----
    m_algorithm->setObjectName(u"algorithm"_s);
    m_algorithmHint->setObjectName(u"algorithmHint"_s);
    m_algorithmHint->setWordWrap(true);
    for(const BpmAlgorithm algorithm : availableAlgorithms()) {
        m_algorithm->addItem(algorithmLabel(algorithm), static_cast<int>(algorithm));
    }
    const auto updateHint = [this]() {
        const auto algorithm = algorithmFromValue(m_algorithm->currentData());
        m_algorithmHint->setText(algorithm ? algorithmHint(*algorithm) : QString{});
    };
    QObject::connect(m_algorithm, &QComboBox::currentIndexChanged, this, updateHint);
    {
        const int idx = m_algorithm->findData(static_cast<int>(settings.algorithm));
        m_algorithm->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    updateHint();

    auto* algorithmLayout = new QHBoxLayout;
    algorithmLayout->addWidget(new QLabel(tr("Algorithm:"), this));
    algorithmLayout->addWidget(m_algorithm, 1);

    auto* detectionGroup  = new QGroupBox(tr("Detection"), this);
    auto* detectionLayout = new QVBoxLayout(detectionGroup);
    detectionLayout->addLayout(algorithmLayout);
    detectionLayout->addWidget(m_algorithmHint);

    // ---- Analysis group ----
    m_sampleLength->setRange(1, 600);
    m_sampleLength->setSuffix(tr(" s"));
    m_sampleLength->setValue(settings.sampleLength);

    m_skipExisting->setChecked(settings.skipExisting);

    auto* sampleLengthLabel = new QLabel(tr("Analysis length:"), this);

    auto* analysisLayout = new QHBoxLayout;
    analysisLayout->addWidget(sampleLengthLabel);
    analysisLayout->addWidget(m_sampleLength);
    analysisLayout->addStretch();

    auto* analysisGroup  = new QGroupBox(tr("Analysis"), this);
    auto* analysisVLayout = new QVBoxLayout(analysisGroup);
    analysisVLayout->addLayout(analysisLayout);
    analysisVLayout->addWidget(m_skipExisting);

    // ---- Output group ----
    m_bpmPrecision->addItem(tr("Integer (e.g. 120)"),  0);
    m_bpmPrecision->addItem(tr("1 decimal (e.g. 120.5)"), 1);
    m_bpmPrecision->addItem(tr("2 decimals (e.g. 120.53)"), 2);

    {
        const int idx = m_bpmPrecision->findData(settings.bpmPrecision);
        m_bpmPrecision->setCurrentIndex(idx >= 0 ? idx : 0);
    }

    auto* precLabel  = new QLabel(tr("BPM precision:"), this);
    auto* precLayout = new QHBoxLayout;
    precLayout->addWidget(precLabel);
    precLayout->addWidget(m_bpmPrecision, 1);

    auto* outputGroup   = new QGroupBox(tr("Output"), this);
    auto* outputVLayout = new QVBoxLayout(outputGroup);
    outputVLayout->addLayout(precLayout);

    // ---- Concurrency group ----
    const int maxThreads = std::max(1, QThread::idealThreadCount());

    m_concurrencySlider->setRange(1, maxThreads);
    m_concurrencySlider->setTickPosition(QSlider::TicksBelow);
    m_concurrencySlider->setTickInterval(1);
    m_concurrencySlider->setSingleStep(1);
    m_concurrencySlider->setPageStep(1);

    const bool isAuto = settings.concurrencyAuto;
    m_autoConcurrency->setChecked(isAuto);
    m_concurrencySlider->setValue(std::clamp(settings.concurrencyCount, 1, maxThreads));
    m_concurrencySlider->setEnabled(!isAuto);

    const auto updateValueLabel = [this, maxThreads]() {
        m_concurrencyValueLabel->setText(
            QString::number(m_concurrencySlider->value()) + " / "_L1 +
            QString::number(maxThreads));
    };
    updateValueLabel();

    QObject::connect(m_concurrencySlider, &QSlider::valueChanged,
                     this, updateValueLabel);
    QObject::connect(m_autoConcurrency, &QCheckBox::toggled,
                     this, [this, updateValueLabel](bool checked) {
                         m_concurrencySlider->setEnabled(!checked);
                         updateValueLabel();
                     });

    auto* threadsLabel = new QLabel(tr("Threads:"), this);
    auto* sliderRow    = new QHBoxLayout;
    sliderRow->addWidget(threadsLabel);
    sliderRow->addWidget(m_concurrencySlider, 1);
    sliderRow->addWidget(m_concurrencyValueLabel);

    auto* concurrencyGroup  = new QGroupBox(tr("Concurrency"), this);
    auto* concurrencyLayout = new QVBoxLayout(concurrencyGroup);
    concurrencyGroup->setToolTip(
        tr("Beat This! uses at most %1 threads, since each analysis needs about 70 MB of memory.")
            .arg(MaxBeatThisThreads));
    concurrencyLayout->addWidget(m_autoConcurrency);
    concurrencyLayout->addLayout(sliderRow);

    // ---- Buttons ----
    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QObject::connect(buttons, &QDialogButtonBox::accepted,
                     this, &BpmAnalyzerSettingsDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected,
                     this, &BpmAnalyzerSettingsDialog::reject);

    // ---- Main layout ----
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->addWidget(detectionGroup);
    mainLayout->addWidget(analysisGroup);
    mainLayout->addWidget(outputGroup);
    mainLayout->addWidget(concurrencyGroup);
    mainLayout->addStretch();
    mainLayout->addWidget(buttons);
}

void BpmAnalyzerSettingsDialog::accept()
{
    BpmAnalyzerSettings settings;
    settings.sampleLength      = m_sampleLength->value();
    settings.skipExisting      = m_skipExisting->isChecked();
    settings.bpmPrecision      = m_bpmPrecision->currentData().toInt();
    settings.concurrencyAuto   = m_autoConcurrency->isChecked();
    settings.concurrencyCount  = m_concurrencySlider->value();
    settings.algorithm         = algorithmFromValue(m_algorithm->currentData()).value_or(DefaultAlgorithm);
    settings.save();

    done(Accepted);
}

} // namespace Fooyin::BpmAnalyzer
