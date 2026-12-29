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

TEST(Verdict, LimitedHiRes)
{
    auto in                = genuineInputs();
    in.stream.sampleRate   = 96000;
    in.hires               = {.applicable = true, .contentEdgeHz = 28000.0, .limited = true};
    in.bits                = {.containerBits = 24, .effectiveBits = 24};
    auto result            = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Genuine);
    EXPECT_EQ(result.hires, HiResVerdict::Limited);
    EXPECT_TRUE(result.hasReason(ReasonKind::LimitedHiRes));
    EXPECT_FALSE(result.upsampledFrom.has_value());

    // Padding is the stronger finding; the limited band stays in the reasons.
    in.bits.effectiveBits = 16;
    result                = decide(in, DetectorParams{});
    EXPECT_EQ(result.hires, HiResVerdict::PaddedBitDepth);
    EXPECT_TRUE(result.hasReason(ReasonKind::LimitedHiRes));

    in.checkHiRes = false;
    EXPECT_FALSE(decide(in, DetectorParams{}).hasReason(ReasonKind::LimitedHiRes));

    // A lossy source explains the missing band better.
    auto lossy              = transcodeInputs();
    lossy.stream.sampleRate = 96000;
    lossy.hires             = {.applicable = true, .contentEdgeHz = 16750.0, .limited = true};
    result                  = decide(lossy, DetectorParams{});
    EXPECT_EQ(result.hires, HiResVerdict::Upsampled);
    EXPECT_FALSE(result.hasReason(ReasonKind::LimitedHiRes));
}

