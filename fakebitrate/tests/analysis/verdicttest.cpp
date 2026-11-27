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

#include "analysis/verdict.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Fooyin::FakeBitrate {
namespace {

// A clean, consistent MP3-128-like wall in a 16-bit CD file.
VerdictInputs transcodeInputs()
{
    VerdictInputs in;
    in.stream      = {.sampleRate = 44100, .channels = 2, .containerBits = 16, .lossless = true};
    in.secondsSeen = 200.0;
    in.windowsUsed = 2000;
    in.cutoff.midRefDb           = -45.0;
    in.cutoff.extentHz           = 16750.0;
    in.cutoff.loudSegments       = 18;
    in.cutoff.segmentConsistency = 1.0;
    in.cutoff.wall = WallFeatures{.cutoffHz = 16620.0, .contrastDb = 45.0, .upperStdDb = 1.0, .stepDb = 40.0,
                                  .floorDb = -135.0};
    return in;
}

VerdictInputs genuineInputs()
{
    VerdictInputs in = transcodeInputs();
    in.cutoff.extentHz = 22000.0;
    in.cutoff.wall     = WallFeatures{.cutoffHz = 12000.0, .contrastDb = 4.0, .stepDb = 2.0, .floorDb = -70.0};
    in.cutoff.segmentConsistency = 0.0;
    return in;
}

TEST(Verdict, CleanWallIsLikelyTranscode)
{
    const auto result = decide(transcodeInputs(), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(result.confidence, 99);
    ASSERT_TRUE(result.cutoffHz.has_value());
    EXPECT_DOUBLE_EQ(*result.cutoffHz, 16620.0);
    EXPECT_NE(result.sourceEstimate.find("MP3 128k"), std::string::npos);
    EXPECT_TRUE(result.hasReason(ReasonKind::WallFound));
    EXPECT_TRUE(result.hasReason(ReasonKind::DigitalSilenceAbove));
    EXPECT_TRUE(result.hasReason(ReasonKind::ConsistentSegments));
    EXPECT_TRUE(result.hasReason(ReasonKind::MatchesEncoder));
    EXPECT_EQ(result.hires, HiResVerdict::NotApplicable);
}

TEST(Verdict, GenuineFullBand)
{
    const auto result = decide(genuineInputs(), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Genuine);
    EXPECT_EQ(result.confidence, 95);
    EXPECT_TRUE(result.hasReason(ReasonKind::FullBand));
    EXPECT_TRUE(result.hasReason(ReasonKind::NoWall));
    EXPECT_FALSE(result.cutoffHz.has_value());
}

TEST(Verdict, GenuineConfidenceDropsWithContrast)
{
    auto in                  = genuineInputs();
    in.cutoff.wall->contrastDb = 18.0;
    EXPECT_EQ(decide(in, DetectorParams{}).confidence, 70);
    in.cutoff.wall.reset();
    EXPECT_EQ(decide(in, DetectorParams{}).confidence, 95);
}

TEST(Verdict, WallAtNyquistIsFullBand)
{
    auto in                  = transcodeInputs();
    in.cutoff.wall->cutoffHz = 21500.0;  // CD anti-alias filter
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::Genuine);
}

TEST(Verdict, SingleFamilyNeverConvicts)
{
    // Only the encoder signature supports the wall.
    auto in                      = transcodeInputs();
    in.cutoff.wall->floorDb      = -60.0;
    in.cutoff.segmentConsistency = 0.2;
    const auto result            = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Uncertain);
    EXPECT_EQ(result.confidence, 45);
    EXPECT_TRUE(result.hasReason(ReasonKind::ContentAboveWall));
    EXPECT_TRUE(result.hasReason(ReasonKind::InconsistentSegments));
}

TEST(Verdict, NoSupportingFamilyIsBandLimited)
{
    auto in                      = transcodeInputs();
    in.cutoff.wall->cutoffHz     = 14000.0;  // no encoder edge here
    in.cutoff.wall->floorDb      = -60.0;
    in.cutoff.segmentConsistency = 0.1;
    const auto result            = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::BandLimited);
    EXPECT_TRUE(result.hasReason(ReasonKind::NoEncoderMatch));
}

TEST(Verdict, GentleSlopeIsBandLimitedUnlessSilentAbove)
{
    auto in                = transcodeInputs();
    in.cutoff.wall->stepDb = 6.0;
    in.cutoff.wall->floorDb = -60.0;
    auto result            = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::BandLimited);
    EXPECT_TRUE(result.hasReason(ReasonKind::GentleSlope));

    in.cutoff.wall->floorDb = -135.0;  // digital silence overrides the slope
    result                  = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
}

