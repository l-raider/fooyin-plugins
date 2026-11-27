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

#include "signalgen.h"
#include "spectrogram/spectrogramdata.h"
#include "spectrogram/spectrogramrenderer.h"

#include <gtest/gtest.h>

namespace Fooyin::FakeBitrate {
namespace {

constexpr int Rate = 44100;

// Builds a full spectrogram from mono or interleaved samples.
SpectrogramData build(const std::vector<float>& samples, int channels, const SpectrogramParams& params)
{
    const uint64_t frames = samples.size() / static_cast<std::size_t>(channels);
    SpectrogramBuilder builder{Rate, channels, frames, params};
    EXPECT_TRUE(builder.isValid());
    builder.addInterleaved(samples);
    builder.finish();
    SpectrogramData data{Rate, params.fftSize, builder.columns(), static_cast<double>(frames) / Rate};
    int first{0};
    const auto packed = builder.takeCompleted(first);
    EXPECT_EQ(first, 0);
    data.setColumns(first, packed);
    return data;
}

TEST(SpectrogramData, QuantisationRoundTrip)
{
    EXPECT_EQ(SpectrogramData::quantise(SpectrogramData::MinDb), 0);
    EXPECT_EQ(SpectrogramData::quantise(SpectrogramData::MaxDb), 255);
    EXPECT_EQ(SpectrogramData::quantise(-500.0), 0);
    EXPECT_EQ(SpectrogramData::quantise(100.0), 255);
    for(const double db : {-170.0, -120.0, -60.5, 0.0}) {
        EXPECT_NEAR(SpectrogramData::dequantise(SpectrogramData::quantise(db)), db, 0.4);
    }
}

TEST(SpectrogramData, ColumnsBecomeReady)
{
    SpectrogramData data{Rate, 8, 4, 1.0};  // 5 bins
    ASSERT_TRUE(data.isValid());
    EXPECT_EQ(data.bins(), 5);
    EXPECT_DOUBLE_EQ(data.binHz(), Rate / 8.0);
    EXPECT_DOUBLE_EQ(data.nyquistHz(), Rate / 2.0);
    EXPECT_EQ(data.readyColumns(), 0);

    const std::vector<uint8_t> two(10, 200);
    data.setColumns(1, two);
    EXPECT_EQ(data.readyColumns(), 3);
    EXPECT_NEAR(data.dbAt(2, 4), SpectrogramData::dequantise(200), 1e-9);
    EXPECT_DOUBLE_EQ(data.dbAt(9, 0), SpectrogramData::MinDb);
    EXPECT_DOUBLE_EQ(data.dbAt(0, -1), SpectrogramData::MinDb);

    // Out-of-range writes are ignored; overflow is truncated.
    data.setColumns(7, two);
    data.setColumns(3, std::vector<uint8_t>(50, 1));
    EXPECT_EQ(data.readyColumns(), 4);

    EXPECT_FALSE(SpectrogramData{}.isValid());
    EXPECT_DOUBLE_EQ(SpectrogramData{}.binHz(), 0.0);
}

TEST(SpectrogramData, AverageSpectrum)
{
    SpectrogramData data{Rate, 8, 2, 1.0};
    EXPECT_FLOAT_EQ(data.averageSpectrumDb()[0], static_cast<float>(SpectrogramData::MinDb));
    std::vector<uint8_t> columns(10, 0);
    columns[0] = SpectrogramData::quantise(0.0);   // column 0, bin 0: 0 dB
    columns[5] = SpectrogramData::quantise(0.0);   // column 1, bin 0: 0 dB
    data.setColumns(0, columns);
    EXPECT_NEAR(data.averageSpectrumDb()[0], 0.0, 0.5);
}

TEST(SpectrogramBuilder, SineAppearsAtItsBin)
{
    const SpectrogramParams params{.fftSize = 2048, .columns = 50};
    const double binHz = static_cast<double>(Rate) / params.fftSize;
    const auto data    = build(Gen::sine(Rate, 2.0, 200 * binHz), 1, params);

    ASSERT_EQ(data.columns(), 50);
    EXPECT_EQ(data.readyColumns(), 50);
    for(const int column : {5, 25, 45}) {
        EXPECT_NEAR(data.dbAt(column, 200), 0.0, 1.0);
        EXPECT_LT(data.dbAt(column, 600), -100.0);
    }
}

TEST(SpectrogramBuilder, ChannelSelection)
{
    const SpectrogramParams base{.fftSize = 1024, .columns = 10};
    const double binHz = static_cast<double>(Rate) / base.fftSize;
    const auto left    = Gen::sine(Rate, 1.0, 50 * binHz, 0.5);
    std::vector<float> stereo(left.size() * 2, 0.0F);
    for(std::size_t i{0}; i < left.size(); ++i) {
        stereo[2 * i] = left[i];
    }

    auto params    = base;
    params.channel = SpectrogramChannel::Left;
    EXPECT_NEAR(build(stereo, 2, params).dbAt(5, 50), -6.0, 1.0);
    params.channel = SpectrogramChannel::Right;
    EXPECT_LT(build(stereo, 2, params).dbAt(5, 50), -100.0);
    params.channel = SpectrogramChannel::Mix;
    EXPECT_NEAR(build(stereo, 2, params).dbAt(5, 50), -12.0, 1.0);
    params.channel = SpectrogramChannel::Side;
    EXPECT_NEAR(build(stereo, 2, params).dbAt(5, 50), -12.0, 1.0);

    // Side of a mono file is silent
    EXPECT_LT(build(left, 1, params).dbAt(5, 50), -100.0);
}

TEST(SpectrogramBuilder, IncrementalTakeAndEarlyEnd)
{
    const SpectrogramParams params{.fftSize = 1024, .columns = 20};
    const auto signal = Gen::sine(Rate, 1.0, 1000.0);
    // Duration claims 2 s but only 1 s is decoded.
    SpectrogramBuilder builder{Rate, 1, static_cast<uint64_t>(Rate) * 2, params};
    builder.addInterleaved(std::span{signal}.first(signal.size() / 2));
    int first{-1};
    const auto partial = builder.takeCompleted(first);
    EXPECT_EQ(first, 0);
    EXPECT_GT(partial.size(), 0U);
    EXPECT_EQ(partial.size() % static_cast<std::size_t>(builder.bins()), 0U);

    builder.addInterleaved(std::span{signal}.subspan(signal.size() / 2));
    builder.finish();
    const auto rest = builder.takeCompleted(first);
    EXPECT_EQ(static_cast<int>(partial.size() + rest.size()), 20 * builder.bins());
    EXPECT_EQ(first, static_cast<int>(partial.size()) / builder.bins());
}

TEST(SpectrogramBuilder, ColumnsLimitedByFrames)
{
    SpectrogramBuilder builder{Rate, 1, 10, SpectrogramParams{.fftSize = 1024, .columns = 2400}};
    EXPECT_EQ(builder.columns(), 10);
    builder.finish();
    int first{0};
    EXPECT_EQ(builder.takeCompleted(first).size(), 10U * static_cast<std::size_t>(builder.bins()));
}

TEST(SpectrogramBuilder, InvalidInputs)
{
    SpectrogramBuilder noFrames{Rate, 1, 0, SpectrogramParams{}};
    EXPECT_FALSE(noFrames.isValid());
    noFrames.addInterleaved(std::vector<float>(100, 0.0F));
    noFrames.finish();
    int first{0};
    EXPECT_TRUE(noFrames.takeCompleted(first).empty());

    SpectrogramBuilder badFft{Rate, 1, 1000, SpectrogramParams{.fftSize = 3}};
    EXPECT_FALSE(badFft.isValid());
    EXPECT_EQ(badFft.bins(), 0);
}

TEST(SpectrogramBuilder, BlackmanHarrisWindow)
{
    const SpectrogramParams params{.fftSize = 2048, .window = SpectrogramWindow::BlackmanHarris, .columns = 10};
    const double binHz = static_cast<double>(Rate) / params.fftSize;
    EXPECT_NEAR(build(Gen::sine(Rate, 1.0, 100 * binHz), 1, params).dbAt(5, 100), 0.0, 1.0);
}

// ---- Renderer ----

SpectrogramData halfLoud()
{
    // 10 columns, 9 bins (N = 16): lower bins 0 dB, upper bins -170 dB.
    SpectrogramData data{16000, 16, 10, 10.0};
    std::vector<uint8_t> packed(10 * 9);
    for(int c{0}; c < 10; ++c) {
        for(int b{0}; b < 9; ++b) {
            packed[static_cast<std::size_t>(c * 9 + b)] = SpectrogramData::quantise(b < 4 ? 0.0 : -170.0);
        }
    }
    data.setColumns(0, packed);
    return data;
}

TEST(SpectrogramRenderer, MapsLevelsToRows)
{
    const auto data = halfLoud();
    RenderOptions options;
    options.palette = PaletteKind::Mono;
    options.range   = fullRange(data);
    const QImage image = renderSpectrogram(data, options, QSize{20, 40});
    ASSERT_EQ(image.size(), QSize(20, 40));
    EXPECT_EQ(image.pixel(10, 2), qRgb(0, 0, 0));        // top: silent
    EXPECT_EQ(image.pixel(10, 38), qRgb(255, 255, 255)); // bottom: 0 dB = max
}

TEST(SpectrogramRenderer, LevelRangeAndPartialData)
{
    auto data = halfLoud();
    RenderOptions options;
    options.palette = PaletteKind::Mono;
    options.minDb   = -10.0;
    options.maxDb   = 10.0;
    options.range   = fullRange(data);
    // 0 dB is mid-range now (quantised to +0.3 dB)
    const QImage image = renderSpectrogram(data, options, QSize{20, 40});
    EXPECT_NEAR(qRed(image.pixel(10, 38)), 128, 5);

    SpectrogramData partial{16000, 16, 10, 10.0};
    partial.setColumns(0, std::vector<uint8_t>(5 * 9, 255));
    options.range         = fullRange(partial);
    const QImage halfDone = renderSpectrogram(partial, options, QSize{20, 10});
    EXPECT_NE(halfDone.pixel(2, 5), qRgb(0, 0, 0));
    EXPECT_EQ(halfDone.pixel(18, 5), qRgb(0, 0, 0));
}

TEST(SpectrogramRenderer, LogScaleAndZoom)
{
    const auto data = halfLoud();
    RenderOptions options;
    options.palette      = PaletteKind::Mono;
    options.logFrequency = true;
    options.range        = {.startSeconds = 2.0, .endSeconds = 4.0, .loHz = 0.0, .hiHz = 8000.0};
    const QImage image   = renderSpectrogram(data, options, QSize{8, 100});
    // Log axis: the loud lower half (≤ 3.5 kHz) takes most of the height.
    EXPECT_EQ(image.pixel(4, 30), qRgb(255, 255, 255));
    EXPECT_EQ(image.pixel(4, 1), qRgb(0, 0, 0));
}

TEST(SpectrogramRenderer, DegenerateInputs)
{
    const auto data = halfLoud();
    RenderOptions options;
    EXPECT_TRUE(renderSpectrogram(data, options, QSize{}).isNull());
    // Empty range → black image of the requested size
    const QImage black = renderSpectrogram(data, options, QSize{4, 4});
    EXPECT_EQ(black.pixel(1, 1), qRgb(0, 0, 0));
    EXPECT_EQ(renderSpectrogram(SpectrogramData{}, options, QSize{4, 4}).pixel(0, 0), qRgb(0, 0, 0));
}

} // namespace
} // namespace Fooyin::FakeBitrate
