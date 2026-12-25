/*
 * Fooyin Key Analyzer Plugin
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

#include "detectors/keydetector.h"
#include "detectors/keyfinderdetector.h"
#include "detectors/queenmarykeydetector.h"
#include "signalgen.h"

#include <gtest/gtest.h>

#include <limits>
#include <stdexcept>
#include <thread>
#include <tuple>

namespace Fooyin::KeyAnalyzer {

void PrintTo(KeyAlgorithm algorithm, std::ostream* os)
{
    *os << (algorithm == KeyAlgorithm::KeyFinder ? "KeyFinder" : "QueenMary");
}

namespace {

using namespace TestSupport;

constexpr MusicalKey CMajor{0, true};
constexpr MusicalKey AMinor{9, false};

std::optional<MusicalKey> detect(KeyAlgorithm algorithm, const std::vector<float>& interleaved, int sampleRate,
                                 int channels = 1, std::size_t bufferFrames = 16384)
{
    const auto detector = makeDetector(algorithm, sampleRate, channels);
    const std::span<const float> samples{interleaved};
    const std::size_t step = bufferFrames * static_cast<std::size_t>(channels);
    for(std::size_t pos{0}; pos < samples.size(); pos += step) {
        detector->addSamples(samples.subspan(pos, std::min(step, samples.size() - pos)));
    }
    return detector->finish();
}

std::string name(const std::optional<MusicalKey>& key)
{
    return key ? keyText(*key, KeyNotation::Traditional).toStdString() : "none";
}

//! Keys of the 24 cadences the detector gets right at @p sampleRate.
int correctKeys(KeyAlgorithm algorithm, int sampleRate)
{
    int correct{0};
    for(int i{0}; i < 24; ++i) {
        const MusicalKey key{i % 12, i < 12};
        const auto found = detect(algorithm, cadence(key, sampleRate, 16.0), sampleRate);
        if(found == key) {
            ++correct;
        }
        else {
            std::cout << name(key) << " detected as " << name(found) << " at " << sampleRate << " Hz\n";
        }
    }
    return correct;
}

class KeyDetectorTest : public ::testing::TestWithParam<KeyAlgorithm>
{ };

// One test per rate, so that CTest can run them side by side.
TEST_P(KeyDetectorTest, FindsAllKeysAt44100Hz)
{
    EXPECT_EQ(correctKeys(GetParam(), 44100), 24);
}

TEST_P(KeyDetectorTest, FindsAllKeysAt48000Hz)
{
    EXPECT_EQ(correctKeys(GetParam(), 48000), 24);
}

TEST_P(KeyDetectorTest, FindsAllKeysAt96000Hz)
{
    EXPECT_EQ(correctKeys(GetParam(), 96000), 24);
}

TEST_P(KeyDetectorTest, WorksFromItsMinimumSampleRate)
{
    const int minimum = minimumSampleRate(GetParam());
    // Queen Mary misses one key at 22.05 kHz.
    EXPECT_GE(correctKeys(GetParam(), minimum), 23);
    EXPECT_THROW(std::ignore = makeDetector(GetParam(), minimum - 1, 1), std::invalid_argument);
    EXPECT_THROW(std::ignore = makeDetector(GetParam(), 0, 1), std::invalid_argument);
}

TEST_P(KeyDetectorTest, MixesChannelsDown)
{
    const auto mono = cadence(AMinor, 44100, 12.0);
    for(const int channels : {1, 2, 6, 8}) {
        EXPECT_EQ(detect(GetParam(), interleave(mono, channels), 44100, channels), AMinor) << channels;
    }
    EXPECT_THROW(std::ignore = makeDetector(GetParam(), 44100, 0), std::invalid_argument);
}

TEST_P(KeyDetectorTest, BufferSizesDoNotChangeTheKey)
{
    // Not a multiple of any block size, so there is always a partial last block.
    const auto samples = interleave(cadence(MusicalKey{6, false}, 44100, 23.4567), 2);
    for(const std::size_t frames : {1009UZ, 4096UZ, 32768UZ, 441000UZ, 5000000UZ}) {
        EXPECT_EQ(name(detect(GetParam(), samples, 44100, 2, frames)), "F#m") << frames;
    }
}

TEST_P(KeyDetectorTest, SilenceHasNoKey)
{
    EXPECT_FALSE(detect(GetParam(), {}, 44100));
    EXPECT_FALSE(detect(GetParam(), silence(44100, 20.0), 44100));
    EXPECT_FALSE(detect(GetParam(), noise(44100, 20.0, -100.0), 44100));
    EXPECT_FALSE(detect(GetParam(), noise(44100, 20.0, -73.0), 44100));
}

TEST_P(KeyDetectorTest, QuietMusicHasAKey)
{
    auto quiet = cadence(AMinor, 44100, 16.0);
    for(float& sample : quiet) {
        sample *= 0.01F; // about -55 dBFS
    }
    EXPECT_EQ(detect(GetParam(), quiet, 44100), AMinor);
}

TEST_P(KeyDetectorTest, NeedsOneAudibleSecond)
{
    for(const int sampleRate : {22050, 44100, 48000, 96000}) {
        const auto second = cadence(CMajor, sampleRate, 1.0);
        EXPECT_TRUE(detect(GetParam(), second, sampleRate)) << sampleRate;
        EXPECT_FALSE(detect(GetParam(), {second.begin(), second.end() - 1}, sampleRate)) << sampleRate;
        EXPECT_FALSE(detect(GetParam(), joined(silence(sampleRate, 14.0), cadence(CMajor, sampleRate, 0.25)), sampleRate))
            << sampleRate;
    }
}

TEST_P(KeyDetectorTest, LongSilenceDoesNotChangeTheKey)
{
    const auto music = cadence(AMinor, 44100, 18.0);
    EXPECT_EQ(name(detect(GetParam(), joined(silence(44100, 20.0), music), 44100)), "Am");
    EXPECT_EQ(name(detect(GetParam(), joined(music, silence(44100, 60.0)), 44100)), "Am");
}

TEST_P(KeyDetectorTest, NonFiniteSamplesCountAsSilence)
{
    auto samples = cadence(AMinor, 44100, 16.0);
    for(std::size_t i{0}; i < samples.size(); i += 1009) {
        samples[i] = i % 2 ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity();
    }
    EXPECT_EQ(detect(GetParam(), samples, 44100), AMinor);
}

TEST_P(KeyDetectorTest, IgnoresAnIncompleteFrame)
{
    auto samples = interleave(cadence(AMinor, 44100, 12.0), 2);
    samples.push_back(1.0F);
    EXPECT_EQ(detect(GetParam(), samples, 44100, 2, 1000000), AMinor);
}

TEST_P(KeyDetectorTest, CancellingGivesNoKey)
{
    const auto detector = makeDetector(GetParam(), 44100, 1);
    detector->addSamples(cadence(AMinor, 44100, 12.0));
    EXPECT_FALSE(detector->finish([] { return true; }));
}

TEST_P(KeyDetectorTest, ParallelRunsMatchSerialOnes)
{
    constexpr int Tracks  = 24;
    constexpr int Threads = 8;

    std::vector<std::vector<float>> tracks;
    std::vector<std::optional<MusicalKey>> serial;
    for(int i{0}; i < Tracks; ++i) {
        // Different lengths and rates, so that the FFT plans differ too.
        const int sampleRate = i % 2 ? 44100 : 48000;
        tracks.push_back(cadence(MusicalKey{i % 12, i < 12}, sampleRate, 5.0 + 0.37 * i));
        serial.push_back(detect(GetParam(), tracks.back(), sampleRate));
    }

    std::vector<std::optional<MusicalKey>> parallel(Tracks);
    {
        std::vector<std::jthread> threads;
        for(int t{0}; t < Threads; ++t) {
            threads.emplace_back([&, t] {
                for(int i{t}; i < Tracks; i += Threads) {
                    const auto track = static_cast<std::size_t>(i);
                    parallel[track]  = detect(GetParam(), tracks[track], i % 2 ? 44100 : 48000);
                }
            });
        }
    }
    EXPECT_EQ(parallel, serial);
}

INSTANTIATE_TEST_SUITE_P(All, KeyDetectorTest, ::testing::Values(KeyAlgorithm::KeyFinder, KeyAlgorithm::QueenMary),
                         [](const ::testing::TestParamInfo<KeyAlgorithm>& info) {
                             return ::testing::PrintToString(info.param);
                         });

TEST(AudibleTime, CountsBlocksAboveTheThreshold)
{
    const std::vector<double> loud(1000, 0.1);
    const std::vector<double> quiet(1000, 0.0001); // -80 dBFS
    EXPECT_TRUE(isAudible(loud));
    EXPECT_FALSE(isAudible(quiet));
    EXPECT_FALSE(isAudible({}));

    AudibleTime time{1000}; // blocks of 700 samples
    time.add(quiet);
    time.add(std::span{quiet}.first(400));
    time.add(std::span{loud}.first(700));
    EXPECT_FALSE(time.isEnough());
    time.add(std::span{loud}.first(300));
    EXPECT_FALSE(time.isEnough()) << "the last block is still open";
    time.finish();
    EXPECT_TRUE(time.isEnough());
}

TEST(MonoMix, AveragesWholeFrames)
{
    std::vector<double> mono{5.0};
    const std::vector<float> samples{1.0F, 0.0F, 0.5F, std::numeric_limits<float>::quiet_NaN(), 1.0F};
    appendMonoMix(samples, 2, mono);
    EXPECT_EQ(mono, (std::vector<double>{5.0, 0.5, 0.25}));
    appendMonoMix(samples, 0, mono);
    EXPECT_EQ(mono.size(), 3U);
}

} // namespace
} // namespace Fooyin::KeyAnalyzer