TEST(Verdict, SilenceThresholdFollowsContainerDepth)
{
    // -125 dB is above 16-bit quantisation noise + margin? No: 16-bit floor is
    // ≈ -131 dB, +12 margin = -119 → -125 is silent. In a 24-bit file the
    // quantisation floor is far lower, so the mid-band rule (-45 - 80) decides.
    auto in                      = transcodeInputs();
    in.cutoff.wall->floorDb      = -122.0;
    in.cutoff.segmentConsistency = 0.0;
    EXPECT_TRUE(decide(in, DetectorParams{}).hasReason(ReasonKind::DigitalSilenceAbove));

    in.stream.containerBits = 24;
    EXPECT_TRUE(decide(in, DetectorParams{}).hasReason(ReasonKind::ContentAboveWall));
}

TEST(Verdict, SensitivityChangesConviction)
{
    auto in                      = transcodeInputs();
    in.cutoff.segmentConsistency = 0.1;  // two families: silence + signature
    EXPECT_EQ(decide(in, DetectorParams::forSensitivity(Sensitivity::Balanced)).verdict,
              LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(decide(in, DetectorParams::forSensitivity(Sensitivity::Conservative)).verdict,
              LosslessVerdict::Uncertain);
}

TEST(Verdict, TooFewSegmentsLeavesConsistencyOut)
{
    auto in = transcodeInputs();
    in.cutoff.segmentConsistency.reset();
    const auto result = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);  // silence + signature
    EXPECT_FALSE(result.hasReason(ReasonKind::ConsistentSegments));
    EXPECT_FALSE(result.hasReason(ReasonKind::InconsistentSegments));
}

TEST(Verdict, InconclusiveCases)
{
    auto in        = transcodeInputs();
    in.secondsSeen = 4.0;
    auto result    = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Inconclusive);
    EXPECT_TRUE(result.hasReason(ReasonKind::TooShort));

    in             = transcodeInputs();
    in.windowsUsed = 0;
    result         = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Inconclusive);
    EXPECT_TRUE(result.hasReason(ReasonKind::TooQuiet));

    in                 = genuineInputs();
    in.cutoff.extentHz = 9000.0;  // old recording, nothing above 9 kHz and no wall
    result             = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Inconclusive);
    EXPECT_TRUE(result.hasReason(ReasonKind::LittleHfContent));
}

// ---- Lossy input ----

VerdictInputs lossyInputs(int declaredKbps, double cutoffHz)
{
    auto in   = transcodeInputs();
    in.stream = {.sampleRate   = 44100,
                 .channels     = 2,
                 .lossless     = false,
                 .lossyFamily  = CodecFamily::Mp3,
                 .declaredKbps = declaredKbps};
    in.cutoff.wall->cutoffHz = cutoffHz;
    return in;
}

TEST(Verdict, LossyFakeBitrate)
{
    const auto result = decide(lossyInputs(320, 16620.0), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::FakeBitrate);
    EXPECT_EQ(result.estimatedKbps, 128);
    EXPECT_GE(result.confidence, 60);
    EXPECT_TRUE(result.hasReason(ReasonKind::LossyCutoffTooLow));
}

TEST(Verdict, LossyConsistent)
{
    auto result = decide(lossyInputs(320, 20100.0), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::ConsistentLossy);
    EXPECT_TRUE(result.hasReason(ReasonKind::LossyCutoffExpected));

    result = decide(lossyInputs(128, 16620.0), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::ConsistentLossy);

    // Unknown bitrate: nothing to compare against.
    result = decide(lossyInputs(0, 16620.0), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::ConsistentLossy);
}

TEST(Verdict, LossyFullBandIsConsistent)
{
    auto in = lossyInputs(245, 0.0);
    in.cutoff.wall->contrastDb = 3.0;
    in.cutoff.extentHz         = 21500.0;
    const auto result          = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::ConsistentLossy);
    EXPECT_TRUE(result.hasReason(ReasonKind::LossyCutoffExpected));
}

TEST(Verdict, LossyNotChecked)
{
    auto in       = lossyInputs(320, 16620.0);
    in.checkLossy = false;
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::NotChecked);
}

// ---- Hi-res axis ----

