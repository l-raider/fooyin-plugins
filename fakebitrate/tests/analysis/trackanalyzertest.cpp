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

#include "analysis/trackanalyzer.h"
#include "signalgen.h"

#include <gtest/gtest.h>

namespace Fooyin::FakeBitrate {
namespace {

constexpr int Rate = 44100;

StreamInfo cdStream()
{
    return {.sampleRate = Rate, .channels = 2, .containerBits = 16, .lossless = true};
}

AnalysisResult analyse(const std::vector<float>& mono, const StreamInfo& stream = cdStream(), int quantiseBits = 16)
{
    TrackAnalyzer analyzer{stream, AnalysisOptions{}};
    EXPECT_TRUE(analyzer.isValid());
    const auto stereo = Gen::toStereo(mono);
    // Feed in chunks like a decoder would, with the integer view for bit depth.
    for(std::size_t pos{0}; pos < stereo.size(); pos += 8192) {
        const std::vector<float> chunk{stereo.begin() + static_cast<std::ptrdiff_t>(pos),
                                       stereo.begin() + static_cast<std::ptrdiff_t>(std::min(pos + 8192, stereo.size()))};
        analyzer.addFloat(chunk);
        if(quantiseBits > 0) {
            analyzer.addLeftAligned(Gen::quantiseLeftAligned(chunk, quantiseBits));
        }
    }
    return analyzer.finish();
}

TEST(TrackAnalyzer, BrickwallTranscodeEndToEnd)
{
    const auto result = analyse(Gen::shapedNoise(Rate, 40.0, Gen::brickwall(16620.0), 31));
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
    ASSERT_TRUE(result.cutoffHz.has_value());
    EXPECT_NEAR(*result.cutoffHz, 16620.0, 150.0);
    EXPECT_NE(result.sourceEstimate.find("MP3 128k"), std::string::npos);
    EXPECT_EQ(result.effectiveBits, 16);
    EXPECT_NEAR(result.analysedSeconds, 40.0, 0.01);
    EXPECT_EQ(result.spectrumCellsDb.size(), static_cast<std::size_t>(Rate / 2 / 250));
    EXPECT_DOUBLE_EQ(result.cellHz, 250.0);
}

TEST(TrackAnalyzer, CodecGridIsReadOnLosslessInput)
{
    const auto noise = Gen::shapedNoise(Rate, 12.0, Gen::fullBand(), 4);
    const auto result = analyse(noise);
    ASSERT_TRUE(result.gridRatio.has_value());
    EXPECT_LT(*result.gridRatio, 1.6);
    EXPECT_FALSE(result.gridFamily.has_value());
    EXPECT_TRUE(result.hasReason(ReasonKind::NoCodecGrid));

    const auto stereo = Gen::toStereo(noise);
    const auto run    = [&stereo](const StreamInfo& stream, const AnalysisOptions& options, uint64_t expected) {
        TrackAnalyzer analyzer{stream, options};
        if(expected > 0) {
            analyzer.setExpectedFrames(expected);
        }
        analyzer.addFloat(stereo);
        return analyzer.finish();
    };

    // Disabled, lossy input, or an excerpt that would start past the end: no reading.
    AnalysisOptions noGrid;
    noGrid.checkCodecGrid = false;
    EXPECT_FALSE(run(cdStream(), noGrid, 0).gridRatio.has_value());
    StreamInfo lossy  = cdStream();
    lossy.lossless    = false;
    lossy.lossyFamily = CodecFamily::Mp3;
    EXPECT_FALSE(run(lossy, AnalysisOptions{}, 1000000).gridRatio.has_value());
    EXPECT_FALSE(run(cdStream(), AnalysisOptions{}, 100ULL * Rate).gridRatio.has_value());
    // Centred on a 14 s track: the excerpt is the whole 12 s minus the first second.
    EXPECT_TRUE(run(cdStream(), AnalysisOptions{}, 14ULL * Rate).gridRatio.has_value());
    // Shorter than the excerpt: it starts at the beginning.
    EXPECT_TRUE(run(cdStream(), AnalysisOptions{}, 10ULL * Rate).gridRatio.has_value());
}

TEST(TrackAnalyzer, FullBandIsGenuine)
{
    const auto result = analyse(Gen::shapedNoise(Rate, 30.0, Gen::fullBand(), 32));
    EXPECT_EQ(result.verdict, LosslessVerdict::Genuine);
    EXPECT_FALSE(result.cutoffHz.has_value());
    EXPECT_GT(result.confidence, 80);
}

TEST(TrackAnalyzer, MasteringRolloffIsNotATranscode)
{
    const auto result = analyse(Gen::shapedNoise(Rate, 30.0, Gen::rolloff(14000.0, 30.0), 33));
    EXPECT_NE(result.verdict, LosslessVerdict::LikelyTranscode);
}

TEST(TrackAnalyzer, ShortClipIsInconclusive)
{
    const auto result = analyse(Gen::shapedNoise(Rate, 3.0, Gen::brickwall(16000.0), 34));
    EXPECT_EQ(result.verdict, LosslessVerdict::Inconclusive);
    EXPECT_TRUE(result.hasReason(ReasonKind::TooShort));
}

TEST(TrackAnalyzer, SilenceIsInconclusive)
{
    const auto result = analyse(std::vector<float>(Rate * 15, 0.0F));
    EXPECT_EQ(result.verdict, LosslessVerdict::Inconclusive);
    EXPECT_TRUE(result.hasReason(ReasonKind::TooQuiet));
    EXPECT_TRUE(result.spectrumCellsDb.empty());
    EXPECT_EQ(result.effectiveBits, 0);
}

TEST(TrackAnalyzer, UpsampledHiRes)
{
    const StreamInfo stream{.sampleRate = 96000, .channels = 2, .containerBits = 24, .lossless = true};
    const auto result = analyse(Gen::shapedNoise(96000, 15.0, Gen::brickwall(21800.0), 35), stream, 16);
    EXPECT_EQ(result.verdict, LosslessVerdict::Genuine);  // full CD band
    EXPECT_EQ(result.hires, HiResVerdict::UpsampledAndPadded);
    EXPECT_EQ(result.upsampledFrom, 44100);
    EXPECT_GT(result.contentEdgeContrastDb, 20.0);
}

TEST(TrackAnalyzer, DiscontinuitiesSplitSegments)
{
    TrackAnalyzer analyzer{cdStream(), AnalysisOptions{}};
    const auto chunk = Gen::toStereo(Gen::shapedNoise(Rate, 5.0, Gen::brickwall(16620.0), 36));
    for(int i{0}; i < 4; ++i) {
        analyzer.addFloat(chunk);
        analyzer.markDiscontinuity();
    }
    const auto result = analyzer.finish();
    EXPECT_EQ(result.verdict, LosslessVerdict::LikelyTranscode);
    EXPECT_TRUE(result.hasReason(ReasonKind::ConsistentSegments));
}

TEST(TrackAnalyzer, S16Input)
{
    TrackAnalyzer analyzer{cdStream(), AnalysisOptions{}};
    const std::vector<int16_t> samples{100, -200, 300, -400};
    analyzer.addS16(samples);
    EXPECT_EQ(analyzer.finish().effectiveBits, 14);
}

TEST(TrackAnalyzer, InvalidStream)
{
    TrackAnalyzer analyzer{StreamInfo{}, AnalysisOptions{}};
    EXPECT_FALSE(analyzer.isValid());
    analyzer.addFloat(std::vector<float>(1000, 0.5F));
    const auto result = analyzer.finish();
    EXPECT_EQ(result.verdict, LosslessVerdict::Inconclusive);
}

} // namespace
} // namespace Fooyin::FakeBitrate
