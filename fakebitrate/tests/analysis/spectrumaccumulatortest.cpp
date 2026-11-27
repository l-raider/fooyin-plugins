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
#include "analysis/spectrumaccumulator.h"
#include "signalgen.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

namespace Fooyin::FakeBitrate {
namespace {

constexpr int Rate = 44100;

DetectorParams smallFft()
{
    DetectorParams params;
    params.fftSize        = 4096;
    params.segmentSeconds = 2.0;
    return params;
}

TEST(SpectrumAccumulator, FullScaleSineReadsZeroDb)
{
    const DetectorParams params = smallFft();
    SpectrumAccumulator acc{Rate, 1, params};
    ASSERT_TRUE(acc.isValid());

    // Bin-centred tone avoids scalloping loss.
    const double binHz = static_cast<double>(Rate) / params.fftSize;
    acc.addInterleaved(Gen::sine(Rate, 1.0, 100 * binHz));
    const auto summary = acc.finish();

    ASSERT_EQ(summary.meanPower.size(), static_cast<std::size_t>(params.fftSize / 2 + 1));
    const auto peak = std::ranges::max_element(summary.meanPower);
    EXPECT_EQ(std::distance(summary.meanPower.begin(), peak), 100);
    EXPECT_NEAR(powerToDb(*peak), 0.0, 0.1);
    EXPECT_DOUBLE_EQ(summary.binHz(), binHz);
}

TEST(SpectrumAccumulator, StereoAveragesChannelPower)
{
    const DetectorParams params = smallFft();
    SpectrumAccumulator acc{Rate, 2, params};
    const auto tone = Gen::sine(Rate, 1.0, 1000.0, 0.5);
    std::vector<float> stereo(tone.size() * 2, 0.0F);
    for(std::size_t i{0}; i < tone.size(); ++i) {
        stereo[2 * i] = tone[i];  // left only: -6 dB in one channel of two → -9 dB
    }
    acc.addInterleaved(stereo);
    const auto summary = acc.finish();
    EXPECT_NEAR(powerToDb(*std::ranges::max_element(summary.meanPower)), -9.0, 1.0);
    EXPECT_EQ(summary.framesSeen, tone.size());
}

TEST(SpectrumAccumulator, IdenticalChannelsMatchMono)
{
    const DetectorParams params = smallFft();
    const auto signal = Gen::shapedNoise(Rate, 3.0, Gen::fullBand(), 5);

    SpectrumAccumulator mono{Rate, 1, params};
    mono.addInterleaved(signal);
    const auto a = mono.finish();

    SpectrumAccumulator stereo{Rate, 2, params};
    stereo.addInterleaved(Gen::toStereo(signal));
    const auto b = stereo.finish();

    ASSERT_EQ(a.windowsUsed, b.windowsUsed);
    ASSERT_EQ(a.segments.size(), b.segments.size());
    for(std::size_t bin{0}; bin < a.meanPower.size(); ++bin) {
        EXPECT_DOUBLE_EQ(a.meanPower[bin], b.meanPower[bin]);
    }
    EXPECT_DOUBLE_EQ(a.segments[0].rmsDb, b.segments[0].rmsDb);
}

TEST(SpectrumAccumulator, AntiPhaseContentIsKept)
{
    // A mono mix-down cancels a band held in anti-phase, faking a lowpass.
    const DetectorParams params = smallFft();
    const double binHz = static_cast<double>(Rate) / params.fftSize;
    const auto tone    = Gen::sine(Rate, 1.0, 800 * binHz, 0.5);
    std::vector<float> stereo(tone.size() * 2);
    for(std::size_t i{0}; i < tone.size(); ++i) {
        stereo[2 * i]     = tone[i];
        stereo[2 * i + 1] = -tone[i];
    }
    SpectrumAccumulator acc{Rate, 2, params};
    acc.addInterleaved(stereo);
    const auto summary = acc.finish();
    EXPECT_EQ(summary.windowsUsed, summary.windowsTotal);  // not gated as silence
    EXPECT_NEAR(powerToDb(summary.meanPower[800]), -6.0, 0.1);
}

TEST(SpectrumAccumulator, ChunkingDoesNotChangeResult)
{
    const DetectorParams params = smallFft();
    const auto signal = Gen::shapedNoise(Rate, 3.0, Gen::fullBand());

    SpectrumAccumulator whole{Rate, 1, params};
    whole.addInterleaved(signal);
    const auto a = whole.finish();

    SpectrumAccumulator chunked{Rate, 1, params};
    for(std::size_t pos{0}; pos < signal.size(); pos += 777) {
        chunked.addInterleaved(std::span{signal}.subspan(pos, std::min<std::size_t>(777, signal.size() - pos)));
    }
    const auto b = chunked.finish();

    ASSERT_EQ(a.windowsUsed, b.windowsUsed);
    for(std::size_t bin{0}; bin < a.meanPower.size(); bin += 97) {
        EXPECT_NEAR(a.meanPower[bin], b.meanPower[bin], a.meanPower[bin] * 1e-6 + 1e-20);
    }
}

TEST(SpectrumAccumulator, QuietWindowsAreGated)
{
    const DetectorParams params = smallFft();
    SpectrumAccumulator acc{Rate, 1, params};
    acc.addInterleaved(std::vector<float>(Rate * 2, 0.0F));               // silence
    acc.addInterleaved(Gen::sine(Rate, 2.0, 440.0, 0.001));              // -60 dBFS, below the -50 gate
    const auto summary = acc.finish();
    EXPECT_GT(summary.windowsTotal, 0U);
    EXPECT_EQ(summary.windowsUsed, 0U);
    EXPECT_TRUE(summary.segments.empty());
}

TEST(SpectrumAccumulator, SegmentsCoverTheTrack)
{
    const DetectorParams params = smallFft();  // 2 s segments
    SpectrumAccumulator acc{Rate, 1, params};
    acc.addInterleaved(Gen::shapedNoise(Rate, 7.0, Gen::fullBand()));
    const auto summary = acc.finish();

    ASSERT_EQ(summary.segments.size(), 4U);  // 2 + 2 + 2 + 1 s
    EXPECT_DOUBLE_EQ(summary.segments[0].startSeconds, 0.0);
    EXPECT_DOUBLE_EQ(summary.segments[1].startSeconds, 2.0);
    EXPECT_NEAR(summary.secondsSeen(), 7.0, 1e-3);
    for(const auto& segment : summary.segments) {
        EXPECT_EQ(segment.cellsDb.size(), static_cast<std::size_t>(Rate / 2 / 250));
        EXPECT_GT(segment.rmsDb, -40.0);
    }
}

TEST(SpectrumAccumulator, DiscontinuityClosesSegmentAndResetsWindow)
{
    const DetectorParams params = smallFft();
    SpectrumAccumulator acc{Rate, 1, params};
    const auto signal = Gen::shapedNoise(Rate, 1.0, Gen::fullBand());
    acc.addInterleaved(signal);
    acc.markDiscontinuity();
    acc.markDiscontinuity();  // second call is a no-op
    acc.addInterleaved(signal);
    const auto summary = acc.finish();
    EXPECT_EQ(summary.segments.size(), 2U);
    EXPECT_DOUBLE_EQ(summary.segments[1].startSeconds, 1.0);
}

TEST(SpectrumAccumulator, ShortInputStillProducesOneWindow)
{
    const DetectorParams params = smallFft();
    SpectrumAccumulator acc{Rate, 1, params};
    acc.addInterleaved(Gen::sine(Rate, 0.05, 1000.0));  // 2205 < 4096 samples
    const auto summary = acc.finish();
    EXPECT_EQ(summary.windowsTotal, 1U);
    EXPECT_EQ(summary.windowsUsed, 1U);
}

TEST(SpectrumAccumulator, InvalidConfigurations)
{
    DetectorParams params = smallFft();
    SpectrumAccumulator noRate{0, 2, params};
    EXPECT_FALSE(noRate.isValid());
    noRate.addInterleaved(Gen::sine(Rate, 0.1, 1000.0));
    const auto summary = noRate.finish();
    EXPECT_EQ(summary.fftSize, 0);
    EXPECT_TRUE(summary.meanPower.empty());
    EXPECT_DOUBLE_EQ(summary.binHz(), 0.0);
    EXPECT_DOUBLE_EQ(summary.secondsSeen(), 0.0);

    params.fftSize = 3;  // not a valid pffft size
    SpectrumAccumulator badFft{Rate, 1, params};
    EXPECT_FALSE(badFft.isValid());
}

} // namespace
} // namespace Fooyin::FakeBitrate
