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

TEST(HiResDetector, EmptySummary)
{
    SpectrumSummary summary;
    summary.sampleRate = 96000;
    const auto analysis = HiResDetector{DetectorParams{}}.analyse(summary);
    EXPECT_TRUE(analysis.applicable);
    EXPECT_FALSE(analysis.sourceRate.has_value());
    EXPECT_DOUBLE_EQ(analysis.contentEdgeHz, 0.0);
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

TEST(BitDepthAnalysis, PaddedRequiresDeepContainer)
{
    EXPECT_FALSE((BitDepthAnalysis{.containerBits = 16, .effectiveBits = 12}.padded()));
    EXPECT_FALSE((BitDepthAnalysis{.containerBits = 24, .effectiveBits = 0}.padded()));
    EXPECT_FALSE((BitDepthAnalysis{.containerBits = 24, .effectiveBits = 20}.padded()));
    EXPECT_TRUE((BitDepthAnalysis{.containerBits = 32, .effectiveBits = 16}.padded()));
}

} // namespace
} // namespace Fooyin::FakeBitrate
