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

#include "keyanalyzerdefs.h"
#include "keyanalyzerplugin_settings.h"

#include <core/coresettings.h>

#include <gtest/gtest.h>

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QLabel>
#include <QSlider>
#include <QSpinBox>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer {
namespace {

void store(const char* key, const QVariant& value)
{
    FySettings settings;
    settings.setValue(QLatin1String{key}, value);
}

TEST(Settings, Defaults)
{
    const auto settings = KeyAnalyzerSettings::load();
    EXPECT_EQ(settings.algorithm, DefaultAlgorithm);
    EXPECT_EQ(settings.sampleLength, 0) << "the whole track";
    EXPECT_TRUE(settings.skipExisting);
    EXPECT_EQ(settings.notation, KeyNotation::Camelot);
    EXPECT_FALSE(settings.concurrencyAuto);
    EXPECT_EQ(settings.concurrencyCount, 1);
    EXPECT_EQ(settings.threadCount(), 1);
}

TEST(Settings, RoundTrip)
{
    for(const int threads : {1, maximumThreadCount()}) {
        for(const bool automatic : {false, true}) {
            const KeyAnalyzerSettings settings{.algorithm        = KeyAlgorithm::QueenMary,
                                               .sampleLength     = 90,
                                               .skipExisting     = true,
                                               .notation         = KeyNotation::Traditional,
                                               .concurrencyAuto  = automatic,
                                               .concurrencyCount = threads};
            settings.save();
            const auto loaded = KeyAnalyzerSettings::load();
            EXPECT_EQ(loaded.algorithm, KeyAlgorithm::QueenMary);
            EXPECT_EQ(loaded.sampleLength, 90);
            EXPECT_TRUE(loaded.skipExisting);
            EXPECT_EQ(loaded.notation, KeyNotation::Traditional);
            EXPECT_EQ(loaded.concurrencyAuto, automatic);
            EXPECT_EQ(loaded.concurrencyCount, threads);
            EXPECT_EQ(loaded.threadCount(), automatic ? maximumThreadCount() : threads);
        }
    }
}

TEST(Settings, StoredValuesOutOfRangeAreCorrected)
{
    store(SettingConcurrencyCount, 100000);
    EXPECT_EQ(KeyAnalyzerSettings::load().concurrencyCount, maximumThreadCount());
    store(SettingConcurrencyCount, -3);
    EXPECT_EQ(KeyAnalyzerSettings::load().concurrencyCount, 1);
    store(SettingSampleLength, -5);
    EXPECT_EQ(KeyAnalyzerSettings::load().sampleLength, 0);
    store(SettingSampleLength, 1000000);
    EXPECT_EQ(KeyAnalyzerSettings::load().sampleLength, MaximumSampleLength);
    for(const QVariant& value : {QVariant{-1}, QVariant{99}, QVariant{u"Camelot"_s}, QVariant{true}, QVariant{1.0}}) {
        store(SettingAlgorithm, value);
        store(SettingNotation, value);
        EXPECT_EQ(KeyAnalyzerSettings::load().algorithm, DefaultAlgorithm) << value.toString().toStdString();
        EXPECT_EQ(KeyAnalyzerSettings::load().notation, DefaultNotation) << value.toString().toStdString();
    }
}

TEST(SettingsDialog, ShowsAndSavesEverySetting)
{
    KeyAnalyzerSettings{.algorithm        = KeyAlgorithm::QueenMary,
                        .sampleLength     = 0,
                        .skipExisting     = true,
                        .notation         = KeyNotation::OpenKey,
                        .concurrencyAuto  = true,
                        .concurrencyCount = maximumThreadCount()}
        .save();

    KeyAnalyzerSettingsDialog dialog;
    auto* algorithm = dialog.findChild<QComboBox*>(u"algorithm"_s);
    auto* length    = dialog.findChild<QSpinBox*>(u"sampleLength"_s);
    auto* skip      = dialog.findChild<QCheckBox*>(u"skipExisting"_s);
    auto* notation  = dialog.findChild<QComboBox*>(u"notation"_s);
    auto* automatic = dialog.findChild<QCheckBox*>(u"concurrencyAuto"_s);
    auto* threads   = dialog.findChild<QSlider*>(u"concurrencyCount"_s);
    ASSERT_TRUE(algorithm && length && skip && notation && automatic && threads);

    EXPECT_EQ(algorithm->currentData().toInt(), static_cast<int>(KeyAlgorithm::QueenMary));
    EXPECT_EQ(length->text(), u"Whole track"_s);
    EXPECT_TRUE(skip->isChecked());
    EXPECT_EQ(notation->currentData().toInt(), static_cast<int>(KeyNotation::OpenKey));
    EXPECT_TRUE(automatic->isChecked());
    EXPECT_FALSE(threads->isEnabled());
    EXPECT_EQ(threads->maximum(), maximumThreadCount());
    EXPECT_EQ(threads->value(), maximumThreadCount());

    algorithm->setCurrentIndex(algorithm->findData(static_cast<int>(KeyAlgorithm::KeyFinder)));
    length->setValue(45);
    skip->setChecked(false);
    notation->setCurrentIndex(notation->findData(static_cast<int>(KeyNotation::Traditional)));
    automatic->setChecked(false);
    EXPECT_TRUE(threads->isEnabled());
    threads->setValue(1);
    dialog.accept();

    const auto saved = KeyAnalyzerSettings::load();
    EXPECT_EQ(saved.algorithm, KeyAlgorithm::KeyFinder);
    EXPECT_EQ(saved.sampleLength, 45);
    EXPECT_FALSE(saved.skipExisting);
    EXPECT_EQ(saved.notation, KeyNotation::Traditional);
    EXPECT_FALSE(saved.concurrencyAuto);
    EXPECT_EQ(saved.concurrencyCount, 1);
}

TEST(SettingsDialog, ExplainsTheSelectedAlgorithm)
{
    KeyAnalyzerSettingsDialog dialog;
    dialog.show();
    QCoreApplication::processEvents();
    auto* algorithm  = dialog.findChild<QComboBox*>(u"algorithm"_s);
    const auto* hint = dialog.findChild<QLabel*>(u"algorithmHint"_s);
    ASSERT_TRUE(algorithm && hint);
    ASSERT_EQ(algorithm->count(), 2);
    algorithm->setCurrentIndex(0);
    const QString first = hint->text();
    EXPECT_GE(hint->height(), hint->heightForWidth(hint->width())) << "the hint is cut off";
    algorithm->setCurrentIndex(1);
    EXPECT_FALSE(first.isEmpty());
    EXPECT_FALSE(hint->text().isEmpty());
    EXPECT_NE(hint->text(), first);
    EXPECT_GE(hint->height(), hint->heightForWidth(hint->width())) << "the hint is cut off";
}

} // namespace
} // namespace Fooyin::KeyAnalyzer
