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

#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QSlider;
class QSpinBox;

namespace Fooyin::KeyAnalyzer {

class KeyAnalyzerSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit KeyAnalyzerSettingsDialog(QWidget* parent = nullptr);

    void accept() override;

private:
    // Detection section
    QComboBox* m_algorithm;
    QLabel* m_algorithmHint;

    // Analysis section
    QSpinBox* m_sampleLength;
    QCheckBox* m_skipExisting;

    // Output section
    QComboBox* m_notation;

    // Concurrency section
    QCheckBox* m_autoConcurrency;
    QSlider* m_concurrencySlider;
    QLabel* m_concurrencyValueLabel;
};

} // namespace Fooyin::KeyAnalyzer
