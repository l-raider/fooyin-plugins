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

// Behaviour every tempo detector shares: robustness against bad input,
// cancellation and concurrent use.

#include "signalgen.h"

#include "detectors/tempodetector.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <exception>
#include <limits>
#include <stdexcept>
#include <ostream>
#include <string>
#include <thread>

namespace Fooyin::BpmAnalyzer {
//! Readable parameter values in CTest's test names.
void PrintTo(BpmAlgorithm algorithm, std::ostream* os);
} // namespace Fooyin::BpmAnalyzer

namespace Fooyin::BpmAnalyzer::TestSupport {
namespace {

struct Outcome
{
    std::optional<double> bpm;
    bool threw{false};
};

//! Feeds @p interleaved in uneven blocks, like a decoder, and finishes.
Outcome run(BpmAlgorithm algorithm, int sampleRate, int channels, std::span<const float> interleaved,
            const TempoDetector::CancelCheck& cancelled = {})
{
    Outcome outcome;
    try {
        auto detector = makeDetector(algorithm, sampleRate, channels);
        if(!detector) {
            ADD_FAILURE() << "no detector";
            return outcome;
        }
        // Uneven blocks of 1000-4999 frames.
        std::size_t pos{0};
        std::size_t block{1000};
        const auto frameSize = static_cast<std::size_t>(channels);
        while(pos < interleaved.size()) {
            const std::size_t count = std::min(interleaved.size() - pos, block * frameSize);
            detector->addSamples(interleaved.subspan(pos, count));
            pos += count;
            block = 1000 + (block * 7919) % 4000;
        }
        outcome.bpm = detector->finish(cancelled);
    }
    catch(const std::exception&) {
        outcome.threw = true;
    }
    return outcome;
}

class DetectorTest : public ::testing::TestWithParam<BpmAlgorithm>
{ };

std::string algorithmName(BpmAlgorithm algorithm)
{
    switch(algorithm) {
        case BpmAlgorithm::SoundTouch: return "SoundTouch";
        case BpmAlgorithm::QueenMary:  return "QueenMary";
        case BpmAlgorithm::BeatThis:   return "BeatThis";
    }
    return "Unknown";
}

std::string paramName(const ::testing::TestParamInfo<BpmAlgorithm>& info)
{
    return algorithmName(info.param);
}

TEST_P(DetectorTest, FindsTheTempoOfAClickTrack)
{
    const auto mono    = clicks(44100, 30.0, 120.0);
    const auto outcome = run(GetParam(), 44100, 1, mono);
    ASSERT_FALSE(outcome.threw);
    ASSERT_TRUE(outcome.bpm.has_value());
    EXPECT_NEAR(*outcome.bpm, 120.0, 2.0);
}

TEST_P(DetectorTest, SilenceHasNoTempo)
{
    const std::vector<float> silence(static_cast<std::size_t>(44100) * 20, 0.0F);
    const auto outcome = run(GetParam(), 44100, 1, silence);
    EXPECT_FALSE(outcome.bpm.has_value()) << *outcome.bpm;
}

TEST_P(DetectorTest, VeryShortInputHasNoTempo)
{
    for(const double seconds : {0.0, 0.001, 0.5, 0.99}) {
        const auto mono    = clicks(44100, seconds, 120.0);
        const auto outcome = run(GetParam(), 44100, 2, interleave(mono, 2));
        EXPECT_FALSE(outcome.bpm.has_value()) << seconds << " s gave " << outcome.bpm.value_or(0.0);
    }
}

TEST_P(DetectorTest, MultichannelMatchesMono)
{
    const auto mono       = clicks(44100, 30.0, 120.0);
    const auto monoResult = run(GetParam(), 44100, 1, mono);
    ASSERT_TRUE(monoResult.bpm.has_value());
    for(const int channels : {2, 6, 8}) {
        const auto outcome = run(GetParam(), 44100, channels, interleave(mono, channels));
        ASSERT_FALSE(outcome.threw) << channels;
        ASSERT_TRUE(outcome.bpm.has_value()) << channels;
        EXPECT_NEAR(*outcome.bpm, *monoResult.bpm, 1.0) << channels << " channels";
    }
}

TEST_P(DetectorTest, SampleRatesFrom8To192kHz)
{
    for(const int rate : {8000, 11025, 22050, 44100, 48000, 88200, 96000, 192000}) {
        const auto mono    = clicks(rate, 30.0, 120.0);
        const auto outcome = run(GetParam(), rate, 1, mono);
        ASSERT_FALSE(outcome.threw) << rate;
        ASSERT_TRUE(outcome.bpm.has_value()) << rate << " Hz";
        EXPECT_NEAR(*outcome.bpm, 120.0, 2.0) << rate << " Hz";
    }
}

TEST_P(DetectorTest, RejectsInvalidFormats)
{
    EXPECT_THROW((void)makeDetector(GetParam(), minimumSampleRate(GetParam()) - 1, 1), std::invalid_argument);
    EXPECT_THROW((void)makeDetector(GetParam(), 0, 1), std::invalid_argument);
    EXPECT_THROW((void)makeDetector(GetParam(), 44100, 0), std::invalid_argument);
    EXPECT_NE(makeDetector(GetParam(), minimumSampleRate(GetParam()), 1), nullptr);
}

TEST_P(DetectorTest, NonFiniteSamplesCountAsSilence)
{
    auto mono = clicks(44100, 30.0, 120.0);
    for(std::size_t i{0}; i < mono.size(); i += 997) {
        mono[i] = i % 3 == 0 ? std::numeric_limits<float>::quiet_NaN()
                : i % 3 == 1 ? std::numeric_limits<float>::infinity()
                             : -std::numeric_limits<float>::infinity();
    }
    const auto outcome = run(GetParam(), 44100, 1, mono);
    ASSERT_FALSE(outcome.threw);
    ASSERT_TRUE(outcome.bpm.has_value());
    EXPECT_TRUE(std::isfinite(*outcome.bpm));
    EXPECT_NEAR(*outcome.bpm, 120.0, 2.0);

    // All NaN: no tempo.
    const std::vector<float> nan(static_cast<std::size_t>(44100) * 10, std::numeric_limits<float>::quiet_NaN());
    EXPECT_FALSE(run(GetParam(), 44100, 1, nan).bpm.has_value());
}

TEST_P(DetectorTest, CancelledFinishReturnsPromptly)
{
    const auto mono = clicks(44100, 60.0, 120.0);
    std::atomic<int> polls{0};
    const auto start   = std::chrono::steady_clock::now();
    const auto outcome = run(GetParam(), 44100, 1, mono, [&polls] {
        ++polls;
        return true;
    });
    const auto elapsed = std::chrono::steady_clock::now() - start;
    EXPECT_FALSE(outcome.threw);
    EXPECT_FALSE(outcome.bpm.has_value());
    EXPECT_GT(polls.load(), 0);
    EXPECT_LT(elapsed, std::chrono::seconds{5});
}

TEST_P(DetectorTest, ConcurrentDetectorsAgreeWithASerialRun)
{
    const auto mono   = clicks(44100, 30.0, 128.0);
    const auto serial = run(GetParam(), 44100, 1, mono);
    ASSERT_TRUE(serial.bpm.has_value());

    std::vector<std::optional<double>> results(8);
    std::vector<std::thread> threads;
    for(std::size_t i{0}; i < results.size(); ++i) {
        threads.emplace_back([&, i] { results[i] = run(GetParam(), 44100, 1, mono).bpm; });
    }
    for(auto& thread : threads) {
        thread.join();
    }
    for(const auto& result : results) {
        ASSERT_TRUE(result.has_value());
        EXPECT_EQ(*result, *serial.bpm);
    }
}

INSTANTIATE_TEST_SUITE_P(All, DetectorTest, ::testing::Values(BpmAlgorithm::SoundTouch, BpmAlgorithm::QueenMary, BpmAlgorithm::BeatThis),
                         paramName);

TEST(MonoMix, AveragesWholeFramesAndZeroesNonFinite)
{
    std::vector<float> mono{9.0F};
    const std::vector<float> stereo{1.0F, 3.0F, std::numeric_limits<float>::quiet_NaN(), 4.0F, -2.0F};
    appendMonoMix(stereo, 2, mono);
    ASSERT_EQ(mono.size(), 3U); // the trailing half frame is dropped
    EXPECT_EQ(mono[0], 9.0F);
    EXPECT_EQ(mono[1], 2.0F);
    EXPECT_EQ(mono[2], 2.0F);

    mono.clear();
    appendMonoMix(std::vector<float>{std::numeric_limits<float>::infinity(), 0.5F}, 1, mono);
    EXPECT_EQ(mono, (std::vector<float>{0.0F, 0.5F}));
}

} // namespace
} // namespace Fooyin::BpmAnalyzer::TestSupport

namespace Fooyin::BpmAnalyzer {
void PrintTo(BpmAlgorithm algorithm, std::ostream* os)
{
    *os << TestSupport::algorithmName(algorithm);
}
} // namespace Fooyin::BpmAnalyzer