TEST(Verdict, HiResAxis)
{
    auto in              = genuineInputs();
    in.stream.sampleRate = 96000;
    in.hires.applicable  = true;
    EXPECT_EQ(decide(in, DetectorParams{}).hires, HiResVerdict::Genuine);

    in.hires.sourceRate    = 44100;
    in.hires.contentEdgeHz = 21800.0;
    auto result            = decide(in, DetectorParams{});
    EXPECT_EQ(result.hires, HiResVerdict::Upsampled);
    EXPECT_EQ(result.upsampledFrom, 44100);
    EXPECT_TRUE(result.hasReason(ReasonKind::Upsampled));

    in.bits = {.containerBits = 24, .effectiveBits = 16};
    result  = decide(in, DetectorParams{});
    EXPECT_EQ(result.hires, HiResVerdict::UpsampledAndPadded);
    EXPECT_TRUE(result.hasReason(ReasonKind::PaddedBits));

    in.hires.sourceRate.reset();
    EXPECT_EQ(decide(in, DetectorParams{}).hires, HiResVerdict::PaddedBitDepth);

    in.checkHiRes = false;
    EXPECT_EQ(decide(in, DetectorParams{}).hires, HiResVerdict::NotApplicable);
}

TEST(Verdict, TwentyFourBitCdIsGenuineHiResDepth)
{
    auto in    = genuineInputs();
    in.bits    = {.containerBits = 24, .effectiveBits = 24};
    EXPECT_EQ(decide(in, DetectorParams{}).hires, HiResVerdict::Genuine);
}

TEST(Verdict, LossyTranscodeInHiResContainerIsUpsampled)
{
    auto in              = transcodeInputs();
    in.stream.sampleRate = 96000;
    in.hires.applicable  = true;
    auto result          = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(result.hires, HiResVerdict::Upsampled);
    EXPECT_EQ(result.upsampledFrom, 44100);

    in.bits = {.containerBits = 24, .effectiveBits = 16};
    EXPECT_EQ(decide(in, DetectorParams{}).hires, HiResVerdict::UpsampledAndPadded);
}

// ---- Codec frame grid ----

VerdictInputs withGrid(VerdictInputs in, std::optional<double> mp3, std::optional<double> aac = {},
                       std::optional<double> vorbis = {})
{
    in.grid = {.measured = true, .excerptSeconds = 30.0, .aacRatio = aac, .vorbisRatio = vorbis, .mp3Ratio = mp3};
    return in;
}

