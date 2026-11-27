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

#include "spectrogram/axes.h"
#include "spectrogram/palette.h"

#include <gtest/gtest.h>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {
namespace {

// ---- Palettes ----

TEST(Palette, SoxMatchesSpekFormula)
{
    EXPECT_EQ(paletteColour(PaletteKind::Sox, 0.0), qRgb(0, 0, 0));
    EXPECT_EQ(paletteColour(PaletteKind::Sox, 1.0), qRgb(255, 255, 255));
    // level 0.5: r = sin(0.37/0.6·π/2), g = 0, b = 0.5·sin(0.5/0.6·π)
    EXPECT_EQ(paletteColour(PaletteKind::Sox, 0.5), qRgb(210, 0, 64));
    // Clamped outside [0, 1]
    EXPECT_EQ(paletteColour(PaletteKind::Sox, -3.0), paletteColour(PaletteKind::Sox, 0.0));
    EXPECT_EQ(paletteColour(PaletteKind::Sox, 7.0), paletteColour(PaletteKind::Sox, 1.0));
}

TEST(Palette, SpectrumFadesToBlackAndEndsRed)
{
    EXPECT_EQ(paletteColour(PaletteKind::Spectrum, 0.0), qRgb(0, 0, 0));
    EXPECT_EQ(paletteColour(PaletteKind::Spectrum, 1.0), qRgb(255, 0, 0));
    // Each band of the piecewise formula
    EXPECT_EQ(qBlue(paletteColour(PaletteKind::Spectrum, 0.30)), 255);   // blue band
    EXPECT_EQ(qGreen(paletteColour(PaletteKind::Spectrum, 0.45)), 255);  // cyan/green band
    EXPECT_EQ(qGreen(paletteColour(PaletteKind::Spectrum, 0.60)), 255);  // yellow-green band
    EXPECT_EQ(qRed(paletteColour(PaletteKind::Spectrum, 0.85)), 255);    // orange band
}

TEST(Palette, MagmaAndMono)
{
    EXPECT_EQ(paletteColour(PaletteKind::Magma, 0.0), QRgb{0xff000004});
    EXPECT_EQ(paletteColour(PaletteKind::Magma, 1.0), QRgb{0xfffcfdbf});
    const QRgb mid = paletteColour(PaletteKind::Magma, 0.5);
    EXPECT_EQ(mid, QRgb{0xffb5367a});
    EXPECT_EQ(paletteColour(PaletteKind::Mono, 0.5), qRgb(128, 128, 128));
}

TEST(Palette, LutIsMonotonicForMono)
{
    const auto lut = paletteLut(PaletteKind::Mono);
    for(std::size_t i{1}; i < lut.size(); ++i) {
        EXPECT_GE(qRed(lut[i]), qRed(lut[i - 1]));
    }
    EXPECT_EQ(lut.front(), qRgb(0, 0, 0));
    EXPECT_EQ(lut.back(), qRgb(255, 255, 255));
}

TEST(Palette, Names)
{
    for(const auto kind : {PaletteKind::Sox, PaletteKind::Spectrum, PaletteKind::Magma, PaletteKind::Mono}) {
        EXPECT_FALSE(paletteName(kind).isEmpty());
    }
}

// ---- Frequency scale ----

TEST(FrequencyScale, LinearRoundTrip)
{
    const FrequencyScale scale{0.0, 22050.0, false};
    EXPECT_DOUBLE_EQ(scale.toPosition(0.0), 0.0);
    EXPECT_DOUBLE_EQ(scale.toPosition(22050.0), 1.0);
    EXPECT_DOUBLE_EQ(scale.toHz(0.5), 11025.0);
    EXPECT_FALSE(scale.isLogarithmic());
}

TEST(FrequencyScale, LogClampsToFloor)
{
    const FrequencyScale scale{0.0, 20000.0, true};
    EXPECT_DOUBLE_EQ(scale.loHz(), LogFrequencyFloorHz);
    EXPECT_NEAR(scale.toPosition(2000.0), 2.0 / 3.0, 1e-9);  // 20 → 20k is three decades
    EXPECT_NEAR(scale.toHz(1.0 / 3.0), 200.0, 1e-6);
    EXPECT_DOUBLE_EQ(scale.toPosition(5.0), 0.0);  // below floor
}

TEST(FrequencyScale, DegenerateRangeIsWidened)
{
    const FrequencyScale scale{100.0, 50.0, false};
    EXPECT_GT(scale.hiHz(), scale.loHz());
}

// ---- Rulers ----

TEST(Rulers, PicksFirstStepWideEnough)
{
    const std::array steps{1.0, 2.0, 5.0, 10.0};
    // 10 px per unit, 30 px minimum → step 5
    EXPECT_EQ(rulerValues(0.0, 20.0, 10.0, 30.0, steps), (std::vector<double>{0.0, 5.0, 10.0, 15.0, 20.0}));
    // Nothing wide enough → largest step
    EXPECT_EQ(rulerValues(0.0, 20.0, 1.0, 100.0, steps), (std::vector<double>{0.0, 10.0, 20.0}));
    EXPECT_TRUE(rulerValues(5.0, 5.0, 10.0, 10.0, steps).empty());
    EXPECT_TRUE(rulerValues(0.0, 5.0, 10.0, 10.0, {}).empty());
}

TEST(Rulers, FrequencyTicksLinear)
{
    const auto ticks = frequencyTicks(FrequencyScale{0.0, 22050.0, false}, 400.0, 30.0);
    ASSERT_FALSE(ticks.empty());
    EXPECT_EQ(ticks.front().label, u"0"_s);
    EXPECT_DOUBLE_EQ(ticks[1].value, 2000.0);
    EXPECT_EQ(ticks[1].label, u"2 kHz"_s);

    const auto fine = frequencyTicks(FrequencyScale{0.0, 1000.0, false}, 400.0, 30.0);
    EXPECT_EQ(fine[1].label, u"100 Hz"_s);

    const auto half = frequencyTicks(FrequencyScale{0.0, 5000.0, false}, 300.0, 30.0);  // 500 Hz steps
    EXPECT_EQ(half[3].label, u"1.5 kHz"_s);
}

TEST(Rulers, FrequencyTicksLog)
{
    const auto ticks = frequencyTicks(FrequencyScale{0.0, 22050.0, true}, 600.0, 20.0);
    ASSERT_GE(ticks.size(), 5U);
    EXPECT_DOUBLE_EQ(ticks.front().value, 20.0);
    EXPECT_DOUBLE_EQ(ticks.back().value, 20000.0);
    // Crowded axis drops ticks
    EXPECT_LT(frequencyTicks(FrequencyScale{0.0, 22050.0, true}, 100.0, 30.0).size(), ticks.size());
}

TEST(Rulers, TimeAndDecibelTicks)
{
    const auto time = timeTicks(0.0, 240.0, 800.0, 60.0);
    ASSERT_FALSE(time.empty());
    EXPECT_EQ(time[1].label, u"0:30"_s);  // 30 s steps are the first ≥ 60 px apart
    EXPECT_EQ(time[2].label, u"1:00"_s);
    EXPECT_TRUE(timeTicks(10.0, 10.0, 100.0, 10.0).empty());

    const auto db = decibelTicks(-120.0, 0.0, 400.0, 34.0);
    ASSERT_FALSE(db.empty());
    EXPECT_EQ(db.front().label, u"-120 dB"_s);
    EXPECT_EQ(db.back().label, u"0 dB"_s);
    EXPECT_TRUE(decibelTicks(0.0, -10.0, 400.0, 34.0).empty());
}

TEST(Rulers, Formatting)
{
    EXPECT_EQ(formatTime(0.0), u"0:00"_s);
    EXPECT_EQ(formatTime(187.0), u"3:07"_s);
    EXPECT_EQ(formatTime(3723.0), u"1:02:03"_s);
    EXPECT_EQ(formatTime(2.5), u"0:02.5"_s);
    EXPECT_EQ(formatTime(-4.0), u"0:00"_s);
    EXPECT_EQ(formatFrequency(19640.0), u"19.64 kHz"_s);
    EXPECT_EQ(formatFrequency(850.0), u"850 Hz"_s);
}

} // namespace
} // namespace Fooyin::FakeBitrate
