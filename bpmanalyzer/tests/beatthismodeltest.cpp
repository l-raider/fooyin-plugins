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

// The Beat This! network against PyTorch, part by part (reference data from
// tools/beatthis/make_reference.py).

#include "btfixture.h"
#include "synth.h"

#include "detectors/beatthis/frontend.h"
#include "detectors/beatthis/model.h"
#include "detectors/beatthis/vecmath.h"

#include <gtest/gtest.h>

#include <cmath>
#include <iostream>
#include <thread>

namespace Fooyin::BpmAnalyzer::TestSupport {
namespace {

using namespace BeatThis;

const Model& model()
{
    const Model* embedded = Model::embedded();
    if(!embedded) {
        throw std::runtime_error{"embedded Beat This! weights failed to load"};
    }
    return *embedded;
}

void report(const char* what, float worst)
{
    std::cout << "[ INFO     ] " << what << ": largest difference " << worst << '\n';
}

//! Largest |a - b|, with its index.
std::pair<float, std::size_t> worstDifference(std::span<const float> a, std::span<const float> b)
{
    float worst{0.0F};
    std::size_t at{0};
    for(std::size_t i{0}; i < std::min(a.size(), b.size()); ++i) {
        const float d = std::abs(a[i] - b[i]);
        if(!(d <= worst)) { // NaN counts as worst
            worst = d;
            at    = i;
        }
    }
    return {worst, at};
}

// ---- Vector maths ----

TEST(BeatThisVecMath, ExpIsAccurate)
{
    float worst{0.0F};
    for(float x = -87.0F; x <= 88.0F; x += 0.0137F) {
        const Vec::V8 v = Vec::splat(x) + Vec::V8{0.0F, 1e-3F, 2e-3F, 3e-3F, 4e-3F, 5e-3F, 6e-3F, 7e-3F};
        const Vec::V8 e = Vec::exp(v);
        for(int i{0}; i < 8; ++i) {
            const double exact = std::exp(static_cast<double>(v[i]));
            worst              = std::max(worst, static_cast<float>(std::abs(e[i] - exact) / exact));
        }
    }
    EXPECT_LT(worst, 3e-7F);
    const Vec::V8 edges = Vec::exp(Vec::V8{-1000.0F, -88.0F, 0.0F, 1000.0F, -0.0F, 1.0F, -1.0F, 88.0F});
    EXPECT_EQ(edges[0], 0.0F);
    EXPECT_EQ(edges[1], 0.0F);
    EXPECT_EQ(edges[2], 1.0F);
    EXPECT_TRUE(std::isfinite(edges[3]));
    EXPECT_EQ(edges[4], 1.0F);
    EXPECT_TRUE(std::isfinite(edges[7]));
}

TEST(BeatThisVecMath, GeluMatchesTheExactForm)
{
    float worst{0.0F};
    for(float x = -12.0F; x <= 12.0F; x += 0.00731F) {
        const Vec::V8 g    = Vec::gelu(Vec::splat(x));
        const double exact = 0.5 * x * (1.0 + std::erf(x / std::sqrt(2.0)));
        worst              = std::max(worst, static_cast<float>(std::abs(g[0] - exact)));
    }
    EXPECT_LT(worst, 2e-6F);
}

// ---- Weights ----

TEST(BeatThisModel, EmbeddedWeightsLoad)
{
    ASSERT_NE(Model::embedded(), nullptr);
    const auto tensors = readOnnxInitializers(Model::embeddedBytes());
    ASSERT_TRUE(tensors.has_value());
    EXPECT_EQ(tensors->size(), 150U);
}

TEST(BeatThisModel, MissingOrMisshapenTensorsAreRejected)
{
    auto tensors = readOnnxInitializers(Model::embeddedBytes());
    ASSERT_TRUE(tensors.has_value());
    EXPECT_TRUE(Model::fromTensors(*tensors).has_value());

    auto missing = *tensors;
    missing.erase("transformer_blocks.layers.3.0.to_qkv.weight");
    EXPECT_FALSE(Model::fromTensors(missing).has_value());

    auto misshapen = *tensors;
    misshapen.at("frontend.linear.weight").dims = {128, 512};
    EXPECT_FALSE(Model::fromTensors(misshapen).has_value());

    auto shortData = *tensors;
    shortData.at("rotary_embed.freqs").values.pop_back();
    EXPECT_FALSE(Model::fromTensors(shortData).has_value());

    EXPECT_FALSE(readOnnxInitializers({}).has_value());
    const auto bytes = Model::embeddedBytes();
    EXPECT_FALSE(readOnnxInitializers(bytes.first(bytes.size() / 2)).has_value());
}

// ---- Parts ----

TEST(BeatThisModel, OneAttentionLayerMatchesPyTorch)
{
    // Rotary layout (interleaved pairs), gating, RMSNorm and the head split.
    const auto input    = readRefTensor("attention.in.bt");
    const auto expected = readRefTensor("attention.out.bt");
    ASSERT_TRUE(input && expected);
    ASSERT_EQ(input->dims, (std::vector<std::size_t>{40, 128}));
    const auto output = model().mainAttention(0, input->values, 40);
    ASSERT_EQ(output.size(), expected->values.size());
    const auto [worst, at] = worstDifference(output, expected->values);
    report("attention", worst);
    EXPECT_LT(worst, 1e-4F) << "at " << at;
}

TEST(BeatThisModel, OnePartialTransformerMatchesPyTorch)
{
    // Frequency- then time-directed attention and feed-forward (GELU form).
    const auto input    = readRefTensor("partial.in.bt");
    const auto expected = readRefTensor("partial.out.bt");
    ASSERT_TRUE(input && expected);
    ASSERT_EQ(input->dims, (std::vector<std::size_t>{32, 32, 8}));
    const auto output = model().frontendPartial(0, input->values, 32, 8);
    ASSERT_EQ(output.size(), expected->values.size());
    const auto [worst, at] = worstDifference(output, expected->values);
    report("partial transformer", worst);
    EXPECT_LT(worst, 1e-4F) << "at " << at;
}

TEST(BeatThisModel, LogitsMatchPyTorch)
{
    const auto spect    = readRefTensor("model_spec.bt");
    const auto expected = readRefTensor("model_logits.bt");
    ASSERT_TRUE(spect && expected);
    ASSERT_EQ(spect->dims, (std::vector<std::size_t>{300, MelBands}));
    const auto logits = model().run(spect->values, 300);
    ASSERT_EQ(logits.size(), expected->values.size());
    const auto [worst, at] = worstDifference(logits, expected->values);
    report("logits", worst);
    EXPECT_LT(worst, 1e-3F) << (at < 300 ? "beat" : "downbeat") << " frame " << at % 300;
}

TEST(BeatThisModel, ConcurrentPassesAgree)
{
    const auto spect = readRefTensor("model_spec.bt");
    ASSERT_TRUE(spect);
    const auto serial = model().run(spect->values, 300);
    std::vector<std::vector<float>> results(4);
    std::vector<std::thread> threads;
    for(auto& result : results) {
        threads.emplace_back([&] { result = model().run(spect->values, 300); });
    }
    for(auto& thread : threads) {
        thread.join();
    }
    for(const auto& result : results) {
        EXPECT_EQ(result, serial);
    }
}

// ---- Chunking ----

TEST(BeatThisChunks, StartsFollowSplitPiece)
{
    using Starts = std::vector<std::ptrdiff_t>;
    EXPECT_EQ(chunkStarts(0), Starts{});
    EXPECT_EQ(chunkStarts(1), Starts{-6});
    EXPECT_EQ(chunkStarts(501), Starts{-6});
    EXPECT_EQ(chunkStarts(1488), Starts{-6});
    EXPECT_EQ(chunkStarts(1490), (Starts{-6, -4}));
    EXPECT_EQ(chunkStarts(1494), (Starts{-6, 0}));
    EXPECT_EQ(chunkStarts(2001), (Starts{-6, 507}));
    EXPECT_EQ(chunkStarts(2976), (Starts{-6, 1482}));
    EXPECT_EQ(chunkStarts(3001), (Starts{-6, 1482, 1507}));
}

TEST(BeatThisChunks, ChunkedLogitsMatchPyTorch)
{
    // Spectrograms from the frontend (within 1e-4 of torchaudio), logits
    // through beat_this's split_predict_aggregate.
    struct Case
    {
        const char* name;
        int64_t bpm;
        int64_t samples;
    };
    for(const Case& c : {Case{"e2e_synth120_40s.logits.bt", 12000, 40 * 22050},
                         Case{"e2e_synth97_35s.logits.bt", 9700, 35 * 22050},
                         Case{"e2e_synth128_10s.logits.bt", 12800, 10 * 22050},
                         Case{"e2e_synth140_1490.logits.bt", 14000, 1489 * 441}}) {
        const auto expected = readRefTensor(c.name);
        ASSERT_TRUE(expected) << c.name;
        const auto mel          = logMelSpectrogram(synthLoopFloat(SampleRate, c.samples, c.bpm));
        const std::size_t frames = mel.size() / MelBands;
        ASSERT_EQ(expected->dims, (std::vector<std::size_t>{2, frames})) << c.name;
        const auto logits = model().logits(mel, frames);
        ASSERT_TRUE(logits.has_value());
        const auto [worst, at] = worstDifference(*logits, expected->values);
        report(c.name, worst);
        EXPECT_LT(worst, 2e-3F) << c.name << " frame " << at % frames;
    }
}

TEST(BeatThisChunks, CancellationStopsBetweenPasses)
{
    const std::vector<float> mel(3001 * MelBands, 0.5F);
    int polls{0};
    const auto logits = model().logits(mel, 3001, [&polls] { return ++polls >= 2; });
    EXPECT_FALSE(logits.has_value());
    EXPECT_EQ(polls, 2);
}

} // namespace
} // namespace Fooyin::BpmAnalyzer::TestSupport
