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

#include "analysis/cutoffdetector.h"
#include "analysis/spectrumaccumulator.h"
#include "signalgen.h"

#include <gtest/gtest.h>

namespace Fooyin::FakeBitrate {
namespace {

constexpr int Rate = 44100;

SpectrumSummary summarise(const std::vector<float>& mono, int rate = Rate, const DetectorParams& params = {})
{
    SpectrumAccumulator acc{rate, 1, params};
    acc.addInterleaved(mono);
    return acc.finish();
}

// ---- Wall position sweep across typical encoder edges ----

class WallPosition : public ::testing::TestWithParam<double>
{ };

TEST_P(WallPosition, BrickwallIsLocatedWithinTolerance)
{
    const double cutoff  = GetParam();
    const auto summary   = summarise(Gen::shapedNoise(Rate, 12.0, Gen::brickwall(cutoff), 7));
    const auto analysis  = CutoffDetector{DetectorParams{}}.analyse(summary);

    ASSERT_TRUE(analysis.wall.has_value());
    EXPECT_NEAR(analysis.wall->cutoffHz, cutoff, 120.0);
    EXPECT_GT(analysis.wall->contrastDb, 40.0);
    EXPECT_GT(analysis.wall->stepDb, 12.0);
    EXPECT_LT(analysis.wall->floorDb, analysis.midRefDb - 80.0);
    EXPECT_LT(analysis.wall->upperStdDb, 8.0);
    ASSERT_TRUE(analysis.segmentConsistency.has_value());
    EXPECT_DOUBLE_EQ(*analysis.segmentConsistency, 1.0);
    EXPECT_NEAR(analysis.extentHz, cutoff, 300.0);
}

INSTANTIATE_TEST_SUITE_P(EncoderEdges, WallPosition, ::testing::Values(11000.0, 16000.0, 17200.0, 18600.0, 19700.0, 20300.0));

// ---- Non-walls ----

TEST(CutoffDetector, FullBandHasNoStrongWall)
{
    const auto analysis = CutoffDetector{DetectorParams{}}.analyse(summarise(Gen::shapedNoise(Rate, 12.0, Gen::fullBand(), 3)));
    ASSERT_TRUE(analysis.wall.has_value());  // a best boundary always exists
    EXPECT_LT(analysis.wall->contrastDb, 6.0);
    EXPECT_GT(analysis.extentHz, 21000.0);
}

TEST(CutoffDetector, GentleRolloffHasLowStep)
{
    // -24 dB/octave above 12 kHz: large overall drop, but no cliff.
    const auto analysis
        = CutoffDetector{DetectorParams{}}.analyse(summarise(Gen::shapedNoise(Rate, 12.0, Gen::rolloff(12000.0, 24.0), 4)));
    ASSERT_TRUE(analysis.wall.has_value());
    EXPECT_LT(analysis.wall->contrastDb, 20.0);
    EXPECT_LT(analysis.wall->stepDb, 12.0);
}

TEST(CutoffDetector, HissAboveWallIsNotDigitalSilence)
{
    const auto analysis = CutoffDetector{DetectorParams{}}.analyse(
        summarise(Gen::shapedNoise(Rate, 12.0, Gen::brickwallWithHiss(16000.0, -40.0), 5)));
    ASSERT_TRUE(analysis.wall.has_value());
    EXPECT_NEAR(analysis.wall->cutoffHz, 16000.0, 150.0);
    EXPECT_GT(analysis.wall->floorDb, analysis.midRefDb - 80.0);
    EXPECT_GT(analysis.extentHz, 21000.0);
}

TEST(CutoffDetector, InconsistentWallAcrossSegments)
{
    // First half walled at 16 kHz, second half full band: the walled
    // segments are fewer than the consistency threshold requires.
    const auto signal = Gen::concat(Gen::shapedNoise(Rate, 20.0, Gen::brickwall(16000.0), 8),
                                     Gen::shapedNoise(Rate, 40.0, Gen::fullBand(), 9));
    const auto analysis = CutoffDetector{DetectorParams{}}.analyse(summarise(signal));
    ASSERT_TRUE(analysis.segmentConsistency.has_value());
    EXPECT_LT(*analysis.segmentConsistency, 0.8);
    EXPECT_EQ(analysis.loudSegments, 6);
}

TEST(CutoffDetector, TooFewSegmentsForConsistency)
{
    const auto analysis
        = CutoffDetector{DetectorParams{}}.analyse(summarise(Gen::shapedNoise(Rate, 8.0, Gen::brickwall(16000.0), 10)));
    ASSERT_TRUE(analysis.wall.has_value());
    EXPECT_EQ(analysis.loudSegments, 1);
    EXPECT_FALSE(analysis.segmentConsistency.has_value());
}

TEST(CutoffDetector, EmptySummary)
{
    const auto analysis = CutoffDetector{DetectorParams{}}.analyse(SpectrumSummary{});
    EXPECT_FALSE(analysis.wall.has_value());
    EXPECT_DOUBLE_EQ(analysis.extentHz, 0.0);
}

TEST(CutoffDetector, HiResFileWallSearchStaysInAudioBand)
{
    // 96 kHz file transcoded from a 19.7 kHz-edge lossy source.
    const auto summary  = summarise(Gen::shapedNoise(96000, 12.0, Gen::brickwall(19700.0), 11), 96000);
    const auto analysis = CutoffDetector{DetectorParams{}}.analyse(summary);
    ASSERT_TRUE(analysis.wall.has_value());
    EXPECT_NEAR(analysis.wall->cutoffHz, 19700.0, 150.0);
}

TEST(CutoffDetector, FindWallWithoutBinsUsesCellResolution)
{
    const DetectorParams params;
    std::vector<float> cells(88, -40.0F);
    std::fill(cells.begin() + 64, cells.end(), -120.0F);  // wall at 16 kHz
    const auto wall = CutoffDetector{params}.findWall(cells, 22050.0);
    ASSERT_TRUE(wall.has_value());
    EXPECT_DOUBLE_EQ(wall->cutoffHz, 16000.0);
    EXPECT_DOUBLE_EQ(wall->contrastDb, 80.0);
    EXPECT_DOUBLE_EQ(wall->stepDb, 80.0);
    EXPECT_DOUBLE_EQ(wall->floorDb, -120.0);
}

TEST(CutoffDetector, FindWallOnTinyProfile)
{
    const std::vector<float> cells(4, -40.0F);  // only 1 kHz of spectrum
    EXPECT_FALSE(CutoffDetector{DetectorParams{}}.findWall(cells, 1000.0).has_value());
}

TEST(CutoffDetector, SearchCeiling)
{
    const CutoffDetector detector{DetectorParams{}};
    EXPECT_DOUBLE_EQ(detector.searchCeilingHz(22050.0), 22050.0 - 250.0 - 500.0);
    EXPECT_DOUBLE_EQ(detector.searchCeilingHz(48000.0), 24000.0 - 250.0 - 500.0);
}

TEST(CutoffDetector, MidBandReference)
{
    std::vector<float> cells(88, -90.0F);
    std::fill(cells.begin() + 4, cells.begin() + 16, -30.0F);  // 1–4 kHz
    EXPECT_DOUBLE_EQ(midBandReference(cells, 250.0), -30.0);
    EXPECT_DOUBLE_EQ(midBandReference({}, 250.0), -300.0);
}

} // namespace
} // namespace Fooyin::FakeBitrate