TEST(Verdict, PartlyUsedBitsAreOnlyMentioned)
{
    auto in           = genuineInputs();
    in.bits           = {.containerBits = 24, .effectiveBits = 20};
    const auto result = decide(in, DetectorParams{});
    EXPECT_EQ(result.hires, HiResVerdict::Genuine);
    EXPECT_TRUE(result.hasReason(ReasonKind::PartialBits));
    EXPECT_FALSE(result.hasReason(ReasonKind::PaddedBits));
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


// ---- Quantizer steps ----

VerdictInputs withSteps(VerdictInputs in, CodecFamily family, double fraction, double baseline,
                        std::optional<double> holes = 1.3)
{
    in.grid.measured       = true;
    in.grid.excerptSeconds = 30.0;
    in.grid.mp3Ratio       = holes;
    const CodecGridAnalysis::Steps steps{.fraction = fraction, .baseline = baseline};
    (family == CodecFamily::Mp3 ? in.grid.mp3Steps : in.grid.aacSteps) = steps;
    return in;
}

TEST(Verdict, StrongStepsConvictWithoutAHoleGrid)
{
    // A limited V0: the limiter filled the holes but the steps remain.
    const auto result = decide(withSteps(genuineInputs(), CodecFamily::Mp3, 0.45, 0.05), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(result.confidence, 90);
    EXPECT_EQ(result.gridFamily, CodecFamily::Mp3);
    ASSERT_TRUE(result.gridSteps.has_value());
    EXPECT_NEAR(result.gridSteps->steps.excess(), 0.40, 1e-12);
    EXPECT_FALSE(result.hasReason(ReasonKind::CodecGrid));
    EXPECT_FALSE(result.hasReason(ReasonKind::NoCodecGrid));
    const auto steps = std::ranges::find(result.reasons, ReasonKind::QuantizerSteps, &Reason::kind);
    ASSERT_NE(steps, result.reasons.end());
    EXPECT_EQ(steps->text, "MP3");
    EXPECT_DOUBLE_EQ(steps->a, 0.45);
    EXPECT_DOUBLE_EQ(steps->b, 0.05);
    EXPECT_DOUBLE_EQ(steps->c, 1.0);

    // Hole readings may abstain entirely.
    const auto alone = decide(withSteps(genuineInputs(), CodecFamily::Aac, 0.7, 0.02, std::nullopt), DetectorParams{});
    EXPECT_EQ(alone.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(alone.confidence, 95);
    EXPECT_FALSE(alone.gridRatio.has_value());
}

TEST(Verdict, ReviewStepsAloneAreUncertain)
{
    const auto result = decide(withSteps(genuineInputs(), CodecFamily::Aac, 0.15, 0.03), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Uncertain);
    EXPECT_EQ(result.confidence, 45);
    const auto steps = std::ranges::find(result.reasons, ReasonKind::QuantizerSteps, &Reason::kind);
    ASSERT_NE(steps, result.reasons.end());
    EXPECT_DOUBLE_EQ(steps->c, 0.0);
}

TEST(Verdict, GenuineStepsReadingIsNotEvidence)
{
    const auto result = decide(withSteps(genuineInputs(), CodecFamily::Mp3, 0.06, 0.03), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Genuine);
    EXPECT_FALSE(result.gridFamily.has_value());
    EXPECT_FALSE(result.hasReason(ReasonKind::QuantizerSteps));
    EXPECT_TRUE(result.hasReason(ReasonKind::NoCodecGrid));
    ASSERT_TRUE(result.gridSteps.has_value());  // still shown in the bench
}

TEST(Verdict, HoleGridNamesTheFamilyWhenBothFire)
{
    // Vorbis also leaves AAC-like steps; the hole grid knows the window.
    auto in        = withSteps(genuineInputs(), CodecFamily::Aac, 0.4, 0.05);
    in.grid.vorbisRatio = 3.5;
    const auto result   = decide(in, DetectorParams{});
    EXPECT_EQ(result.gridFamily, CodecFamily::Vorbis);
    EXPECT_TRUE(result.hasReason(ReasonKind::CodecGrid));
    EXPECT_TRUE(result.hasReason(ReasonKind::QuantizerSteps));
}

TEST(Verdict, StepsCompleteANearNyquistWall)
{
    auto in                      = transcodeInputs();
    in.cutoff.wall->cutoffHz     = 20150.0;
    in.cutoff.segmentConsistency = 0.5;
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::Uncertain);
    const auto result = decide(withSteps(in, CodecFamily::Mp3, 0.16, 0.04), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(result.sourceEstimate, "MP3 320k");
}

TEST(Verdict, StepsThresholdsFollowSensitivity)
{
    const auto in = withSteps(genuineInputs(), CodecFamily::Mp3, 0.22, 0.02);
    EXPECT_EQ(decide(in, DetectorParams::forSensitivity(Sensitivity::Conservative)).verdict,
              LosslessVerdict::Uncertain);
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);
    const auto faint = withSteps(genuineInputs(), CodecFamily::Mp3, 0.11, 0.02);
    EXPECT_EQ(decide(faint, DetectorParams::forSensitivity(Sensitivity::Aggressive)).verdict,
              LosslessVerdict::Uncertain);
    EXPECT_EQ(decide(faint, DetectorParams{}).verdict, LosslessVerdict::Genuine);
}


// ---- lossprint classifier ----

VerdictInputs withClassifier(VerdictInputs in, double probability, std::string encoder = "Opus", double kbps = 160.0)
{
    in.classifier = ClassifierReading{.probability = probability, .encoder = std::move(encoder), .bitrateKbps = kbps,
                                      .windows = 6};
    return in;
}

const Reason* classifierReason(const AnalysisResult& result)
{
    const auto it = std::ranges::find(result.reasons, ReasonKind::Classifier, &Reason::kind);
    return it == result.reasons.end() ? nullptr : &*it;
}

TEST(Verdict, StrongClassifierConvictsAFullBandFile)
{
    // An Opus or MP2 transcode: no wall, no MP3/AAC/Vorbis grid.
    const auto result = decide(withClassifier(genuineInputs(), 0.9995), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(result.confidence, 94);
    EXPECT_EQ(result.sourceEstimate, "Opus ~160 kbps");
    ASSERT_TRUE(result.classifier.has_value());
    EXPECT_DOUBLE_EQ(result.classifier->probability, 0.9995);
    const Reason* reason = classifierReason(result);
    ASSERT_NE(reason, nullptr);
    EXPECT_DOUBLE_EQ(reason->c, 2.0);
    EXPECT_EQ(reason->text, "Opus");
    EXPECT_DOUBLE_EQ(reason->b, 160.0);

    EXPECT_EQ(decide(withClassifier(genuineInputs(), 1.0), DetectorParams{}).confidence, 95);
    EXPECT_EQ(decide(withClassifier(genuineInputs(), 0.99), DetectorParams{}).confidence, 80);
}

TEST(Verdict, SupportingClassifierAloneIsUncertain)
{
    const auto result = decide(withClassifier(genuineInputs(), 0.95, "MP2", 384.0), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Uncertain);
    EXPECT_EQ(result.confidence, 45);
    EXPECT_EQ(result.sourceEstimate, "MP2 ~384 kbps");
    ASSERT_NE(classifierReason(result), nullptr);
    EXPECT_DOUBLE_EQ(classifierReason(result)->c, 1.0);
}

TEST(Verdict, ClassifierAndAReviewGridConvictTogether)
{
    auto in           = withClassifier(genuineInputs(), 0.92, "MP3", 250.0);
    in.grid.measured  = true;
    in.grid.mp3Ratio  = 2.4;
    const auto result = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(result.confidence, 85);
    EXPECT_EQ(result.gridFamily, CodecFamily::Mp3);  // the grid names the source
    EXPECT_TRUE(result.hasReason(ReasonKind::CodecGrid));
    EXPECT_TRUE(result.hasReason(ReasonKind::Classifier));
}

TEST(Verdict, ALowClassifierScoreNeverClears)
{
    const auto convicted = decide(withClassifier(transcodeInputs(), 0.001, "MP3"), DetectorParams{});
    EXPECT_EQ(convicted.verdict, LosslessVerdict::LikelyTranscode);
    ASSERT_NE(classifierReason(convicted), nullptr);
    EXPECT_DOUBLE_EQ(classifierReason(convicted)->c, 0.0);

    const auto genuine = decide(withClassifier(genuineInputs(), 0.01, "AAC"), DetectorParams{});
    EXPECT_EQ(genuine.verdict, LosslessVerdict::Genuine);
    ASSERT_NE(classifierReason(genuine), nullptr);
    EXPECT_DOUBLE_EQ(classifierReason(genuine)->c, 0.0);
}

TEST(Verdict, ClassifierCompletesANearNyquistWall)
{
    // A 20 kHz wall: a mastering brick wall or Opus / MP3 320k.
    auto in                  = transcodeInputs();
    in.cutoff.wall->cutoffHz = 20060.0;
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::Uncertain);
    EXPECT_EQ(decide(withClassifier(in, 0.93), DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(decide(withClassifier(in, 0.2), DetectorParams{}).verdict, LosslessVerdict::Uncertain);
}

TEST(Verdict, StrongClassifierNeedsOneMoreFamilyAtAWall)
{
    // A wall with content above it and no consistency: the encoder match is its only family.
    auto in                      = transcodeInputs();
    in.cutoff.wall->floorDb      = -60.0;
    in.cutoff.segmentConsistency = 0.1;
    const auto oneFamily         = decide(in, DetectorParams{});
    ASSERT_TRUE(oneFamily.hasReason(ReasonKind::MatchesEncoder));
    EXPECT_EQ(oneFamily.verdict, LosslessVerdict::Uncertain);
    const auto withModel = decide(withClassifier(in, 0.995, "MP3", 128.0), DetectorParams{});
    EXPECT_EQ(withModel.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_GE(withModel.confidence, 87);
    EXPECT_NE(withModel.sourceEstimate.find("MP3 128k"), std::string::npos);  // the wall's estimate stays

    // With no other family, even a strong classifier only supports (two families needed).
    double unmatched{10000.0};
    while(!estimateSources(unmatched, DetectorParams{}.signatureToleranceScale).empty()) {
        unmatched += 25.0;
    }
    ASSERT_LT(unmatched, 16000.0);
    in.cutoff.wall->cutoffHz = unmatched;
    const auto noFamily      = decide(withClassifier(in, 0.995, "AAC", 96.0), DetectorParams{});
    ASSERT_TRUE(noFamily.hasReason(ReasonKind::NoEncoderMatch));
    EXPECT_EQ(noFamily.verdict, LosslessVerdict::Uncertain);
    EXPECT_EQ(noFamily.sourceEstimate, "AAC ~96 kbps");
}

TEST(Verdict, StrongClassifierOverridesAMasteringSlope)
{
    auto in                 = transcodeInputs();
    in.cutoff.wall->stepDb  = 6.0;
    in.cutoff.wall->floorDb = -60.0;
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::BandLimited);
    EXPECT_EQ(decide(withClassifier(in, 0.999), DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);
}

TEST(Verdict, CleanCodecTestsLeaveAWallUncertain)
{
    // A steep, silent, consistent wall is also what a band-limited master
    // looks like; when the codec tests ran and found nothing, it does not convict.
    const auto clean  = withGrid(transcodeInputs(), 1.3, 1.3);
    const auto result = decide(clean, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Uncertain);
    EXPECT_EQ(result.confidence, 65);
    EXPECT_TRUE(result.hasReason(ReasonKind::NoCodecTraces));
    EXPECT_TRUE(result.hasReason(ReasonKind::NoCodecGrid));

    // Any codec-specific family convicts again.
    EXPECT_EQ(decide(withGrid(transcodeInputs(), 2.2), DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_EQ(decide(withClassifier(clean, 0.95), DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);

    // Where the codec tests cannot run (e.g. a 96 kHz container) the wall still convicts.
    const auto unmeasured = decide(transcodeInputs(), DetectorParams{});
    EXPECT_EQ(unmeasured.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_FALSE(unmeasured.hasReason(ReasonKind::NoCodecTraces));
    // Nor when they ran without a reading: no grid model for the rate.
    EXPECT_EQ(decide(withGrid(transcodeInputs(), {}), DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);
    // Nor above 48 kHz: a lossy source was resampled to get there, which
    // erases its frame grid, so a clean reading proves nothing.
    auto hires                 = withGrid(transcodeInputs(), 1.3, 1.3);
    hires.stream.sampleRate    = 96000;
    hires.stream.containerBits = 24;
    EXPECT_EQ(decide(hires, DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);
}

TEST(Verdict, CleanNearNyquistWallIsBandLimited)
{
    // A 20.5 kHz mastering brick wall: the frame grid and lossprint both read
    // the file and found nothing, so it is band-limited, not suspicious.
    auto in                  = withClassifier(withGrid(transcodeInputs(), 1.3, 1.3), 0.0001);
    in.cutoff.wall->cutoffHz = 20500.0;
    const auto result        = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::BandLimited);
    EXPECT_TRUE(result.hasReason(ReasonKind::NoCodecTraces));
    EXPECT_TRUE(result.hasReason(ReasonKind::NearNyquist));

    // Either test missing or leaning towards a transcode keeps it Uncertain.
    auto noModel       = in;
    noModel.classifier.reset();
    EXPECT_EQ(decide(noModel, DetectorParams{}).verdict, LosslessVerdict::Uncertain);
    auto noGrid = in;
    noGrid.grid = {};
    EXPECT_EQ(decide(noGrid, DetectorParams{}).verdict, LosslessVerdict::Uncertain);
    auto leaning                   = in;
    leaning.classifier->probability = 0.6;
    EXPECT_EQ(decide(leaning, DetectorParams{}).verdict, LosslessVerdict::Uncertain);
    // And codec evidence still convicts.
    EXPECT_EQ(decide(withGrid(in, 2.2), DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);
}

//! A full-band 320 kbps MP3 with a lossprint reading of @p kbps.
VerdictInputs lossyWithEstimate(double kbps, double probability = 0.9999)
{
    auto in                = withClassifier(genuineInputs(), probability, "MP3", kbps);
    in.stream.lossless     = false;
    in.stream.lossyFamily  = CodecFamily::Mp3;
    in.stream.declaredKbps = 320;
    return in;
}

const Reason* bitrateReason(const AnalysisResult& result)
{
    const auto it = std::ranges::find(result.reasons, ReasonKind::ClassifierBitrate, &Reason::kind);
    return it == result.reasons.end() ? nullptr : &*it;
}

TEST(Verdict, LossyInputIgnoresTheTranscodeProbability)
{
    // Every lossy file "is" a transcode to lossprint; only its bitrate head counts.
    const auto result = decide(lossyWithEstimate(310.0), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::ConsistentLossy);
    EXPECT_FALSE(result.hasReason(ReasonKind::Classifier));
    ASSERT_TRUE(result.classifier.has_value());
    const Reason* reason = bitrateReason(result);
    ASSERT_NE(reason, nullptr);
    EXPECT_DOUBLE_EQ(reason->a, 310.0);
    EXPECT_DOUBLE_EQ(reason->b, 320.0);
    EXPECT_DOUBLE_EQ(reason->c, 0.0);
}

TEST(Verdict, LossyEstimateFarBelowDeclaredIsFakeBitrate)
{
    const auto result = decide(lossyWithEstimate(150.0), DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::FakeBitrate);
    EXPECT_EQ(result.estimatedKbps, 150);
    // ratio 0.469 against 0.80: 70 + 25 · 0.331 / 0.40
    EXPECT_EQ(result.confidence, 91);
    ASSERT_NE(bitrateReason(result), nullptr);
    EXPECT_DOUBLE_EQ(bitrateReason(result)->c, 1.0);

    EXPECT_EQ(decide(lossyWithEstimate(40.0), DetectorParams{}).confidence, 95);  // capped
    EXPECT_EQ(decide(lossyWithEstimate(255.0), DetectorParams{}).confidence, 70); // just below
    EXPECT_EQ(decide(lossyWithEstimate(257.0), DetectorParams{}).verdict, LosslessVerdict::ConsistentLossy);
}

TEST(Verdict, LossyEstimateAddsToACutoffConviction)
{
    auto in       = withClassifier(lossyInputs(320, 16620.0), 0.9999, "MP3", 262.0);
    const auto ok = decide(in, DetectorParams{});
    EXPECT_EQ(ok.verdict, LosslessVerdict::FakeBitrate);
    EXPECT_EQ(ok.estimatedKbps, 128);  // the cutoff's estimate stays
    ASSERT_NE(bitrateReason(ok), nullptr);
    EXPECT_DOUBLE_EQ(bitrateReason(ok)->c, 0.0);

    in.classifier->bitrateKbps = 40.0;
    const auto both            = decide(in, DetectorParams{});
    EXPECT_EQ(both.verdict, LosslessVerdict::FakeBitrate);
    EXPECT_EQ(both.estimatedKbps, 128);
    EXPECT_GE(both.confidence, 95);
}

TEST(Verdict, EstimateAtTheDeclaredBitrateLeavesALowCutoffUncertain)
{
    // An honest 320 of a master band-limited at 16 kHz has the cutoff of a
    // re-encode; lossprint still reads the full bitrate.
    auto in           = withClassifier(lossyInputs(320, 16620.0), 0.9999, "MP3", 300.0);
    const auto result = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Uncertain);
    EXPECT_EQ(result.confidence, 45);
    EXPECT_FALSE(result.estimatedKbps.has_value());
    EXPECT_TRUE(result.hasReason(ReasonKind::LossyCutoffTooLow));
    EXPECT_TRUE(result.hasReason(ReasonKind::BitrateContradictsCutoff));

    in.classifier->bitrateKbps = 272.0;  // ratio 0.85: the threshold
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::Uncertain);
    in.classifier->bitrateKbps = 270.0;
    const auto below = decide(in, DetectorParams{});
    EXPECT_EQ(below.verdict, LosslessVerdict::FakeBitrate);
    EXPECT_FALSE(below.hasReason(ReasonKind::BitrateContradictsCutoff));

    // Without a reading the cutoff decides alone.
    EXPECT_EQ(decide(lossyInputs(320, 16620.0), DetectorParams{}).verdict, LosslessVerdict::FakeBitrate);
}

TEST(Verdict, LossyIntactRatioFollowsSensitivity)
{
    auto in = withClassifier(lossyInputs(320, 16620.0), 0.9999, "MP3", 262.0);  // ratio 0.82
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::FakeBitrate);
    EXPECT_EQ(decide(in, DetectorParams::forSensitivity(Sensitivity::Conservative)).verdict,
              LosslessVerdict::Uncertain);
    in.classifier->bitrateKbps = 285.0;  // ratio 0.89
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::Uncertain);
    EXPECT_EQ(decide(in, DetectorParams::forSensitivity(Sensitivity::Aggressive)).verdict,
              LosslessVerdict::FakeBitrate);
}

TEST(Verdict, LossyEstimateNeedsADeclaredBitrate)
{
    auto in                = lossyWithEstimate(100.0);
    in.stream.declaredKbps = 0;
    const auto result      = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::ConsistentLossy);
    EXPECT_EQ(bitrateReason(result), nullptr);
}

TEST(Verdict, LossyEstimateIsNotUsedWhenInconclusive)
{
    auto in            = lossyWithEstimate(100.0);
    in.cutoff.extentHz = 3000.0;  // too little high-frequency content to judge
    const auto result  = decide(in, DetectorParams{});
    EXPECT_EQ(result.verdict, LosslessVerdict::Inconclusive);
    EXPECT_EQ(bitrateReason(result), nullptr);
}

TEST(Verdict, LossyBitrateRatioFollowsSensitivity)
{
    const auto in = lossyWithEstimate(224.0);  // ratio 0.70
    EXPECT_EQ(decide(in, DetectorParams{}).verdict, LosslessVerdict::FakeBitrate);
    EXPECT_EQ(decide(in, DetectorParams::forSensitivity(Sensitivity::Conservative)).verdict,
              LosslessVerdict::ConsistentLossy);
    EXPECT_EQ(decide(lossyWithEstimate(256.0), DetectorParams::forSensitivity(Sensitivity::Aggressive)).verdict,
              LosslessVerdict::FakeBitrate);  // ratio 0.80
}

TEST(Verdict, ClassifierThresholdsFollowSensitivity)
{
    const auto strong = withClassifier(genuineInputs(), 0.993);
    EXPECT_EQ(decide(strong, DetectorParams::forSensitivity(Sensitivity::Conservative)).verdict,
              LosslessVerdict::Uncertain);
    EXPECT_EQ(decide(strong, DetectorParams{}).verdict, LosslessVerdict::LikelyTranscode);
    const auto faint = withClassifier(genuineInputs(), 0.85);
    EXPECT_EQ(decide(faint, DetectorParams::forSensitivity(Sensitivity::Aggressive)).verdict,
              LosslessVerdict::Uncertain);
    EXPECT_EQ(decide(faint, DetectorParams{}).verdict, LosslessVerdict::Genuine);
}

} // namespace
} // namespace Fooyin::FakeBitrate
