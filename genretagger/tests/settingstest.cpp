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

#include "testfilemanager.h"

#include "genretaggerdefs.h"
#include "genretaggerplugin_settings.h"
#include "models/modelstore.h"

#include <gtest/gtest.h>

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {
namespace {

void store(const char* key, const QVariant& value)
{
    FySettings settings;
    settings.setValue(QLatin1String{key}, value);
}

TEST(Settings, Defaults)
{
    const auto settings = GenreTaggerSettings::load();
    EXPECT_EQ(settings.fields, (PerField<bool>{true, true, true}));
    EXPECT_EQ(settings.limits, (PerField<int>{2, 4, 2}));
    EXPECT_FALSE(settings.broaderGenres);
    EXPECT_FLOAT_EQ(settings.styleMinimum, 0.1F);
    EXPECT_EQ(settings.moodMinimums, (MoodMinimums{0.4F, 0.75F, 0.5F, 0.85F, 0.7F}));
    EXPECT_EQ(settings.overwrite, (PerField<bool>{false, false, false}));
    EXPECT_EQ(settings.existingTags, ExistingTags::FillIn);
    EXPECT_TRUE(settings.concurrencyAuto);
    EXPECT_EQ(settings.threadCount(), maximumThreadCount());
}

TEST(Settings, RoundTrip)
{
    const GenreTaggerSettings settings{.fields           = {false, true, false},
                                       .limits           = {1, 7, 5},
                                       .broaderGenres    = true,
                                       .styleMinimum     = 0.25F,
                                       .moodMinimums     = {0.1F, 0.2F, 0.3F, 0.4F, 0.99F},
                                       .overwrite        = {false, true, false},
                                       .existingTags     = ExistingTags::Add,
                                       .concurrencyAuto  = false,
                                       .concurrencyCount = 1};
    settings.save();
    const auto loaded = GenreTaggerSettings::load();
    EXPECT_EQ(loaded.fields, settings.fields);
    EXPECT_EQ(loaded.limits, settings.limits);
    EXPECT_TRUE(loaded.broaderGenres);
    EXPECT_FLOAT_EQ(loaded.styleMinimum, 0.25F);
    EXPECT_EQ(loaded.moodMinimums, settings.moodMinimums);
    EXPECT_EQ(loaded.overwrite, settings.overwrite);
    EXPECT_EQ(loaded.existingTagsMode(),
              (PerField<ExistingTags>{ExistingTags::Add, ExistingTags::Replace, ExistingTags::Add}));
    EXPECT_EQ(loaded.existingTags, ExistingTags::Add);
    EXPECT_FALSE(loaded.concurrencyAuto);
    EXPECT_EQ(loaded.threadCount(), 1);
}

TEST(Settings, StoredValuesOutOfRangeAreCorrected)
{
    for(const Field field : AllFields) {
        store(SettingLimit[field], 1000);
        EXPECT_EQ(GenreTaggerSettings::load().limits[field], MaximumLimit[field]);
        store(SettingLimit[field], -1);
        EXPECT_EQ(GenreTaggerSettings::load().limits[field], 1);
    }
    store(SettingStyleMinimum, 50);
    EXPECT_FLOAT_EQ(GenreTaggerSettings::load().styleMinimum, 0.99F);
    store(SettingStyleMinimum, -1);
    EXPECT_FLOAT_EQ(GenreTaggerSettings::load().styleMinimum, 0.01F);
    for(const QVariant& value : {QVariant{u"high"_s}, QVariant{u"nan"_s}}) {
        store(SettingStyleMinimum, value);
        EXPECT_FLOAT_EQ(GenreTaggerSettings::load().styleMinimum, StyleMinimum);
    }
    store(SettingConcurrencyCount, 0);
    EXPECT_EQ(GenreTaggerSettings::load().concurrencyCount, 1);
    for(const QVariant& value : {QVariant{-1}, QVariant{2}, QVariant{4}, QVariant{u"Add"_s}}) {
        store(SettingExistingTags, value);
        EXPECT_EQ(GenreTaggerSettings::load().existingTags, ExistingTags::FillIn) << value.toString().toStdString();
    }
}

class SettingsDialogTest : public ::testing::Test
{
protected:
    QTemporaryDir m_dir;
    ModelStore m_models{m_dir.path(), std::make_shared<QNetworkAccessManager>()};
};

TEST_F(SettingsDialogTest, ShowsAndSavesEverySetting)
{
    GenreTaggerSettings{.fields           = {true, false, true},
                        .limits           = {3, 5, 1},
                        .styleMinimum     = 0.3F,
                        .overwrite        = {true, false, true},
                        .existingTags     = ExistingTags::Add,
                        .concurrencyAuto  = true,
                        .concurrencyCount = maximumThreadCount()}
        .save();

    GenreTaggerSettingsDialog dialog{&m_models};
    auto* genre      = dialog.findChild<QCheckBox*>(u"genre"_s);
    auto* style      = dialog.findChild<QCheckBox*>(u"style"_s);
    auto* styleLimit = dialog.findChild<QSpinBox*>(u"styleLimit"_s);
    auto* moodLimit  = dialog.findChild<QSpinBox*>(u"moodLimit"_s);
    auto* minimum    = dialog.findChild<QDoubleSpinBox*>(u"minimumStyle"_s);
    auto* sadMinimum = dialog.findChild<QDoubleSpinBox*>(u"minimumSad"_s);
    auto* genreOverwrite = dialog.findChild<QCheckBox*>(u"genreOverwrite"_s);
    auto* styleOverwrite = dialog.findChild<QCheckBox*>(u"styleOverwrite"_s);
    auto* moodOverwrite  = dialog.findChild<QCheckBox*>(u"moodOverwrite"_s);
    auto* existing   = dialog.findChild<QComboBox*>(u"existingTags"_s);
    auto* automatic  = dialog.findChild<QCheckBox*>(u"concurrencyAuto"_s);
    auto* threads    = dialog.findChild<QSlider*>(u"concurrencyCount"_s);
    ASSERT_TRUE(genre && style && styleLimit && moodLimit && minimum && sadMinimum && existing && automatic && threads);
    auto* broader        = dialog.findChild<QCheckBox*>(u"broaderGenres"_s);
    ASSERT_TRUE(broader && genreOverwrite && styleOverwrite && moodOverwrite);

    EXPECT_TRUE(genre->isChecked());
    EXPECT_FALSE(style->isChecked());
    EXPECT_FALSE(styleLimit->isEnabled());
    EXPECT_EQ(styleLimit->value(), 5);
    EXPECT_EQ(moodLimit->value(), 1);
    EXPECT_NEAR(minimum->value(), 0.3, 1e-6);
    EXPECT_NEAR(sadMinimum->value(), 0.75, 1e-6);
    EXPECT_TRUE(genreOverwrite->isChecked());
    EXPECT_FALSE(styleOverwrite->isChecked());
    EXPECT_FALSE(styleOverwrite->isEnabled()) << "style is switched off";
    EXPECT_TRUE(moodOverwrite->isChecked());
    EXPECT_EQ(existing->currentText(), u"Add"_s);
    EXPECT_FALSE(existing->isEnabled()) << "every tag to fill is overwritten";
    EXPECT_TRUE(automatic->isChecked());
    EXPECT_FALSE(threads->isEnabled());

    EXPECT_FALSE(broader->isChecked());
    broader->setChecked(true);
    genre->setChecked(false);
    EXPECT_FALSE(broader->isEnabled());
    style->setChecked(true);
    EXPECT_TRUE(styleLimit->isEnabled());
    EXPECT_TRUE(existing->isEnabled());
    styleOverwrite->setChecked(true);
    EXPECT_FALSE(existing->isEnabled());
    styleLimit->setValue(6);
    dialog.findChild<QPushButton*>(u"minimumDefaults"_s)->click();
    EXPECT_NEAR(minimum->value(), 0.1, 1e-6);
    sadMinimum->setValue(0.6);
    moodOverwrite->setChecked(false);
    EXPECT_TRUE(existing->isEnabled());
    existing->setCurrentIndex(existing->findData(static_cast<int>(ExistingTags::SkipWithGenre)));
    automatic->setChecked(false);
    EXPECT_TRUE(threads->isEnabled());
    threads->setValue(1);
    dialog.accept();

    const auto saved = GenreTaggerSettings::load();
    EXPECT_EQ(saved.fields, (PerField<bool>{false, true, true}));
    EXPECT_EQ(saved.limits, (PerField<int>{3, 6, 1}));
    EXPECT_TRUE(saved.broaderGenres);
    EXPECT_FLOAT_EQ(saved.styleMinimum, 0.1F);
    EXPECT_EQ(saved.moodMinimums, (MoodMinimums{0.4F, 0.6F, 0.5F, 0.85F, 0.7F}));
    EXPECT_EQ(saved.overwrite, (PerField<bool>{true, true, false}));
    EXPECT_EQ(saved.existingTags, ExistingTags::SkipWithGenre);
    EXPECT_FALSE(saved.concurrencyAuto);
    EXPECT_EQ(saved.concurrencyCount, 1);
}

TEST_F(SettingsDialogTest, TheModelFolderCanBeOpened)
{
    TestSupport::FileManager manager;
    const QString path = m_dir.filePath(u"not yet there & more"_s);
    ModelStore models{path, std::make_shared<QNetworkAccessManager>()};
    GenreTaggerSettingsDialog dialog{&models};
    auto* folder = dialog.findChild<QLabel*>(u"modelFolder"_s);
    ASSERT_NE(folder, nullptr);
    EXPECT_TRUE(folder->text().contains(path.toHtmlEscaped()));
    emit folder->linkActivated({});
    EXPECT_EQ(manager.opened, QList<QUrl>{QUrl::fromLocalFile(path)});
    EXPECT_TRUE(QFileInfo{path}.isDir());
}

TEST_F(SettingsDialogTest, ShowsTheLicenceOfOnnxRuntime)
{
    GenreTaggerSettingsDialog dialog{&m_models};
    dialog.findChild<QPushButton*>(u"licences"_s)->click();
    const auto* licences = dialog.findChild<QDialog*>(u"licencesDialog"_s);
    ASSERT_NE(licences, nullptr);
    const QString text = licences->findChild<QPlainTextEdit*>()->toPlainText();
    EXPECT_TRUE(text.contains(u"Copyright (c) Microsoft Corporation"_s));
    EXPECT_TRUE(text.contains(u"THIRD PARTY SOFTWARE NOTICES"_s));
}

TEST_F(SettingsDialogTest, ShowsWhichModelsAreThere)
{
    for(const ModelFile& file : m_models.info(ModelPack::Effnet).files) {
        QFile model{m_dir.filePath(file.name)};
        ASSERT_TRUE(model.open(QIODevice::WriteOnly));
        ASSERT_TRUE(model.resize(file.size)); // sparse
    }

    GenreTaggerSettingsDialog dialog{&m_models};
    dialog.show();
    const auto button = [&dialog](const QString& name, ModelPack pack) {
        return dialog.findChild<QPushButton*>(name + QString::number(static_cast<int>(pack)));
    };
    EXPECT_FALSE(button(u"modelDownload"_s, ModelPack::Effnet)->isVisibleTo(&dialog));
    EXPECT_TRUE(button(u"modelDelete"_s, ModelPack::Effnet)->isVisibleTo(&dialog));
    EXPECT_TRUE(button(u"modelDownload"_s, ModelPack::BasicMoods)->isVisibleTo(&dialog));
    EXPECT_FALSE(button(u"modelDelete"_s, ModelPack::BasicMoods)->isVisibleTo(&dialog));

    auto lock = m_models.lockModels();
    button(u"modelDelete"_s, ModelPack::Effnet)->click();
    EXPECT_TRUE(m_models.isInstalled(ModelPack::Effnet));
    EXPECT_FALSE(dialog.findChild<QLabel*>(u"modelState0"_s)->text().contains(u"Downloaded"_s)) << "says why not";
    QCoreApplication::processEvents();
    const auto* state = dialog.findChild<QLabel*>(u"modelState0"_s);
    EXPECT_GE(state->height(), state->heightForWidth(state->width())) << "the message is cut off";
    lock.reset();
    button(u"modelDelete"_s, ModelPack::Effnet)->click();
    EXPECT_FALSE(m_models.isInstalled(ModelPack::Effnet));
    EXPECT_TRUE(button(u"modelDownload"_s, ModelPack::Effnet)->isVisibleTo(&dialog));
}

} // namespace
} // namespace Fooyin::GenreTagger
