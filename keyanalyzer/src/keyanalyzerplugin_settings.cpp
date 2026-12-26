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

#include "keyanalyzerplugin_settings.h"

#include "keyanalyzerdefs.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer {

namespace {

QString algorithmHint(KeyAlgorithm algorithm)
{
    switch(algorithm) {
        case KeyAlgorithm::KeyFinder:
            return KeyAnalyzerSettingsDialog::tr("Compares the notes of the whole track with key profiles made for "
                                                 "electronic music. Right on 60% of the GiantSteps tracks. "
                                                 "Takes about 0.1 s per minute of audio.");
        case KeyAlgorithm::QueenMary:
            return KeyAnalyzerSettingsDialog::tr("Follows the key over time and reports the one that lasts longest. "
                                                 "The default in Mixxx. Twice as fast, but right on only 47% of "
                                                 "the GiantSteps tracks.");
    }
    return {};
}

QString notationLabel(KeyNotation notation)
{
    switch(notation) {
        case KeyNotation::Camelot:
            return KeyAnalyzerSettingsDialog::tr("Camelot (8A, 8B)");
        case KeyNotation::OpenKey:
            return KeyAnalyzerSettingsDialog::tr("Open Key (1m, 1d)");
        case KeyNotation::Traditional:
            return KeyAnalyzerSettingsDialog::tr("Traditional (Am, C)");
    }
    return {};
}

void selectData(QComboBox* combo, int value)
{
    combo->setCurrentIndex(std::max(0, combo->findData(value)));
}

} // namespace

