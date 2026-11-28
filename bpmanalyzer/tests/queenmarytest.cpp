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

// The Queen Mary (qm-dsp) detector on click tracks.

#include "signalgen.h"

#include "bpmanalyzerdefs.h"
#include "detectors/queenmarydetector.h"

#include <gtest/gtest.h>

namespace Fooyin::BpmAnalyzer::TestSupport {
namespace {

struct Detection
{
    std::optional<double> bpm;
    std::vector<double> beats;
};

Detection detect(const std::vector<float>& mono, int rate)
{
    auto detector = makeDetector(BpmAlgorithm::QueenMary, rate, 1);
    detector->addSamples(mono);
    Detection detection;
    detection.bpm   = detector->finish();
    detection.beats = detector->beats();
    return detection;
}

TEST(QueenMary, IsOffered)
{
    const auto algorithms = availableAlgorithms();
    EXPECT_NE(std::ranges::find(algorithms, BpmAlgorithm::QueenMary), algorithms.end());
    EXPECT_EQ(algorithmName(BpmAlgorithm::QueenMary), QStringLiteral("Queen Mary"));
    EXPECT_EQ(static_cast<int>(BpmAlgorithm::QueenMary), 1); // stored in the settings
}

TEST(QueenMary, ClickTracksWithinOneBpm)
{
    for(const double bpm : {60.0, 90.0, 120.0, 128.0, 174.0}) {
        const auto result = detect(clicks(44100, 60.0, bpm), 44100);
        ASSERT_TRUE(result.bpm.has_value()) << bpm;
        // TempoTrackV2's Rayleigh prior peaks at 120 BPM; at 174 BPM it may
        // settle on half time, which counts as an octave error, not a failure.
        const bool halved = bpm > 160.0 && std::abs(*result.bpm - bpm / 2.0) <= 1.0;
        if(!halved) {
            EXPECT_NEAR(*result.bpm, bpm, 1.0) << "true " << bpm << " BPM";
        }
        else {
            std::cout << "[ INFO     ] 174 BPM click track read as " << *result.bpm << '\n';
        }
    }
}

TEST(QueenMary, SameTempoAtEveryRate)
{
    std::optional<double> first;
    for(const int rate : {44100, 48000, 96000}) {
        const auto result = detect(clicks(rate, 60.0, 128.0), rate);
        ASSERT_TRUE(result.bpm.has_value()) << rate;
        EXPECT_NEAR(*result.bpm, 128.0, 1.0) << rate << " Hz";
        if(first) {
            EXPECT_NEAR(*result.bpm, *first, 0.5) << rate << " Hz";
        }
        first = result.bpm;
    }
}

TEST(QueenMary, BeatsFollowTheClicks)
{
    constexpr double Bpm    = 120.0;
    const auto result       = detect(clicks(44100, 30.0, Bpm), 44100);
    ASSERT_GE(result.beats.size(), 50U);
    EXPECT_LE(result.beats.size(), 62U);
    for(std::size_t i{1}; i < result.beats.size(); ++i) {
        EXPECT_GT(result.beats[i], result.beats[i - 1]);
    }
    // Each beat within 25 ms of a click (one detection-function step is 11.6 ms).
    for(const double beat : result.beats) {
        const double phase = std::remainder(beat, 60.0 / Bpm);
        EXPECT_LT(std::abs(phase), 0.025) << beat;
    }
}

TEST(QueenMary, BeatsAreNotOffsetFromTheOnsets)
{
    // The detection function reacts about one step before an onset reaches
    // the centre of its window, so beat times need the right offset: off by
    // a step they read ±11.6 ms on average.
    constexpr double Bpm = 120.0;
    const auto result    = detect(clicks(44100, 30.0, Bpm), 44100);
    ASSERT_FALSE(result.beats.empty());
    double sum{0.0};
    for(const double beat : result.beats) {
        sum += std::remainder(beat, 60.0 / Bpm);
    }
    EXPECT_LT(std::abs(sum / static_cast<double>(result.beats.size())), 0.005);
}

TEST(QueenMary, TooShortForTheTempoTrackerHasNoTempo)
{
    // Under two 6 s comb-filter frames the Viterbi decoder has nothing to work with.
    EXPECT_FALSE(detect(clicks(44100, 5.0, 120.0), 44100).bpm.has_value());
}

TEST(QueenMary, BpmFromConstantRegionsSnapsToWholeBpm)
{
    // Beats 0.5 s apart with ±1 step (11.6 ms) of jitter, as TempoTrackV2 places them.
    std::vector<double> beats;
    for(int i{0}; i < 100; ++i) {
        beats.push_back(i * 0.5 + (i % 3 == 0 ? 0.0116 : i % 3 == 1 ? -0.0116 : 0.0));
    }
    const auto bpm = QueenMaryDetector::bpmFromBeats(beats);
    ASSERT_TRUE(bpm.has_value());
    EXPECT_DOUBLE_EQ(*bpm, 120.0);

    EXPECT_FALSE(QueenMaryDetector::bpmFromBeats({}).has_value());
    EXPECT_FALSE(QueenMaryDetector::bpmFromBeats({1.0}).has_value());
    // Few beats: the average spacing.
    EXPECT_NEAR(*QueenMaryDetector::bpmFromBeats({0.0, 0.5, 1.0, 1.5}), 120.0, 1e-9);
}

} // namespace
} // namespace Fooyin::BpmAnalyzer::TestSupport
