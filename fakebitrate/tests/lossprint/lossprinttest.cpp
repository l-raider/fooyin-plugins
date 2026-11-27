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

#include "lossprint/lossprint.h"
#include "lossprint/lossprintfrontend.h"
#include "lossprint/lossprintmodel.h"
#include "lossprint/onnxweights.h"
#include "lossprint/rustfftport.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate::Lossprint {
namespace {

const QString DataDir = QStringLiteral(FAKEBITRATE_TEST_SOURCE_DIR "/data/lossprint/");

std::vector<float> tone(uint32_t sampleRate, float hz, std::size_t samples)
{
    std::vector<float> out(samples);
    for(std::size_t i{0}; i < samples; ++i) {
        out[i] = std::sin(2.0F * std::numbers::pi_v<float> * hz * static_cast<float>(i) / static_cast<float>(sampleRate));
    }
    return out;
}

// ---- Window plan (ports of lossprint's audio.rs tests) ----

TEST(Lossprint, ShortTracksAreOneWholeWindow)
{
    EXPECT_EQ(windowPlan(2 * 44'100, 44'100), (std::vector<WindowSpan>{{0, 88'200}}));
    EXPECT_EQ(windowPlan(639'450, 44'100), (std::vector<WindowSpan>{{0, 639'450}}));
    EXPECT_EQ(windowLength(44'100), 639'450U);
}

TEST(Lossprint, LongTracksGetSixWindowsInsideTheMiddle)
{
    const auto plan = windowPlan(20 * 44'100, 44'100);
    ASSERT_EQ(plan.size(), 6U);
    for(const auto& span : plan) {
        EXPECT_EQ(span.length, 639'450U);
    }
    EXPECT_EQ(plan[0].start, 35'280U);
    EXPECT_EQ(plan[5].start, 207'270U);
    EXPECT_EQ(plan[5].start + plan[5].length, 846'720U);
    for(std::size_t i{1}; i < plan.size(); ++i) {
        const auto step = plan[i].start - plan[i - 1].start;
        EXPECT_TRUE(step == 34'397 || step == 34'398) << step;
    }
}

TEST(Lossprint, SlightlyLongTracksGetOneOffsetWindow)
{
    EXPECT_EQ(windowPlan(15 * 44'100, 44'100), (std::vector<WindowSpan>{{26'460, 635'040}}));
}

TEST(Lossprint, SupportedFormats)
{
    EXPECT_TRUE(supports(44'100, 2));
    EXPECT_TRUE(supports(8'000, 1));
    EXPECT_TRUE(supports(384'000, 2));
    EXPECT_FALSE(supports(4'000, 2));
    EXPECT_FALSE(supports(44'100, 6));
    EXPECT_FALSE(supports(44'100, 0));
}

// ---- Frontend (ports of lossprint's spectrogram.rs tests) ----

TEST(LossprintFrontend, FftSizesFollowTheSampleRateFamilies)
{
    EXPECT_EQ(fftSize(8'000), 2048);
    EXPECT_EQ(fftSize(44'100), 2048);
    EXPECT_EQ(fftSize(48'000), 2048);
    EXPECT_EQ(fftSize(88'200), 4096);
    EXPECT_EQ(fftSize(96'000), 4096);
    EXPECT_EQ(fftSize(192'000), 8192);
}

TEST(LossprintFrontend, FrameCountsMatchAnUncenteredStft)
{
    EXPECT_EQ(framesIn(2047, 2048), 0U);
    EXPECT_EQ(framesIn(2048, 2048), 1U);
    EXPECT_EQ(framesIn(2048 + 511, 2048), 1U);
    EXPECT_EQ(framesIn(2048 + 512, 2048), 2U);
    EXPECT_EQ(framesIn(639'450, fftSize(44'100)), 1245U);
    EXPECT_EQ(framesIn(696'000, fftSize(48'000)), 1356U);
    EXPECT_EQ(framesIn(1'392'000, fftSize(96'000)), 1356U);
}

TEST(LossprintFrontend, SilenceHitsTheLogFloor)
{
    EXPECT_EQ(logMagnitude(0.0F), Silence);
    EXPECT_LT(std::abs(logMagnitude(1.0F)), 1e-6F);
    EXPECT_LT(std::abs(logMagnitude(1e6F) - 40.0F / 50.0F), 1e-6F);
}

TEST(LossprintFrontend, PeriodicHannStartsAtZeroAndPeaksInTheMiddle)
{
    const auto window = periodicHann(8);
    EXPECT_EQ(window[0], 0.0F);
    EXPECT_FLOAT_EQ(window[4], 1.0F);
    EXPECT_FLOAT_EQ(window[2], window[6]);
}

class RustFftReference : public ::testing::TestWithParam<int>
{ };

TEST_P(RustFftReference, MatchesRustfftBitForBit)
{
    const int n = GetParam();
    QFile file{DataDir + u"fft_%1.bin"_s.arg(n)};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray raw = file.readAll();
    ASSERT_EQ(raw.size(), static_cast<qsizetype>(n) * 2 * 2 * sizeof(float));
    std::vector<std::complex<float>> data(static_cast<std::size_t>(n));
    std::vector<std::complex<float>> expected(static_cast<std::size_t>(n));
    std::memcpy(data.data(), raw.constData(), data.size() * sizeof(std::complex<float>));
    std::memcpy(expected.data(), raw.constData() + data.size() * sizeof(std::complex<float>),
                expected.size() * sizeof(std::complex<float>));

    const RustFft fft{n};
    ASSERT_EQ(fft.size(), n);
    fft.transform(data);
    int mismatches{0};
    for(std::size_t k{0}; k < data.size(); ++k) {
        if(std::bit_cast<uint64_t>(data[k]) != std::bit_cast<uint64_t>(expected[k])) {
            ++mismatches;
        }
    }
    EXPECT_EQ(mismatches, 0) << "of " << n;
}

INSTANTIATE_TEST_SUITE_P(Sizes, RustFftReference, ::testing::Values(512, 1024, 2048, 4096, 8192));

TEST(LossprintFrontend, RustFftRejectsOtherSizes)
{
    EXPECT_TRUE(RustFft::supports(2048));
    EXPECT_FALSE(RustFft::supports(256));
    const RustFft fft{300};
    EXPECT_EQ(fft.size(), 0);
    std::vector<std::complex<float>> data(300, {1.0F, 0.0F});
    fft.transform(data);  // left untouched
    EXPECT_EQ(data[5], std::complex<float>(1.0F, 0.0F));
    const RustFft wrongLength{512};
    std::vector<std::complex<float>> shortData(100, {1.0F, 0.0F});
    wrongLength.transform(shortData);
    EXPECT_EQ(shortData[0], std::complex<float>(1.0F, 0.0F));
}

TEST(LossprintFrontend, HannWindowsMatchLossprintBitForBit)
{
    // Written by lossprint's periodic_hann (f32 cos): a different libm cosf would show here.
    QFile file{DataDir + u"hann.bin"_s};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray raw = file.readAll();
    std::size_t offset{0};
    for(const int length : {512, 1024, 2048, 4096, 8192}) {
        const auto window = periodicHann(length);
        ASSERT_LE((offset + window.size()) * sizeof(float), static_cast<std::size_t>(raw.size()));
        int mismatches{0};
        for(std::size_t i{0}; i < window.size(); ++i) {
            float expected{0.0F};
            std::memcpy(&expected, raw.constData() + (offset + i) * sizeof(float), sizeof(float));
            mismatches += std::bit_cast<uint32_t>(window[i]) != std::bit_cast<uint32_t>(expected) ? 1 : 0;
        }
        EXPECT_EQ(mismatches, 0) << length;
        offset += window.size();
    }
}

TEST(LossprintFrontend, MonoFillsSilentSidePlanesAndUpsampledShortPlanes)
{
    const Transform transform{44'100};
    const auto channel = tone(44'100, 1000.0F, 2048 + 512 * 3);
    const std::array<std::span<const float>, 1> channels{std::span<const float>{channel}};
    const auto window = transform.write(channels);
    ASSERT_EQ(window.frames, 4U);
    const std::size_t plane = Bins * window.frames;
    ASSERT_EQ(window.values.size(), Channels * plane);
    for(std::size_t i{plane}; i < 2 * plane; ++i) {
        ASSERT_EQ(window.values[i], Silence);
    }
    for(std::size_t i{3 * plane}; i < 4 * plane; ++i) {
        ASSERT_EQ(window.values[i], Silence);
    }
    const float* shortPlane = window.values.data() + 2 * plane;
    for(int bin{0}; bin < ShortBins; ++bin) {
        for(int k{1}; k < 4; ++k) {
            for(std::size_t f{0}; f < window.frames; ++f) {
                ASSERT_EQ(shortPlane[static_cast<std::size_t>(bin * 4 + k) * window.frames + f],
                          shortPlane[static_cast<std::size_t>(bin * 4) * window.frames + f]);
            }
        }
    }
}

TEST(LossprintFrontend, AToneMeaksInTheSameBinAtBothResolutions)
{
    const Transform transform{48'000};
    // Bin 200 of a 2048-point FFT at 48 kHz is 4687.5 Hz.
    const auto channel = tone(48'000, 200.0F * 48'000.0F / 2048.0F, 2048 + 512 * 7);
    const std::array<std::span<const float>, 2> channels{std::span<const float>{channel},
                                                         std::span<const float>{channel}};
    const auto window       = transform.write(channels);
    const std::size_t plane = Bins * window.frames;
    for(const std::size_t start : {std::size_t{0}, 2 * plane}) {
        int peak{0};
        for(int bin{1}; bin < Bins; ++bin) {
            if(window.values[start + static_cast<std::size_t>(bin) * window.frames]
               > window.values[start + static_cast<std::size_t>(peak) * window.frames]) {
                peak = bin;
            }
        }
        EXPECT_GE(peak, 198);
        EXPECT_LE(peak, 203);
    }
    // Identical channels have no side signal.
    for(std::size_t i{plane}; i < 2 * plane; ++i) {
        ASSERT_EQ(window.values[i], Silence);
    }
}

TEST(LossprintFrontend, RejectsTooLittleAudioOrTooManyChannels)
{
    const Transform transform{8'000};
    const std::vector<float> shortChannel(2047, 0.1F);
    const std::array<std::span<const float>, 1> one{std::span<const float>{shortChannel}};
    EXPECT_EQ(transform.write(one).frames, 0U);
    const std::vector<float> channel(4096, 0.1F);
    const std::array<std::span<const float>, 3> three{std::span<const float>{channel}, std::span<const float>{channel},
                                                      std::span<const float>{channel}};
    EXPECT_TRUE(transform.write(three).values.empty());
    EXPECT_TRUE(transform.write({}).values.empty());
}

// ---- Pooling and encoders (ports of lossprint's lib.rs tests) ----

TEST(Lossprint, ModelOutputsMapToEncoders)
{
    const std::array<WindowScore, 1> one{
        WindowScore{.transcodeProbability = 0.75F,
                    .familyProbabilities  = {0.02F, 0.04F, 0.06F, 0.08F, 0.1F, 0.3F, 0.4F},
                    .bitrateKbps          = 192.0F}};
    const auto score = pool(one);
    EXPECT_NEAR(score.transcodeProbability, 0.75F, 1e-6F);
    EXPECT_NEAR(score.bitrateKbps, 192.0F, 1e-3F);
    EXPECT_EQ(score.windows, 1);
    EXPECT_EQ(score.mostLikelyEncoder().first, Encoder::Musepack);
    EXPECT_FLOAT_EQ(score.mostLikelyEncoder().second, 0.4F);
    EXPECT_TRUE(score.isTranscode());
}

TEST(Lossprint, TrackScoreAveragesProbabilitiesAndLogBitrate)
{
    const std::array<WindowScore, 2> scores{
        WindowScore{.transcodeProbability = 0.2F,
                    .familyProbabilities  = {0.9F, 0.1F, 0.0F, 0.0F, 0.0F, 0.0F, 0.0F},
                    .bitrateKbps          = 128.0F},
        WindowScore{.transcodeProbability = 0.8F,
                    .familyProbabilities  = {0.4F, 0.6F, 0.0F, 0.0F, 0.0F, 0.0F, 0.0F},
                    .bitrateKbps          = 512.0F}};
    const auto score = pool(scores);
    EXPECT_NEAR(score.transcodeProbability, 0.5F, 1e-6F);
    EXPECT_NEAR(score.encoderProbabilities[0], 0.65F, 1e-6F);
    EXPECT_NEAR(score.encoderProbabilities[1], 0.35F, 1e-6F);
    EXPECT_NEAR(score.bitrateKbps, 256.0F, 1e-3F);  // geometric mean
    EXPECT_EQ(pool({}).windows, 0);

    // Bitrates below 1 kbps count as 1; the first of equal encoders wins.
    const std::array<WindowScore, 1> tiny{WindowScore{.transcodeProbability = 0.1F,
                                                      .familyProbabilities  = {0.5F, 0.5F},
                                                      .bitrateKbps          = 0.25F}};
    EXPECT_FLOAT_EQ(pool(tiny).bitrateKbps, 1.0F);
    EXPECT_EQ(pool(tiny).mostLikelyEncoder().first, Encoder::Mp3);
    EXPECT_FALSE(pool(tiny).isTranscode());
}

TEST(Lossprint, EncoderIdentifiersAndNames)
{
    constexpr std::array Ids{"mp3", "ffmpeg_aac", "vorbis", "opus", "wma", "mp2", "musepack"};
    constexpr std::array Names{"MP3", "AAC", "Vorbis", "Opus", "WMA", "MP2", "Musepack"};
    for(std::size_t i{0}; i < Ids.size(); ++i) {
        EXPECT_EQ(encoderId(static_cast<Encoder>(i)), Ids[i]);
        EXPECT_EQ(encoderName(static_cast<Encoder>(i)), Names[i]);
    }
    EXPECT_TRUE(encoderId(static_cast<Encoder>(99)).empty());
    EXPECT_TRUE(encoderName(static_cast<Encoder>(99)).empty());
}

// ---- Weights ----

TEST(LossprintModel, EmbeddedModelLoads)
{
    ASSERT_NE(Model::embedded(), nullptr);
    EXPECT_EQ(Model::embeddedBytes().size(), 5'720'447U);
    const auto tensors = readOnnxInitializers(Model::embeddedBytes());
    ASSERT_TRUE(tensors.has_value());
    std::size_t parameters{0};
    for(const auto& [name, tensor] : *tensors) {
        parameters += tensor.elementCount();
    }
    EXPECT_EQ(parameters, 1'427'433U);  // the model card's 1.43 M
}

TEST(LossprintModel, MalformedModelsAreRejected)
{
    EXPECT_FALSE(readOnnxInitializers({}).has_value());
    const std::array<std::byte, 3> truncated{std::byte{0x3A}, std::byte{0x10}, std::byte{0x00}};  // graph, length 16
    EXPECT_FALSE(readOnnxInitializers(truncated).has_value());
    // A graph with an int64 initializer.
    const std::array<std::byte, 8> intTensor{std::byte{0x3A}, std::byte{0x06}, std::byte{0x2A}, std::byte{0x04},
                                             std::byte{0x10}, std::byte{0x07}, std::byte{0x42}, std::byte{0x00}};
    const auto rejected = readOnnxInitializers(intTensor);
    ASSERT_FALSE(rejected.has_value());
    EXPECT_NE(rejected.error().find("float32"), std::string::npos);
}

// Minimal protobuf writer for hand-built ONNX models.
struct Proto
{
    std::vector<std::byte> bytes;

    Proto& varint(uint64_t value)
    {
        do {
            uint8_t byte = value & 0x7FU;
            value >>= 7;
            if(value != 0) {
                byte |= 0x80U;
            }
            bytes.push_back(std::byte{byte});
        } while(value != 0);
        return *this;
    }
    Proto& key(uint32_t number, uint32_t wire)
    {
        return varint((number << 3) | wire);
    }
    Proto& message(uint32_t number, const Proto& inner)
    {
        key(number, 2).varint(inner.bytes.size());
        bytes.insert(bytes.end(), inner.bytes.begin(), inner.bytes.end());
        return *this;
    }
    Proto& raw(std::span<const std::byte> data)
    {
        bytes.insert(bytes.end(), data.begin(), data.end());
        return *this;
    }
    Proto& fixed32(uint32_t number, float value)
    {
        key(number, 5);
        return raw(std::as_bytes(std::span{&value, 1}));
    }
};

TEST(LossprintModel, ReadsEveryTensorEncoding)
{
    // Tensor "t": packed dims [2], data_type float, unpacked float_data (fixed32), plus
    // unknown fields of every wire type that must be skipped.
    Proto packedDims;
    packedDims.varint(2);
    Proto tensor;
    tensor.message(1, packedDims).key(2, 0).varint(1).fixed32(4, 1.5F).fixed32(4, -2.0F);
    tensor.key(8, 2).varint(1).raw(std::as_bytes(std::span{"t", 1}));
    tensor.key(15, 0).varint(300);                               // unknown varint
    tensor.key(16, 1).raw(std::as_bytes(std::span{"12345678", 8}));  // unknown 64-bit
    tensor.key(17, 5).raw(std::as_bytes(std::span{"1234", 4}));      // unknown 32-bit
    Proto graph;
    graph.key(1, 2).varint(0);  // unknown length-delimited (a node)
    graph.message(5, tensor);
    Proto model;
    model.key(1, 0).varint(8);  // ir_version
    model.message(7, graph);

    const auto tensors = readOnnxInitializers(model.bytes);
    ASSERT_TRUE(tensors.has_value()) << tensors.error();
    const auto& t = tensors->at("t");
    EXPECT_EQ(t.dims, std::vector<int64_t>{2});
    EXPECT_EQ(t.values, (std::vector<float>{1.5F, -2.0F}));

    // Malformed variants: unknown wire type, truncated varint, truncated packed dims,
    // truncated fixed32, truncated name.
    const auto rejects = [](const Proto& tensorProto) {
        Proto g;
        g.message(5, tensorProto);
        Proto m;
        m.message(7, g);
        return !readOnnxInitializers(m.bytes).has_value();
    };
    Proto badWire;
    badWire.key(3, 3);
    EXPECT_TRUE(rejects(badWire));
    Proto badVarint;
    badVarint.key(2, 0).raw(std::array{std::byte{0x80}});
    EXPECT_TRUE(rejects(badVarint));
    Proto badPacked;
    badPacked.key(1, 2).varint(1).raw(std::array{std::byte{0x80}});
    EXPECT_TRUE(rejects(badPacked));
    Proto shortPacked;
    shortPacked.key(1, 2).varint(5);
    EXPECT_TRUE(rejects(shortPacked));
    Proto badFixed;
    badFixed.key(4, 5).raw(std::array{std::byte{1}});
    EXPECT_TRUE(rejects(badFixed));
    Proto badName;
    badName.key(8, 2).varint(9);
    EXPECT_TRUE(rejects(badName));
    Proto badRaw;
    badRaw.key(9, 2).varint(9);
    EXPECT_TRUE(rejects(badRaw));
    Proto badDim;
    badDim.key(1, 0).raw(std::array{std::byte{0x80}});
    EXPECT_TRUE(rejects(badDim));
    Proto badType;
    badType.key(2, 0).raw(std::array{std::byte{0xFF}});
    EXPECT_TRUE(rejects(badType));

    // A graph field that is truncated, and an over-long varint.
    Proto truncatedGraph;
    truncatedGraph.key(7, 2).varint(50);
    EXPECT_FALSE(readOnnxInitializers(truncatedGraph.bytes).has_value());
    std::vector<std::byte> endless(12, std::byte{0xFF});
    EXPECT_FALSE(readOnnxInitializers(endless).has_value());
    Proto badInit;
    badInit.key(5, 2).varint(40);
    Proto inModel;
    inModel.message(7, badInit);
    EXPECT_FALSE(readOnnxInitializers(inModel.bytes).has_value());
}

// readOnnxInitializers promises to fail on malformed input and only to accept
// complete float32 tensors; these tensors' data does not match their dims.
TEST(LossprintModel, InconsistentTensorsAreRejected)
{
    const auto parses = [](const Proto& tensorProto) {
        Proto g;
        g.message(5, tensorProto);
        Proto m;
        m.message(7, g);
        return readOnnxInitializers(m.bytes).has_value();
    };
    const auto named = [](Proto& tensorProto) -> Proto& {
        tensorProto.key(2, 0).varint(1);  // FLOAT
        tensorProto.key(8, 2).varint(1).raw(std::as_bytes(std::span{"t", 1}));
        return tensorProto;
    };

    // dims [2], raw_data of 9 bytes: two floats and a stray byte.
    Proto ragged;
    named(ragged).key(1, 0).varint(2);
    ragged.key(9, 2).varint(9).raw(std::as_bytes(std::span{"123456789", 9}));
    EXPECT_FALSE(parses(ragged)) << "raw_data that is not a whole number of floats was accepted";

    // dims [2^32, 2^32] and no data: the element count wraps to 0.
    Proto huge;
    named(huge).key(1, 0).varint(uint64_t{1} << 32).key(1, 0).varint(uint64_t{1} << 32);
    EXPECT_FALSE(parses(huge)) << "a 2^64-element tensor with no data was accepted";

    // dims [-1, -1] (int64 varints) and one float: the element count wraps to 1.
    Proto negative;
    named(negative).key(1, 0).varint(~uint64_t{0}).key(1, 0).varint(~uint64_t{0});
    negative.fixed32(4, 1.0F);
    EXPECT_FALSE(parses(negative)) << "a tensor with negative dims was accepted";
}

TEST(LossprintModel, MissingOrMisshapenTensorsAreRejected)
{
    auto tensors = readOnnxInitializers(Model::embeddedBytes());
    ASSERT_TRUE(tensors.has_value());
    auto missing = *tensors;
    missing.erase("model.head_p.bias");
    const auto noHead = Model::fromTensors(std::move(missing));
    ASSERT_FALSE(noHead.has_value());
    EXPECT_NE(noHead.error().find("model.head_p.bias"), std::string::npos);

    auto misshapen                            = *tensors;
    misshapen.at("onnx::LSTM_437").dims.back() = 7;
    EXPECT_FALSE(Model::fromTensors(std::move(misshapen)).has_value());
    auto noConv = *tensors;
    noConv.erase("onnx::Conv_390");
    EXPECT_FALSE(Model::fromTensors(std::move(noConv)).has_value());
    EXPECT_TRUE(Model::fromTensors(std::move(*tensors)).has_value());
}

TEST(LossprintModel, EmptyWindowScoresNothing)
{
    const auto score = Model::embedded()->run({}, 0);
    EXPECT_EQ(score.transcodeProbability, 0.0F);
    EXPECT_EQ(score.bitrateKbps, 0.0F);
}

// ---- ClipCollector ----

std::vector<float> ramp(std::size_t frames, int channels)
{
    std::vector<float> out(frames * static_cast<std::size_t>(channels));
    for(std::size_t i{0}; i < out.size(); ++i) {
        out[i] = static_cast<float>(i % 30'011) / 30'011.0F;
    }
    return out;
}

void feed(ClipCollector& collector, std::span<const float> audio, int channels, std::size_t block = 1000)
{
    const std::size_t step = block * static_cast<std::size_t>(channels);
    for(std::size_t i{0}; i < audio.size(); i += step) {
        collector.add(audio.subspan(i, std::min(step, audio.size() - i)));
    }
}

TEST(ClipCollector, CutsTheExactPlanFromAnEstimatedLength)
{
    constexpr uint32_t Rate   = 8'000;
    constexpr std::size_t Len = 40 * Rate;
    const auto audio          = ramp(Len, 2);
    const auto plan           = windowPlan(Len, Rate);
    ASSERT_EQ(plan.size(), 6U);

    for(const uint64_t estimate : {uint64_t{Len}, uint64_t{Len - Rate}, uint64_t{Len + Rate}}) {
        ClipCollector collector{2, Rate, estimate};
        ASSERT_TRUE(collector.isActive());
        feed(collector, audio, 2);
        const auto clips = collector.clips();
        ASSERT_EQ(clips.size(), plan.size()) << estimate;
        for(std::size_t w{0}; w < plan.size(); ++w) {
            ASSERT_EQ(clips[w].sampleRate, Rate);
            ASSERT_EQ(clips[w].channels.size(), 2U);
            ASSERT_EQ(clips[w].channels[0].size(), plan[w].length);
            for(const std::size_t f : {std::size_t{0}, plan[w].length / 2, plan[w].length - 1}) {
                const std::size_t frame = plan[w].start + f;
                ASSERT_EQ(clips[w].channels[0][f], audio[frame * 2]) << w;
                ASSERT_EQ(clips[w].channels[1][f], audio[frame * 2 + 1]) << w;
            }
        }
    }
}

TEST(ClipCollector, ShortTracksAreKeptWhole)
{
    constexpr uint32_t Rate = 8'000;
    const auto audio        = ramp(16 * Rate, 1);  // near the one-window / six-window boundary
    ClipCollector collector{1, Rate, 16 * Rate};
    feed(collector, audio, 1);
    const auto clips = collector.clips();
    const auto plan  = windowPlan(16 * Rate, Rate);
    ASSERT_EQ(clips.size(), plan.size());
    EXPECT_EQ(clips[0].channels[0].size(), plan[0].length);
    EXPECT_EQ(clips[0].channels[0][0], audio[plan[0].start]);
}

TEST(ClipCollector, FarOffEstimatesLoseWindows)
{
    constexpr uint32_t Rate   = 8'000;
    constexpr std::size_t Len = 120 * Rate;
    const auto audio          = ramp(Len, 1);
    ClipCollector collector{1, Rate, Len / 2};  // the real track is twice as long
    feed(collector, audio, 1);
    EXPECT_LT(collector.clips().size(), 6U);
}

TEST(ClipCollector, SampledRunsBecomeWindows)
{
    constexpr uint32_t Rate = 8'000;
    ClipCollector collector{2, Rate, 300 * Rate};
    const auto run = ramp(10 * Rate, 2);
    feed(collector, run, 2);
    collector.markDiscontinuity();
    feed(collector, std::span{run}.first(Rate * 2), 2);  // 1 s: too short to keep
    collector.markDiscontinuity();
    const auto longRun = ramp(20 * Rate, 2);
    feed(collector, longRun, 2);  // the last run has no trailing discontinuity
    const auto clips = collector.clips();
    ASSERT_EQ(clips.size(), 2U);
    EXPECT_EQ(clips[0].channels[0].size(), 10 * Rate);
    EXPECT_EQ(clips[1].channels[0].size(), windowLength(Rate));  // capped at 14.5 s
    EXPECT_EQ(clips[1].channels[1][5], longRun[11]);
}

TEST(ClipCollector, UnsupportedOrTooShortGivesNothing)
{
    EXPECT_FALSE(ClipCollector(3, 44'100, 1'000'000).isActive());
    EXPECT_FALSE(ClipCollector(2, 4'000, 1'000'000).isActive());
    EXPECT_FALSE(ClipCollector(2, 44'100, 0).isActive());
    ClipCollector inactive{2, 44'100, 0};
    inactive.add(ramp(100, 2));
    inactive.markDiscontinuity();
    EXPECT_TRUE(inactive.clips().empty());

    ClipCollector tooShort{1, 8'000, 8'000};
    feed(tooShort, ramp(8'000, 1), 1);
    EXPECT_TRUE(tooShort.clips().empty());
    EXPECT_FALSE(score(*Model::embedded(), {}).has_value());
}

// ---- Reference outputs from the Rust implementation ----

struct Wav
{
    uint32_t sampleRate{0};
    int channels{0};
    std::vector<float> interleaved;
};

//! 16-bit PCM WAV, samples / 32768 like lossprint's decoder.
Wav readWav(const QString& path)
{
    QFile file{path};
    EXPECT_TRUE(file.open(QIODevice::ReadOnly)) << path.toStdString();
    const QByteArray bytes = file.readAll();
    Wav wav;
    qsizetype pos{12};
    while(pos + 8 <= bytes.size()) {
        const QByteArray id = bytes.mid(pos, 4);
        uint32_t size{0};
        std::memcpy(&size, bytes.constData() + pos + 4, 4);
        const char* body = bytes.constData() + pos + 8;
        if(id == "fmt ") {
            uint16_t channels{0};
            std::memcpy(&channels, body + 2, 2);
            std::memcpy(&wav.sampleRate, body + 4, 4);
            wav.channels = channels;
        }
        else if(id == "data") {
            wav.interleaved.resize(size / 2);
            for(std::size_t i{0}; i < wav.interleaved.size(); ++i) {
                int16_t sample{0};
                std::memcpy(&sample, body + 2 * i, 2);
                wav.interleaved[i] = static_cast<float>(sample) * (1.0F / 32768.0F);
            }
        }
        pos += 8 + size + (size & 1U);
    }
    return wav;
}

class LossprintReference : public ::testing::TestWithParam<const char*>
{ };

TEST_P(LossprintReference, MatchesTheRustImplementation)
{
    QFile referenceFile{DataDir + u"reference.jsonl"_s};
    ASSERT_TRUE(referenceFile.open(QIODevice::ReadOnly));
    QJsonObject reference;
    for(const QByteArray& line : referenceFile.readAll().split('\n')) {
        const auto object = QJsonDocument::fromJson(line).object();
        if(object.value("path"_L1).toString() == QString::fromLatin1(GetParam())) {
            reference = object;
        }
    }
    ASSERT_FALSE(reference.isEmpty());

    const Wav wav    = readWav(DataDir + QString::fromLatin1(GetParam()));
    const auto total = wav.interleaved.size() / static_cast<std::size_t>(wav.channels);
    // The plugin only knows the length to the millisecond; the windows must not depend on that.
    const uint64_t estimate = (total * 1000 / wav.sampleRate + 37) * wav.sampleRate / 1000;
    ClipCollector collector{wav.channels, wav.sampleRate, estimate};
    feed(collector, wav.interleaved, wav.channels, 4096);
    const auto clips = collector.clips();
    const auto track = score(*Model::embedded(), clips);
    ASSERT_TRUE(track.has_value());

    const auto windows = reference.value("windows"_L1).toArray();
    ASSERT_EQ(track->windows, windows.size());
    const double p = reference.value("p"_L1).toDouble();
    EXPECT_EQ(track->isTranscode(), p >= 0.5);
    EXPECT_NEAR(track->transcodeProbability, p, 1e-4);
    EXPECT_NEAR(track->bitrateKbps, reference.value("kbps"_L1).toDouble(),
                reference.value("kbps"_L1).toDouble() * 1e-3);
    EXPECT_EQ(encoderId(track->mostLikelyEncoder().first), reference.value("encoder"_L1).toString().toStdString());
    const auto families = reference.value("families"_L1).toArray();
    for(std::size_t k{0}; k < track->encoderProbabilities.size(); ++k) {
        EXPECT_NEAR(track->encoderProbabilities[k], families[static_cast<qsizetype>(k)].toDouble(), 1e-4);
    }

    // Window by window too.
    for(qsizetype w{0}; w < windows.size(); ++w) {
        const auto one = score(*Model::embedded(), std::span{&clips[static_cast<std::size_t>(w)], 1});
        ASSERT_TRUE(one.has_value());
        const auto expected = windows[w].toObject();
        EXPECT_NEAR(one->transcodeProbability, expected.value("p"_L1).toDouble(), 1e-4) << w;
        EXPECT_NEAR(one->bitrateKbps, expected.value("kbps"_L1).toDouble(),
                    expected.value("kbps"_L1).toDouble() * 1e-3)
            << w;
    }
}

INSTANTIATE_TEST_SUITE_P(Fixtures, LossprintReference,
                         ::testing::Values("genuine_44k_stereo.wav", "mp3_128_44k_stereo.wav",
                                           "noise_8k_mono_20s.wav"));

} // namespace
} // namespace Fooyin::FakeBitrate::Lossprint
