/*
 * Fooyin BPM Analyzer Plugin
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

// Beat This! input stage: the resampler against soxr and the log-mel
// spectrogram against torchaudio (reference data from make_reference.py).

#include "btfixture.h"
#include "synth.h"

#include "detectors/beatthis/frontend.h"
#include "detectors/beatthis/resampler.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <random>

namespace Fooyin::BpmAnalyzer::TestSupport {
namespace {

using namespace BeatThis;

std::vector<float> resampleAll(int inRate, std::span<const float> input, std::size_t block = 4096)
{
    Resampler resampler{inRate, SampleRate};
    std::vector<float> out;
    for(std::size_t pos{0}; pos < input.size(); pos += block) {
        resampler.process(input.subspan(pos, std::min(block, input.size() - pos)), out);
    }
    resampler.finish(out);
    return out;
}

std::vector<float> sine(int rate, double hz, double seconds, double amplitude = 0.5)
{
    std::vector<float> out(static_cast<std::size_t>(seconds * rate));
    for(std::size_t i{0}; i < out.size(); ++i) {
        out[i] = static_cast<float>(amplitude * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / rate));
    }
    return out;
}

//! RMS of @p x without the first and last @p skip samples.
double rms(const std::vector<float>& x, std::size_t skip)
{
    double sum{0.0};
    for(std::size_t i{skip}; i + skip < x.size(); ++i) {
        sum += static_cast<double>(x[i]) * x[i];
    }
    return std::sqrt(sum / static_cast<double>(x.size() - 2 * skip));
}

TEST(BeatThisSynth, MatchesThePythonGenerator)
{
    // Checksums printed by tools/beatthis/synth.py for the same arguments.
    struct Case
    {
        int rate;
        int64_t frames;
        int64_t bpm;
        uint32_t seed;
        int64_t sum;
        int64_t weighted;
        std::array<int16_t, 4> at1000;
    };
    for(const Case& c : {Case{22050, 66150, 12000, 1, -60276, -56909329, {1141, 1440, 1684, 1900}},
                         Case{48000, 48000, 12000, 1, -26450, 264186947, {9557, 9395, 9219, 9057}},
                         Case{44100, 100000, 9700, 7, 396304, 497739144, {-4708, -4879, -5047, -5218}}}) {
        const auto x = synthLoop(c.rate, c.frames, c.bpm, c.seed);
        int64_t sum{0};
        int64_t weighted{0};
        for(std::size_t i{0}; i < x.size(); ++i) {
            sum += x[i];
            weighted += static_cast<int64_t>(i % 251 + 1) * x[i];
        }
        EXPECT_EQ(sum, c.sum) << c.rate;
        EXPECT_EQ(weighted, c.weighted) << c.rate;
        EXPECT_TRUE(std::ranges::equal(std::span{x}.subspan(1000, 4), c.at1000)) << c.rate;
    }
}

// ---- Resampler ----

TEST(BeatThisResampler, OutputLengthRoundsLikeSoxr)
{
    // floor(n·22050/in + 1/2), checked against soxr.resample for these.
    EXPECT_EQ(Resampler(44100, SampleRate).outputLength(1), 1);
    EXPECT_EQ(Resampler(44100, SampleRate).outputLength(1001), 501);
    EXPECT_EQ(Resampler(44100, SampleRate).outputLength(48001), 24001);
    EXPECT_EQ(Resampler(48000, SampleRate).outputLength(48000), 22050);
    EXPECT_EQ(Resampler(8000, SampleRate).outputLength(3), 8);
    EXPECT_EQ(Resampler(44099, SampleRate).outputLength(99999), 50001);

    for(const int rate : {8000, 11025, 22050, 32000, 44100, 48000, 88200, 96000, 192000, 44099}) {
        for(const std::size_t n : {std::size_t{0}, std::size_t{1}, std::size_t{2}, std::size_t{777}, std::size_t{20000}}) {
            const std::vector<float> input(n, 0.25F);
            Resampler resampler{rate, SampleRate};
            EXPECT_EQ(resampleAll(rate, input).size(), static_cast<std::size_t>(resampler.outputLength(static_cast<int64_t>(n))))
                << rate << " Hz, " << n << " samples";
        }
    }
}

TEST(BeatThisResampler, EqualRatesPassThrough)
{
    const auto x = synthLoopFloat(SampleRate, 5000, 12000);
    EXPECT_EQ(resampleAll(SampleRate, x, 333), x);
}

TEST(BeatThisResampler, BlockSizeDoesNotChangeTheOutput)
{
    const auto x   = synthLoopFloat(48000, 30000, 12000);
    const auto one = resampleAll(48000, x, x.size());
    ASSERT_EQ(one.size(), 13781U);
    for(const std::size_t block : {std::size_t{1}, std::size_t{7}, std::size_t{1000}, std::size_t{4096}}) {
        EXPECT_EQ(resampleAll(48000, x, block), one) << block;
    }
}

TEST(BeatThisResampler, MatchesSoxrOnTheLoop)
{
    const auto reference = readRefTensor("resample48k.bt");
    ASSERT_TRUE(reference);
    const auto ours = resampleAll(48000, synthLoopFloat(48000, 48000, 12000));
    ASSERT_EQ(ours.size(), reference->values.size());
    // The loop starts with a step (-0.65), whose ringing depends on the exact
    // kernel shape; compare after the first and before the last 10 ms.
    double signal{0.0};
    double error{0.0};
    for(std::size_t i{220}; i + 220 < ours.size(); ++i) {
        signal += static_cast<double>(reference->values[i]) * reference->values[i];
        const double d = static_cast<double>(ours[i]) - reference->values[i];
        error += d * d;
    }
    // Both are linear-phase with the same delay, so this is mostly the
    // difference between the transition bands (the loop's hi-hats reach Nyquist).
    EXPECT_GT(10.0 * std::log10(signal / error), 60.0);

    // What the model sees: the log-mel spectrogram. The first two frames see
    // the step's ringing; the top bands span the transition band (10-11 kHz),
    // where the two filters differ most.
    const auto melOurs = logMelSpectrogram(ours);
    const auto melRef  = logMelSpectrogram(reference->values);
    ASSERT_EQ(melOurs.size(), melRef.size());
    ASSERT_FALSE(melOurs.empty());
    const std::size_t frames = melOurs.size() / MelBands;
    float worstBelow{0.0F};
    float worstAll{0.0F};
    for(std::size_t f{2}; f + 1 < frames; ++f) {
        for(std::size_t m{0}; m < MelBands; ++m) {
            const float d = std::abs(melOurs[f * MelBands + m] - melRef[f * MelBands + m]);
            worstAll      = std::max(worstAll, d);
            if(m < 124) {
                worstBelow = std::max(worstBelow, d);
            }
        }
    }
    EXPECT_LT(worstBelow, 0.002F); // measured 6e-4
    EXPECT_LT(worstAll, 0.05F);    // measured 0.025
}

TEST(BeatThisResampler, PassbandIsFlatAndAligned)
{
    for(const int rate : {8000, 16000, 44100, 48000, 96000, 192000}) {
        const double nyquist = std::min(rate, SampleRate) / 2.0;
        for(const double hz : {100.0, 1000.0, 0.85 * nyquist}) {
            const auto out = resampleAll(rate, sine(rate, hz, 1.0));
            // A sine resampled without delay is the same sine at the output rate.
            const auto expected = sine(SampleRate, hz, 1.0);
            ASSERT_GE(out.size(), expected.size() - 1);
            const std::size_t skip = 400; // edge transients
            double worst{0.0};
            for(std::size_t i{skip}; i + skip < expected.size(); ++i) {
                worst = std::max(worst, std::abs(static_cast<double>(out[i]) - expected[i]));
            }
            EXPECT_LT(worst, 0.5 * 0.002) << rate << " Hz input, " << hz << " Hz tone"; // within 0.02 dB and aligned
        }
    }
}

TEST(BeatThisResampler, RejectsWhatWouldAlias)
{
    for(const int rate : {44100, 48000, 96000, 192000}) {
        for(const double hz : {11300.0, 13000.0, 20000.0}) {
            const auto out = resampleAll(rate, sine(rate, hz, 1.0));
            ASSERT_EQ(out.size(), static_cast<std::size_t>(SampleRate));
            EXPECT_LT(20.0 * std::log10(rms(out, 400) / (0.5 / std::sqrt(2.0)) + 1e-20), -90.0)
                << rate << " Hz input, " << hz << " Hz tone";
        }
    }
}

// ---- Log-mel spectrogram ----

TEST(BeatThisFrontend, FrameCountsMatchACentredStft)
{
    EXPECT_EQ(frameCount(0), 0U);
    EXPECT_EQ(frameCount(512), 0U); // reflect padding needs more than n_fft/2 samples
    EXPECT_EQ(frameCount(513), 2U);
    EXPECT_EQ(frameCount(22050), 51U);
    EXPECT_EQ(frameCount(66150), 151U);
    EXPECT_TRUE(logMelSpectrogram(std::vector<float>(512, 0.1F)).empty());
    EXPECT_EQ(logMelSpectrogram(std::vector<float>(513, 0.1F)).size(), 2U * MelBands);
}

TEST(BeatThisFrontend, SilenceIsZero)
{
    const auto mel = logMelSpectrogram(std::vector<float>(22050, 0.0F));
    ASSERT_EQ(mel.size(), 51U * MelBands);
    EXPECT_TRUE(std::ranges::all_of(mel, [](float v) { return v == 0.0F; }));
}

TEST(BeatThisFrontend, MatchesTorchaudio)
{
    const auto reference = readRefTensor("frontend_synth120.bt");
    ASSERT_TRUE(reference);
    ASSERT_EQ(reference->dims, (std::vector<std::size_t>{151, MelBands}));
    const auto mel = logMelSpectrogram(synthLoopFloat(SampleRate, 3 * SampleRate, 12000));
    ASSERT_EQ(mel.size(), reference->values.size());
    float worst{0.0F};
    std::size_t at{0};
    for(std::size_t i{0}; i < mel.size(); ++i) {
        const float d = std::abs(mel[i] - reference->values[i]);
        if(d > worst) {
            worst = d;
            at    = i;
        }
    }
    EXPECT_LT(worst, 1e-4F) << "frame " << at / MelBands << " band " << at % MelBands;
}

TEST(BeatThisFrontend, AToneLightsItsMelBand)
{
    // 1 kHz is band 37 of 128 (torchaudio's filter bank) on the Slaney scale from 30 Hz to 11 kHz.
    const auto mel = logMelSpectrogram(sine(SampleRate, 1000.0, 1.0));
    ASSERT_EQ(mel.size(), 51U * MelBands);
    const std::span<const float> frame{mel.data() + 25 * MelBands, MelBands};
    EXPECT_EQ(std::ranges::max_element(frame) - frame.begin(), 37);
}

} // namespace
} // namespace Fooyin::BpmAnalyzer::TestSupport
