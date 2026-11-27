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

#include "analysis/cellprofile.h"

#include <gtest/gtest.h>

#include <vector>

namespace Fooyin::FakeBitrate {
namespace {

TEST(CellProfile, PowerToDb)
{
    EXPECT_DOUBLE_EQ(powerToDb(1.0), 0.0);
    EXPECT_DOUBLE_EQ(powerToDb(0.01), -20.0);
    EXPECT_DOUBLE_EQ(powerToDb(0.0), -300.0);
    EXPECT_DOUBLE_EQ(powerToDb(-1.0), -300.0);
}

TEST(CellProfile, CellsTakeMedianOfBins)
{
    // 11 bins at 100 Hz → Nyquist 1000 Hz → four 250 Hz cells.
    std::vector<double> power(11, 1e-6);  // -60 dB
    power[1] = 1.0;                       // one loud tone in cell 0 is ignored by the median
    const auto cells = cellsFromPower(power, 100.0, 250.0);
    ASSERT_EQ(cells.size(), 4U);
    for(const float cell : cells) {
        EXPECT_NEAR(cell, -60.0, 1e-3);
    }
}

TEST(CellProfile, EvenCountMedianAveragesMiddleValues)
{
    // 2 bins per cell: median is the mean of both dB values.
    std::vector<double> power{1.0, 0.01, 1.0, 0.01, 1.0};
    const auto cells = cellsFromPower(power, 100.0, 200.0);
    ASSERT_EQ(cells.size(), 2U);
    EXPECT_NEAR(cells[0], -10.0, 1e-3);
}

TEST(CellProfile, CellNarrowerThanBinUsesNearestBin)
{
    std::vector<double> power{1.0, 0.01, 0.0001};
    const auto cells = cellsFromPower(power, 1000.0, 250.0);
    ASSERT_EQ(cells.size(), 8U);
    EXPECT_NEAR(cells[0], 0.0, 1e-3);
    EXPECT_NEAR(cells[2], -20.0, 1e-3);
}

TEST(CellProfile, InvalidInputGivesEmpty)
{
    EXPECT_TRUE(cellsFromPower({}, 100.0, 250.0).empty());
    const std::vector<double> power(10, 1.0);
    EXPECT_TRUE(cellsFromPower(power, 0.0, 250.0).empty());
    EXPECT_TRUE(cellsFromPower(power, 100.0, 0.0).empty());
}

class CellProfileStats : public ::testing::Test
{
protected:
    // 10 cells of 100 Hz: 0, -10, -20, ... -90 dB
    std::vector<float> m_cells{0, -10, -20, -30, -40, -50, -60, -70, -80, -90};
    CellProfile m_profile{m_cells, 100.0};
};

TEST_F(CellProfileStats, Geometry)
{
    EXPECT_EQ(m_profile.size(), 10);
    EXPECT_DOUBLE_EQ(m_profile.cellHz(), 100.0);
    EXPECT_DOUBLE_EQ(m_profile.topHz(), 1000.0);
    EXPECT_EQ(m_profile.indexOf(250.0), 2);
    EXPECT_FLOAT_EQ(m_profile[3], -30.0F);
}

TEST_F(CellProfileStats, BandStatistics)
{
    EXPECT_DOUBLE_EQ(*m_profile.mean(0.0, 200.0), -5.0);
    EXPECT_DOUBLE_EQ(*m_profile.median(0.0, 300.0), -10.0);
    EXPECT_DOUBLE_EQ(*m_profile.median(0.0, 400.0), -15.0);
    EXPECT_DOUBLE_EQ(*m_profile.max(300.0, 600.0), -30.0);
    EXPECT_DOUBLE_EQ(*m_profile.stddev(0.0, 200.0), 5.0);
}

TEST_F(CellProfileStats, EmptyOrOutOfRangeBands)
{
    EXPECT_FALSE(m_profile.mean(500.0, 500.0).has_value());
    EXPECT_FALSE(m_profile.median(2000.0, 3000.0).has_value());
    EXPECT_FALSE(m_profile.stddev(700.0, 600.0).has_value());
    EXPECT_FALSE(m_profile.max(-500.0, -100.0).has_value());
    // Clipped to the profile
    EXPECT_DOUBLE_EQ(*m_profile.mean(900.0, 5000.0), -90.0);
}

TEST_F(CellProfileStats, ContrastAtBoundary)
{
    // Below [300,500) = -30,-40 → -35; above [600,800) = -60,-70 → -65.
    EXPECT_DOUBLE_EQ(*m_profile.contrastAt(550.0, 50.0, 250.0, 1000.0), 30.0);
    // Ceiling empties the upper band
    EXPECT_FALSE(m_profile.contrastAt(550.0, 50.0, 250.0, 600.0).has_value());
}

TEST(CellProfile, ClampCells)
{
    std::vector<float> cells{-10.0F, -300.0F, -50.0F};
    clampCells(cells, -40.0);
    EXPECT_EQ(cells, (std::vector<float>{-10.0F, -40.0F, -40.0F}));
}

} // namespace
} // namespace Fooyin::FakeBitrate
