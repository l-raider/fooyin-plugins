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

// Beat This! end to end: postprocessor, tempo, and the detector against the
// official package's beats (reference data from make_reference.py).

#include "btfixture.h"
#include "signalgen.h"
#include "synth.h"

#include "bpmanalyzerdefs.h"
#include "detectors/beatthis/frontend.h"
#include "detectors/beatthis/model.h"
#include "detectors/beatthis/postprocessor.h"
#include "detectors/beatthisdetector.h"

#include <gtest/gtest.h>

#include <iostream>

namespace Fooyin::BpmAnalyzer::TestSupport {
namespace {

using namespace BeatThis;

struct E2eCase
{
    const char* name;
    int64_t bpm;
    int64_t samples;
};

constexpr E2eCase E2eCases[]{{"synth120_40s", 12000, 40 * 22050},
                             {"synth97_35s", 9700, 35 * 22050},
                             {"synth128_10s", 12800, 10 * 22050},
                             {"synth140_1490", 14000, 1489 * 441}};

std::vector<double> asDoubles(const RefTensor& tensor)
{
    return {tensor.values.begin(), tensor.values.end()};
}

void expectSameTimes(const std::vector<double>& actual, const std::vector<double>& expected, const char* what)
{
    ASSERT_EQ(actual.size(), expected.size()) << what;
    for(std::size_t i{0}; i < actual.size(); ++i) {
        EXPECT_NEAR(actual[i], expected[i], 1e-5) << what << " #" << i;
    }
}

// ---- Postprocessor ----

TEST(BeatThisPostprocessor, DeduplicatesLikeBeatThis)
{
    // The run's mean, not its last frame, decides whether the next joins.
    const std::vector<std::size_t> peaks{1, 2, 3, 7, 8, 20, 21, 22};
    EXPECT_EQ(deduplicatePeaks(peaks), (std::vector<double>{1.5, 3.0, 7.5, 20.5, 22.0}));
    EXPECT_TRUE(deduplicatePeaks({}).empty());
    EXPECT_EQ(deduplicatePeaks(std::vector<std::size_t>{5}), (std::vector<double>{5.0}));
}

TEST(BeatThisPostprocessor, PeaksAboveZeroInTheirNeighbourhood)
{
    //                             0      1     2     3     4     5     6     7     8     9     10    11    12    13    14
    const std::vector<float> beat{-1.0F, 2.0F, 1.0F, 0.5F, 0.4F, 0.3F, 0.2F, 3.0F, 3.0F, -5.0F, -0.1F, 0.7F, -1.0F, -1.0F, 0.9F};
    std::vector<float> logits = beat;
    logits.insert(logits.end(), {-1, -1, -1, -1, -1, -1, -1, 3.5F, -1, -1, -1, -1, -1, -1, -1});
    const auto times = postprocess(logits, beat.size());
    // 1 is the maximum of frames 0-4; 7 and 8 tie and merge; 11 lies within
    // three frames of 8; 14 is the maximum of 11-14 at the edge.
    EXPECT_EQ(times.beats, (std::vector<double>{1.0 / 50, 7.5 / 50, 14.0 / 50}));
    EXPECT_EQ(times.downbeats, (std::vector<double>{7.5 / 50})); // snapped to the nearest beat
}

TEST(BeatThisPostprocessor, MatchesBeatThisOnItsLogits)
{
    for(const E2eCase& c : E2eCases) {
        const std::string base = std::string{"e2e_"} + c.name;
        const auto logits      = readRefTensor((base + ".logits.bt").c_str());
        const auto beats       = readRefTensor((base + ".beats.bt").c_str());
        const auto downbeats   = readRefTensor((base + ".downbeats.bt").c_str());
        ASSERT_TRUE(logits && beats && downbeats) << base;
        const auto times = postprocess(logits->values, logits->dims.at(1));
        expectSameTimes(times.beats, asDoubles(*beats), c.name);
        expectSameTimes(times.downbeats, asDoubles(*downbeats), c.name);
    }
}

// ---- Tempo ----

TEST(BeatThisTempo, UndoesFrameQuantisation)
{
    // 128 BPM beats rounded to 20 ms frames: intervals of 23 and 24 frames,
    // whose median alone reads 130.4 or 125.
    std::vector<double> beats;
    for(int i{0}; i < 40; ++i) {
        beats.push_back(std::round(i * 60.0 / 128.0 * 50.0) / 50.0);
    }
    const auto tempo = tempoFromBeats(beats);
    ASSERT_TRUE(tempo.has_value());
    EXPECT_NEAR(*tempo, 128.0, 0.1);
}

TEST(BeatThisTempo, IgnoresMissedAndExtraBeats)
{
    std::vector<double> beats;
    for(int i{0}; i < 40; ++i) {
        if(i != 10 && i != 25) {
            beats.push_back(i * 0.5);
        }
    }
    beats.push_back(5.24); // extra beat between two others
    std::ranges::sort(beats);
    const auto tempo = tempoFromBeats(beats);
    ASSERT_TRUE(tempo.has_value());
    EXPECT_NEAR(*tempo, 120.0, 1e-9);
}

TEST(BeatThisTempo, NeedsFourBeats)
{
    EXPECT_FALSE(tempoFromBeats({}).has_value());
    EXPECT_FALSE(tempoFromBeats(std::vector<double>{0.0, 0.5, 1.0}).has_value());
    EXPECT_NEAR(*tempoFromBeats(std::vector<double>{0.0, 0.5, 1.0, 1.5}), 120.0, 1e-9);
    // Equal times are no interval.
    EXPECT_FALSE(tempoFromBeats(std::vector<double>{1.0, 1.0, 1.0, 1.0, 1.0}).has_value());
}

// ---- Detector ----

struct Detection
{
    std::optional<double> bpm;
    std::vector<double> beats;
};

Detection detectBeatThis(const std::vector<float>& interleaved, int rate, int channels)
{
    auto detector = makeDetector(BpmAlgorithm::BeatThis, rate, channels);
    for(std::size_t pos{0}; pos < interleaved.size(); pos += 8192) {
        detector->addSamples(std::span{interleaved}.subspan(pos, std::min<std::size_t>(8192, interleaved.size() - pos)));
    }
    Detection detection;
    detection.bpm   = detector->finish();
    detection.beats = detector->beats();
    return detection;
}

TEST(BeatThisDetector, IsOffered)
{
    const auto algorithms = availableAlgorithms();
    EXPECT_NE(std::ranges::find(algorithms, BpmAlgorithm::BeatThis), algorithms.end());
    EXPECT_EQ(algorithmName(BpmAlgorithm::BeatThis), QStringLiteral("Beat This!"));
    EXPECT_EQ(static_cast<int>(BpmAlgorithm::BeatThis), 2); // stored in the settings
}

TEST(BeatThisDetector, ChunkedBeatsMatchBeatThis)
{
    // Frontend, chunked model and postprocessor at 22050 Hz against
    // beat_this's beats, for every chunk layout of the fixtures.
    for(const E2eCase& c : E2eCases) {
        const auto beats = readRefTensor((std::string{"e2e_"} + c.name + ".beats.bt").c_str());
        ASSERT_TRUE(beats);
        const auto mel           = logMelSpectrogram(synthLoopFloat(SampleRate, c.samples, c.bpm));
        const std::size_t frames = mel.size() / MelBands;
        const auto logits        = Model::embedded()->logits(mel, frames);
        ASSERT_TRUE(logits.has_value());
        expectSameTimes(postprocess(*logits, frames).beats, asDoubles(*beats), c.name);
    }
}

TEST(BeatThisDetector, DetectorBeatsMatchBeatThis)
{
    // 40 s (2001 frames) is analysed whole, in two passes.
    const auto beats = readRefTensor("e2e_synth120_40s.beats.bt");
    ASSERT_TRUE(beats);
    const auto result = detectBeatThis(synthLoopFloat(SampleRate, 40 * SampleRate, 12000), SampleRate, 1);
    expectSameTimes(result.beats, asDoubles(*beats), "synth120_40s");
    ASSERT_TRUE(result.bpm.has_value());
    EXPECT_NEAR(*result.bpm, 120.0, 0.1);

    // 35 s (1751 frames) is analysed as its first 1488 frames, one pass:
    // exactly the pipeline's beats on those frames. (Not beat_this's beats on
    // all 1751: the pass then sees six zero frames at its end instead of
    // audio, and attention spans the whole pass.)
    const auto loop97   = synthLoopFloat(SampleRate, 35 * SampleRate, 9700);
    const auto mel      = logMelSpectrogram(loop97);
    const auto logits   = Model::embedded()->logits(std::span{mel}.first(1488 * MelBands), 1488);
    ASSERT_TRUE(logits.has_value());
    const auto result97 = detectBeatThis(loop97, SampleRate, 1);
    EXPECT_EQ(result97.beats, postprocess(*logits, 1488).beats);
    ASSERT_TRUE(result97.bpm.has_value());
    EXPECT_NEAR(*result97.bpm, 97.0, 0.3);
}

TEST(BeatThisDetector, TheLoopAtOtherRates)
{
    for(const int rate : {8000, 44100, 48000, 96000}) {
        for(const int64_t bpm : {9700, 12000}) {
            const auto result = detectBeatThis(synthLoopFloat(rate, 20LL * rate, bpm), rate, 1);
            ASSERT_TRUE(result.bpm.has_value()) << rate << " Hz";
            EXPECT_NEAR(*result.bpm, static_cast<double>(bpm) / 100.0, 1.0) << rate << " Hz";
        }
    }
}

TEST(BeatThisDetector, ClickTracksWithinOneBpm)
{
    for(const double bpm : {60.0, 90.0, 120.0, 128.0, 174.0}) {
        const auto result = detectBeatThis(clicks(44100, 30.0, bpm), 44100, 1);
        ASSERT_TRUE(result.bpm.has_value()) << bpm;
        // Bare clicks have no metrical hierarchy: like the official package,
        // small0 reads 60 and 90 BPM clicks at double time (an octave error,
        // not a failure).
        const bool doubled = bpm < 100.0 && std::abs(*result.bpm - 2.0 * bpm) <= 1.0;
        if(doubled) {
            std::cout << "[ INFO     ] " << bpm << " BPM click track read as " << *result.bpm << '\n';
        }
        else {
            EXPECT_NEAR(*result.bpm, bpm, 1.0) << "true " << bpm << " BPM";
        }
    }
}

TEST(BeatThisDetector, SixtySecondsTakeTwoPasses)
{
    EXPECT_EQ(BeatThisDetector::analysedFrames(0), 0U);
    EXPECT_EQ(BeatThisDetector::analysedFrames(1488), 1488U);
    EXPECT_EQ(BeatThisDetector::analysedFrames(1489), 1488U);
    EXPECT_EQ(BeatThisDetector::analysedFrames(1860), 1488U);
    EXPECT_EQ(BeatThisDetector::analysedFrames(1861), 1861U);
    EXPECT_EQ(BeatThisDetector::analysedFrames(3001), 2976U); // 60 s
    EXPECT_EQ(BeatThisDetector::analysedFrames(6001), 5952U); // 120 s
    for(const std::size_t frames : {std::size_t{1489}, std::size_t{3001}, std::size_t{4000}, std::size_t{6001}}) {
        const std::size_t analysed = BeatThisDetector::analysedFrames(frames);
        // One pass fewer than the whole, or the whole.
        EXPECT_TRUE(analysed == frames || chunkStarts(analysed).size() + 1 == chunkStarts(frames).size()) << frames;
    }
}

} // namespace
} // namespace Fooyin::BpmAnalyzer::TestSupport
