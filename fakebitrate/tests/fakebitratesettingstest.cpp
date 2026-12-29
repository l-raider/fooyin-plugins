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

#include "fakebitratedefs.h"
#include "fakebitratesettings.h"

#include <gtest/gtest.h>

#include <QSettings>
#include <QTemporaryDir>
#include <QThread>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {
namespace {

class SettingsTest : public ::testing::Test
{
protected:
    QTemporaryDir m_dir;
    QSettings m_settings{m_dir.filePath(u"test.ini"_s), QSettings::IniFormat};
};

TEST_F(SettingsTest, DefaultsWhenEmpty)
{
    const auto settings = FakeBitrateSettings::load(m_settings);
    EXPECT_EQ(settings, FakeBitrateSettings{});
    EXPECT_EQ(settings.mode, AnalysisMode::Full);
    EXPECT_TRUE(settings.concurrencyAuto);
    EXPECT_TRUE(settings.checkCodecGrid);
    EXPECT_TRUE(settings.useLossprint);
    EXPECT_TRUE(settings.useLossprintLossy);
    EXPECT_TRUE(settings.specEncoderLines);
    EXPECT_EQ(settings.tagField, u"LOSSLESS_CHECK"_s);
    EXPECT_EQ(settings.tagFormat, u"%summary%"_s);
}

TEST_F(SettingsTest, RoundTrip)
{
    FakeBitrateSettings settings;
    settings.mode             = AnalysisMode::Sampled;
    settings.sensitivity      = Sensitivity::Conservative;
    settings.checkLossy       = false;
    settings.checkHiRes       = false;
    settings.checkCodecGrid   = false;
    settings.useLossprint     = false;
    settings.useLossprintLossy = false;
    settings.concurrencyAuto  = false;
    settings.concurrencyCount = 3;
    settings.tagField         = u"FAKE_CHECK"_s;
    settings.tagFormat        = u"%verdict%"_s;
    settings.skipTagged       = true;
    settings.specFftSize      = 8192;
    settings.specWindow       = SpectrogramWindow::BlackmanHarris;
    settings.specPalette      = PaletteKind::Magma;
    settings.specChannel      = SpectrogramChannel::Side;
    settings.specMinDb        = -100;
    settings.specMaxDb        = -10;
    settings.specLogFrequency = true;
    settings.specEncoderLines = false;
    settings.save(m_settings);

    EXPECT_EQ(FakeBitrateSettings::load(m_settings), settings);
}

TEST_F(SettingsTest, InvalidValuesAreClamped)
{
    m_settings.setValue(QLatin1String{SettingsKey::AnalysisMode}, 42);
    m_settings.setValue(QLatin1String{SettingsKey::Sensitivity}, -1);
    m_settings.setValue(QLatin1String{SettingsKey::ConcurrencyCount}, 1000);
    m_settings.setValue(QLatin1String{SettingsKey::TagField}, u"   "_s);
    m_settings.setValue(QLatin1String{SettingsKey::SpecFftSize}, 3000);
    m_settings.setValue(QLatin1String{SettingsKey::SpecPalette}, 99);
    m_settings.setValue(QLatin1String{SettingsKey::SpecMinDb}, -500);
    m_settings.setValue(QLatin1String{SettingsKey::SpecMaxDb}, -500);

    const auto settings = FakeBitrateSettings::load(m_settings);
    EXPECT_EQ(settings.mode, AnalysisMode::Full);
    EXPECT_EQ(settings.sensitivity, Sensitivity::Balanced);
    EXPECT_EQ(settings.concurrencyCount, FakeBitrateSettings::MaxConcurrency);
    EXPECT_EQ(settings.tagField, u"LOSSLESS_CHECK"_s);
    EXPECT_EQ(settings.specFftSize, 4096);
    EXPECT_EQ(settings.specPalette, PaletteKind::Sox);
    EXPECT_EQ(settings.specMinDb, -200);
    EXPECT_EQ(settings.specMaxDb, -190);

    m_settings.setValue(QLatin1String{SettingsKey::TagField}, u"title"_s);
    EXPECT_EQ(FakeBitrateSettings::load(m_settings).tagField, u"LOSSLESS_CHECK"_s);
}

TEST_F(SettingsTest, ThreadCount)
{
    FakeBitrateSettings settings;
    settings.concurrencyAuto = true;
    EXPECT_EQ(settings.threadCount(), std::max(1, QThread::idealThreadCount()));

    settings.concurrencyAuto  = false;
    settings.concurrencyCount = 3;
    EXPECT_EQ(settings.threadCount(), 3);
    settings.concurrencyCount = 0;
    EXPECT_EQ(settings.threadCount(), 1);
}

TEST(SettingsFySettings, ConvenienceWrappersRoundTrip)
{
    // QStandardPaths test mode (testmain.cpp) keeps this away from real config.
    FakeBitrateSettings settings;
    settings.skipTagged = true;
    settings.save();
    EXPECT_TRUE(FakeBitrateSettings::load().skipTagged);

    settings.skipTagged = false;
    settings.save();
    EXPECT_FALSE(FakeBitrateSettings::load().skipTagged);
}

TEST(DetectorParams, SensitivityPresetsOrderThresholds)
{
    const auto conservative = DetectorParams::forSensitivity(Sensitivity::Conservative);
    const auto balanced     = DetectorParams::forSensitivity(Sensitivity::Balanced);
    const auto aggressive   = DetectorParams::forSensitivity(Sensitivity::Aggressive);

    EXPECT_GT(conservative.wallContrastDb, balanced.wallContrastDb);
    EXPECT_GT(balanced.wallContrastDb, aggressive.wallContrastDb);
    EXPECT_GT(conservative.convictFamilies, balanced.convictFamilies);
    EXPECT_GT(balanced.convictFamilies, aggressive.convictFamilies);
    EXPECT_GT(conservative.silenceBelowMidDb, aggressive.silenceBelowMidDb);
}

TEST(DetectorParams, QuantisationFloor)
{
    const DetectorParams params;  // N = 8192, Blackman-Harris
    EXPECT_NEAR(params.quantisationFloorDb(16), -131.2, 0.2);
    EXPECT_NEAR(params.quantisationFloorDb(24), -131.2 - 8 * 6.0206, 0.2);
    EXPECT_DOUBLE_EQ(params.quantisationFloorDb(0), params.quantisationFloorDb(16));
}

} // namespace
} // namespace Fooyin::FakeBitrate