TEST(Verdict, StrongGridConvictsAFullBandFile)
{
    const auto result = decide(withGrid(genuineInputs(), 5.4), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(result.confidence, 95);
    EXPECT_EQ(result.sourceEstimate, "MP3 V0 / no lowpass");
    EXPECT_EQ(result.gridFamily, CodecFamily::Mp3);
    ASSERT_TRUE(result.gridRatio.has_value());
    EXPECT_DOUBLE_EQ(*result.gridRatio, 5.4);
    EXPECT_TRUE(result.hasReason(ReasonKind::FullBand));
    EXPECT_TRUE(result.hasReason(ReasonKind::NoWall));
    ASSERT_TRUE(result.hasReason(ReasonKind::CodecGrid));
    const auto grid = std::ranges::find(result.reasons, ReasonKind::CodecGrid, &Reason::kind);
    EXPECT_EQ(grid->text, "MP3");
    EXPECT_DOUBLE_EQ(grid->b, 1.0);
    EXPECT_FALSE(result.cutoffHz.has_value());

    EXPECT_EQ(decide(withGrid(genuineInputs(), {}, 3.0), DetectorParams{}).confidence, 85);
    EXPECT_EQ(decide(withGrid(genuineInputs(), {}, 27.0), DetectorParams{}).sourceEstimate,
              "AAC 256k+ / no lowpass");
    EXPECT_EQ(decide(withGrid(genuineInputs(), {}, 1.9, 8.8), DetectorParams{}).sourceEstimate,
              "Vorbis q6+ / no lowpass");
}

TEST(Verdict, ReviewGridAloneIsUncertain)
{
    const auto result = decide(withGrid(genuineInputs(), 2.4), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Uncertain);
    EXPECT_EQ(result.confidence, 45);
    const auto grid = std::ranges::find(result.reasons, ReasonKind::CodecGrid, &Reason::kind);
    ASSERT_NE(grid, result.reasons.end());
    EXPECT_DOUBLE_EQ(grid->b, 0.0);
}

TEST(Verdict, NoGridIsReportedOnGenuineFiles)
{
    const auto result = decide(withGrid(genuineInputs(), 1.3, 1.2, 1.25), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Genuine);
    EXPECT_FALSE(result.gridFamily.has_value());
    ASSERT_TRUE(result.gridRatio.has_value());
    EXPECT_DOUBLE_EQ(*result.gridRatio, 1.3);
    const auto none = std::ranges::find(result.reasons, ReasonKind::NoCodecGrid, &Reason::kind);
    ASSERT_NE(none, result.reasons.end());
    EXPECT_DOUBLE_EQ(none->a, 1.3);

    // Not measured (too short, disabled): no grid reason at all.
    auto unmeasured = decide(genuineInputs(), DetectorParams{});
    EXPECT_FALSE(unmeasured.hasReason(ReasonKind::NoCodecGrid));
    EXPECT_FALSE(unmeasured.gridRatio.has_value());
    auto empty         = genuineInputs();
    empty.grid.measured = true;  // measured but every reading abstained
    EXPECT_FALSE(decide(empty, DetectorParams{}).gridRatio.has_value());
}

TEST(Verdict, GridCompletesANearNyquistWall)
{
    auto in                  = transcodeInputs();
    in.cutoff.wall->cutoffHz = 20150.0;  // MP3 320k
    in.cutoff.segmentConsistency = 0.5;  // only two families without the grid
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::Uncertain);

    // A review-level grid is the third family.
    auto result = decide(withGrid(in, 2.5), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(result.sourceEstimate, "MP3 320k");

    // A grid of another family keeps only that family's candidates.
    result = decide(withGrid(in, {}, {}, 3.5), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(result.sourceEstimate, "Vorbis");
    EXPECT_GE(result.confidence, 87);
}

TEST(Verdict, StrongGridOverridesAMasteringSlope)
{
    auto in                  = transcodeInputs();
    in.cutoff.wall->stepDb   = 6.0;
    in.cutoff.wall->floorDb  = -60.0;
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::BandLimited);
    const auto result = decide(withGrid(in, 6.0), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_TRUE(result.hasReason(ReasonKind::GentleSlope));
}

TEST(Verdict, StrongGridConvictsLittleHfContent)
{
    auto in            = genuineInputs();
    in.cutoff.extentHz = 9000.0;
    in.cutoff.wall.reset();
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::Inconclusive);
    EXPECT_EQ(decide(withGrid(in, {}, 12.0), DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);
}

TEST(Verdict, GridIsIgnoredForLossyInput)
{
    auto in            = withGrid(genuineInputs(), 9.0);
    in.stream.lossless = false;
    in.stream.lossyFamily  = CodecFamily::Mp3;
    in.stream.declaredKbps = 320;
    const auto result      = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::ConsistentLossy);
    EXPECT_FALSE(result.gridRatio.has_value());
    EXPECT_FALSE(result.hasReason(ReasonKind::CodecGrid));
}

TEST(Verdict, GridThresholdsFollowSensitivity)
{
    const auto in = withGrid(genuineInputs(), 3.2);
    EXPECT_EQ(decide(in, DetectorParams::forSensitivity(Sensitivity::Conservative)).verdict,
              LosslessVerdict::Uncertain);
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(decide(withGrid(genuineInputs(), 2.2), DetectorParams::forSensitivity(Sensitivity::Aggressive)).verdict,
              LosslessVerdict::Uncertain);
    EXPECT_EQ(decide(withGrid(genuineInputs(), 1.9), DetectorParams::forSensitivity(Sensitivity::Aggressive)).verdict,
              LosslessVerdict::Uncertain);
    EXPECT_EQ(decide(withGrid(genuineInputs(), 1.9), DetectorParams{}).verdict, LosslessVerdict::Genuine);
}

TEST(Verdict, NearNyquistNeedsACodecGrid)
{
    // A steep, silent, consistent wall at 20 kHz matching Opus / MP3 320k:
    // also exactly what a mastering brick wall looks like.
    auto in                  = transcodeInputs();
    in.cutoff.wall->cutoffHz = 20060.0;
    auto result              = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Uncertain);
    EXPECT_EQ(result.confidence, 65);
    EXPECT_TRUE(result.hasReason(ReasonKind::NearNyquist));
    in.cutoff.wall->cutoffHz = 19800.0;  // the zone starts at 0.895 × 22050
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::Uncertain);
    in.cutoff.wall->cutoffHz = 19450.0;  // LAME 256k: below it
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);

    // With a review-level grid three families convict...
    in.cutoff.wall->cutoffHz = 20100.0;
    in.cutoff.wall->floorDb  = -60.0;  // not silent: consistency + signature + grid
    EXPECT_EQ(decide(withGrid(in, 2.2), DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);
    // ...but not two.
    in.cutoff.segmentConsistency = 0.2;
    EXPECT_EQ(decide(withGrid(in, 2.2), DetectorParams{}).verdict, LosslessVerdict::Uncertain);
    // A strong grid always does.
    EXPECT_EQ(decide(withGrid(in, 4.0), DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);
}

} // namespace
} // namespace Fooyin::FakeBitrate
