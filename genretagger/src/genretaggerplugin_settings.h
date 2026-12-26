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

#pragma once

#include "models/modelcatalogue.h"
#include "rules/fieldchange.h"
#include "rules/moods.h"

#include <QDialog>

#include <map>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QSlider;
class QSpinBox;

namespace Fooyin::GenreTagger {

class ModelStore;

//! The settings, and the downloads of the models. Downloads go on when the dialog is closed.
class GenreTaggerSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit GenreTaggerSettingsDialog(ModelStore* models, QWidget* parent = nullptr);

    void accept() override;

private:
    struct ModelRow
    {
        QLabel* state{nullptr};
        QProgressBar* progress{nullptr};
        QPushButton* download{nullptr};
        QPushButton* cancel{nullptr};
        QPushButton* remove{nullptr};
        QString error;
    };

    QGroupBox* createModelsGroup();
    QGroupBox* createDetectionGroup();
    QGroupBox* createMinimumsGroup();
    QGroupBox* createConcurrencyGroup();
    void updateModelRow(ModelPack pack);
    void showLicences();

    ModelStore* m_models;
    std::map<ModelPack, ModelRow> m_modelRows;

    PerField<QCheckBox*> m_fields;
    PerField<QSpinBox*> m_limits;
    std::array<QDoubleSpinBox*, BasicMoods.size()> m_moodMinimums{};
    QDoubleSpinBox* m_styleMinimum{nullptr};
    PerField<QCheckBox*> m_overwrite;
    QCheckBox* m_broaderGenres{nullptr};
    QComboBox* m_existingTags;

    QCheckBox* m_autoConcurrency;
    QSlider* m_concurrencySlider;
    QLabel* m_concurrencyValueLabel;
};

} // namespace Fooyin::GenreTagger