KeyAnalyzerSettingsDialog::KeyAnalyzerSettingsDialog(QWidget* parent)
    : QDialog{parent}
    , m_algorithm{new QComboBox(this)}
    , m_algorithmHint{new QLabel(this)}
    , m_sampleLength{new QSpinBox(this)}
    , m_skipExisting{new QCheckBox(tr("Skip tracks that already have a key"), this)}
    , m_notation{new QComboBox(this)}
    , m_autoConcurrency{new QCheckBox(tr("Auto (use all CPU cores)"), this)}
    , m_concurrencySlider{new QSlider(Qt::Horizontal, this)}
    , m_concurrencyValueLabel{new QLabel(this)}
{
    setWindowTitle(tr("Key Analyzer Settings"));
    setModal(true);

    const KeyAnalyzerSettings settings = KeyAnalyzerSettings::load();

    // ---- Detection group ----
    m_algorithm->setObjectName(u"algorithm"_s);
    m_algorithmHint->setObjectName(u"algorithmHint"_s);
    m_algorithmHint->setWordWrap(true);
    // The dialog's initial height does not allow for wrapped text, so reserve room for the longest hint.
    constexpr int HintWidth = 360;
    m_algorithmHint->setMinimumWidth(HintWidth);
    m_algorithmHint->ensurePolished();
    int hintHeight{0};
    for(const KeyAlgorithm algorithm : availableAlgorithms()) {
        m_algorithm->addItem(algorithmName(algorithm), static_cast<int>(algorithm));
        m_algorithmHint->setText(algorithmHint(algorithm));
        hintHeight = std::max(hintHeight, m_algorithmHint->heightForWidth(HintWidth));
    }
    m_algorithmHint->setMinimumHeight(hintHeight);
    m_algorithmHint->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    selectData(m_algorithm, static_cast<int>(settings.algorithm));
    const auto updateHint = [this]() {
        const auto algorithm = choiceFromValue(m_algorithm->currentData(), availableAlgorithms());
        m_algorithmHint->setText(algorithm ? algorithmHint(*algorithm) : QString{});
    };
    QObject::connect(m_algorithm, &QComboBox::currentIndexChanged, this, updateHint);
    updateHint();

    auto* algorithmLayout = new QHBoxLayout;
    algorithmLayout->addWidget(new QLabel(tr("Algorithm:"), this));
    algorithmLayout->addWidget(m_algorithm, 1);

    auto* detectionGroup  = new QGroupBox(tr("Detection"), this);
    auto* detectionLayout = new QVBoxLayout(detectionGroup);
    detectionLayout->addLayout(algorithmLayout);
    detectionLayout->addWidget(m_algorithmHint);

    // ---- Analysis group ----
    m_sampleLength->setObjectName(u"sampleLength"_s);
    m_sampleLength->setRange(0, MaximumSampleLength);
    m_sampleLength->setSpecialValueText(tr("Whole track"));
    m_sampleLength->setSuffix(tr(" s"));
    m_sampleLength->setValue(settings.sampleLength);
    m_sampleLength->setToolTip(tr("How much of each track is analysed, from its start. Intros often lack the harmony, "
                                  "so the whole track is the safest choice."));

    m_skipExisting->setObjectName(u"skipExisting"_s);
    m_skipExisting->setChecked(settings.skipExisting);

    auto* lengthLayout = new QHBoxLayout;
    lengthLayout->addWidget(new QLabel(tr("Analysis length:"), this));
    lengthLayout->addWidget(m_sampleLength);
    lengthLayout->addStretch();

    auto* analysisGroup  = new QGroupBox(tr("Analysis"), this);
    auto* analysisLayout = new QVBoxLayout(analysisGroup);
    analysisLayout->addLayout(lengthLayout);
    analysisLayout->addWidget(m_skipExisting);

    // ---- Output group ----
    m_notation->setObjectName(u"notation"_s);
    for(const KeyNotation notation : availableNotations()) {
        m_notation->addItem(notationLabel(notation), static_cast<int>(notation));
    }
    selectData(m_notation, static_cast<int>(settings.notation));

    auto* outputGroup  = new QGroupBox(tr("Output"), this);
    auto* outputLayout = new QHBoxLayout(outputGroup);
    outputLayout->addWidget(new QLabel(tr("Notation:"), this));
    outputLayout->addWidget(m_notation, 1);

    // ---- Concurrency group ----
    m_autoConcurrency->setObjectName(u"concurrencyAuto"_s);
    m_concurrencySlider->setObjectName(u"concurrencyCount"_s);
    m_concurrencySlider->setRange(1, maximumThreadCount());
    m_concurrencySlider->setTickPosition(QSlider::TicksBelow);
    m_concurrencySlider->setTickInterval(1);
    m_concurrencySlider->setSingleStep(1);
    m_concurrencySlider->setPageStep(1);
    m_concurrencySlider->setValue(settings.concurrencyCount);
    m_concurrencySlider->setEnabled(!settings.concurrencyAuto);
    m_autoConcurrency->setChecked(settings.concurrencyAuto);

    const auto updateValueLabel = [this]() {
        m_concurrencyValueLabel->setText(u"%1 / %2"_s.arg(m_concurrencySlider->value()).arg(maximumThreadCount()));
    };
    updateValueLabel();
    QObject::connect(m_concurrencySlider, &QSlider::valueChanged, this, updateValueLabel);
    QObject::connect(m_autoConcurrency, &QCheckBox::toggled, m_concurrencySlider, &QSlider::setDisabled);

    auto* sliderRow = new QHBoxLayout;
    sliderRow->addWidget(new QLabel(tr("Threads:"), this));
    sliderRow->addWidget(m_concurrencySlider, 1);
    sliderRow->addWidget(m_concurrencyValueLabel);

    auto* concurrencyGroup  = new QGroupBox(tr("Concurrency"), this);
    auto* concurrencyLayout = new QVBoxLayout(concurrencyGroup);
    concurrencyLayout->addWidget(m_autoConcurrency);
    concurrencyLayout->addLayout(sliderRow);

    // ---- Buttons ----
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QObject::connect(buttons, &QDialogButtonBox::accepted, this, &KeyAnalyzerSettingsDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, this, &KeyAnalyzerSettingsDialog::reject);

    // ---- Main layout ----
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->addWidget(detectionGroup);
    mainLayout->addWidget(analysisGroup);
    mainLayout->addWidget(outputGroup);
    mainLayout->addWidget(concurrencyGroup);
    mainLayout->addStretch();
    mainLayout->addWidget(buttons);
}

void KeyAnalyzerSettingsDialog::accept()
{
    KeyAnalyzerSettings settings;
    settings.algorithm = choiceFromValue(m_algorithm->currentData(), availableAlgorithms()).value_or(DefaultAlgorithm);
    settings.sampleLength     = m_sampleLength->value();
    settings.skipExisting     = m_skipExisting->isChecked();
    settings.notation         = choiceFromValue(m_notation->currentData(), availableNotations()).value_or(DefaultNotation);
    settings.concurrencyAuto  = m_autoConcurrency->isChecked();
    settings.concurrencyCount = m_concurrencySlider->value();
    settings.save();

    done(Accepted);
}

} // namespace Fooyin::KeyAnalyzer

#include "moc_keyanalyzerplugin_settings.cpp"
