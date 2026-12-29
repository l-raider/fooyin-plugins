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

#include "analysis/hiresdetector.h"
#include "analysis/spectrumaccumulator.h"
#include "signalgen.h"

#include <gtest/gtest.h>

namespace Fooyin::FakeBitrate {
namespace {

SpectrumSummary summarise(const std::vector<float>& mono, int rate)
{
    SpectrumAccumulator acc{rate, 1, DetectorParams{}};
    acc.addInterleaved(mono);
    return acc.finish();
}

HiResAnalysis analyse(const Gen::Shape& shape, int rate)
{
    return HiResDetector{DetectorParams{}}.analyse(summarise(Gen::shapedNoise(rate, 6.0, shape, 21), rate));
}

TEST(HiResDetector, NotApplicableAt48kOrBelow)
{
    EXPECT_FALSE(analyse(Gen::brickwall(16000.0), 44100).applicable);
    EXPECT_FALSE(analyse(Gen::brickwall(16000.0), 48000).applicable);
}

TEST(HiResDetector, UpsampledFrom44k)
{
    const auto analysis = analyse(Gen::brickwall(21800.0), 96000);
    EXPECT_TRUE(analysis.applicable);
    EXPECT_NEAR(analysis.contentEdgeHz, 21800.0, 300.0);
    EXPECT_GT(analysis.edgeContrastDb, 20.0);
    EXPECT_EQ(analysis.sourceRate, 44100);
}

TEST(HiResDetector, UpsampledFrom48k)
{
    EXPECT_EQ(analyse(Gen::brickwall(23500.0), 192000).sourceRate, 48000);
}

TEST(HiResDetector, UpsampledFrom96kTo192k)
{
    EXPECT_EQ(analyse(Gen::brickwall(46000.0), 192000).sourceRate, 96000);
}

TEST(HiResDetector, GenuineHiResIsNotFlagged)
{
    const auto analysis = analyse(Gen::fullBand(), 96000);
    EXPECT_TRUE(analysis.applicable);
    EXPECT_GT(analysis.contentEdgeHz, 40000.0);
    EXPECT_FALSE(analysis.sourceRate.has_value());
}

TEST(HiResDetector, GentleFadeIsNotAWall)
{
    // Ultrasonic content fading at -30 dB/oct above 20 kHz: no wall.
    const auto analysis = analyse(Gen::rolloff(20000.0, 30.0), 96000);
    EXPECT_FALSE(analysis.sourceRate.has_value());
}

TEST(HiResDetector, ContentPastTheSourceNyquistIsNotUpsampled)
{
    // A 48 kHz source cannot hold anything above 24 kHz.
    for(const double wall : {28000.0, 30000.0}) {
        const auto analysis = analyse(Gen::brickwall(wall), 96000);
        EXPECT_FALSE(analysis.sourceRate.has_value()) << wall;
        EXPECT_TRUE(analysis.limited) << wall;
        EXPECT_NEAR(analysis.contentEdgeHz, wall, 300.0);
    }
    // Far enough up to be ordinary hi-res.
    const auto high = analyse(Gen::brickwall(40000.0), 96000);
    EXPECT_FALSE(high.sourceRate.has_value());
    EXPECT_FALSE(high.limited);
}

TEST(HiResDetector, UpsampledWithNoisyFloorOrSteepSlope)
{
    // A leaky floor above the wall is still not content crossing it.
    EXPECT_EQ(analyse(Gen::brickwallWithHiss(21800.0, -40.0), 96000).sourceRate, 44100);
    EXPECT_EQ(analyse(Gen::brickwallWithHiss(23500.0, -40.0), 96000).sourceRate, 48000);
    const auto steep = [](double hz) { return hz <= 23500.0 ? Gen::rolloff(12000.0, 30.0)(hz) : 0.0; };
    const auto analysis = analyse(steep, 96000);
    EXPECT_EQ(analysis.sourceRate, 48000);
    EXPECT_FALSE(analysis.limited);
}

TEST(HiResDetector, ResamplerLeakageIsNotContent)
{
    // A sloping 44.1 kHz source whose resampler leaks up to 1.10 times its Nyquist.
    const auto leaky = [](double hz) {
        if(hz > 24250.0) {
            return 0.0;
        }
        const double leakDb = hz > 22050.0 ? -12.0 * (hz - 22050.0) / 2200.0 : 0.0;
        return Gen::rolloff(12000.0, 36.0)(hz) * std::pow(10.0, leakDb / 20.0);
    };
    const auto analysis = analyse(leaky, 96000);
    EXPECT_EQ(analysis.sourceRate, 44100);
    EXPECT_FALSE(analysis.limited);
}

TEST(HiResDetector, FadeWithoutUltrasonicsIsLimited)
{
    const auto analysis = analyse(Gen::rolloff(12000.0, 80.0), 96000);
    EXPECT_FALSE(analysis.sourceRate.has_value());
    EXPECT_LT(analysis.contentEdgeHz, 24000.0);
    EXPECT_TRUE(analysis.limited);
    EXPECT_FALSE(analyse(Gen::fullBand(), 96000).limited);
}

TEST(HiResDetector, EmptySummary)
{
    SpectrumSummary summary;
    summary.sampleRate = 96000;
    const auto analysis = HiResDetector{DetectorParams{}}.analyse(summary);
    EXPECT_TRUE(analysis.applicable);
    EXPECT_FALSE(analysis.sourceRate.has_value());
    EXPECT_DOUBLE_EQ(analysis.contentEdgeHz, 0.0);
    EXPECT_FALSE(analysis.limited);
}

// ---- Bit depth ----

TEST(BitDepthAnalyzer, SilenceIsUnmeasurable)
{
    BitDepthAnalyzer analyzer;
    EXPECT_EQ(analyzer.effectiveBits(), 0);
    const std::vector<int32_t> zeros(100, 0);
    analyzer.addLeftAligned(zeros);
    EXPECT_EQ(analyzer.effectiveBits(), 0);
}

TEST(BitDepthAnalyzer, Genuine24Bit)
{
    BitDepthAnalyzer analyzer;
    analyzer.addLeftAligned(Gen::quantiseLeftAligned(Gen::shapedNoise(48000, 0.5, Gen::fullBand()), 24));
    EXPECT_EQ(analyzer.effectiveBits(), 24);
}

TEST(BitDepthAnalyzer, Padded16In24)
{
    BitDepthAnalyzer analyzer;
    analyzer.addLeftAligned(Gen::quantiseLeftAligned(Gen::shapedNoise(48000, 0.5, Gen::fullBand()), 16));
    EXPECT_EQ(analyzer.effectiveBits(), 16);
    EXPECT_TRUE((BitDepthAnalysis{.containerBits = 24, .effectiveBits = analyzer.effectiveBits()}.padded()));
}

TEST(BitDepthAnalyzer, S16Samples)
{
    BitDepthAnalyzer analyzer;
    const std::vector<int16_t> samples{1, -2, 300};
    analyzer.addS16(samples);
    EXPECT_EQ(analyzer.effectiveBits(), 16);

    BitDepthAnalyzer coarse;
    const std::vector<int16_t> eightBit{256, -512, 1024};
    coarse.addS16(eightBit);
    EXPECT_EQ(coarse.effectiveBits(), 8);
}

TEST(BitDepthAnalysis, PartlyUsedIsBetween16AndDeclared)
{
    EXPECT_TRUE((BitDepthAnalysis{.containerBits = 24, .effectiveBits = 20}.partlyUsed()));
    EXPECT_FALSE((BitDepthAnalysis{.containerBits = 24, .effectiveBits = 24}.partlyUsed()));
    EXPECT_FALSE((BitDepthAnalysis{.containerBits = 24, .effectiveBits = 16}.partlyUsed()));
    EXPECT_FALSE((BitDepthAnalysis{.containerBits = 0, .effectiveBits = 20}.partlyUsed()));
}

TEST(BitDepthAnalysis, PaddedRequiresDeepContainer)
{
    EXPECT_FALSE((BitDepthAnalysis{.containerBits = 16, .effectiveBits = 12}.padded()));
    EXPECT_FALSE((BitDepthAnalysis{.containerBits = 24, .effectiveBits = 0}.padded()));
    EXPECT_FALSE((BitDepthAnalysis{.containerBits = 24, .effectiveBits = 20}.padded()));
    EXPECT_TRUE((BitDepthAnalysis{.containerBits = 32, .effectiveBits = 16}.padded()));
}

} // namespace
} // namespace Fooyin::FakeBitrate
