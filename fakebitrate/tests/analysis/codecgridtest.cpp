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

#include "analysis/codecgrid.h"
#include "signalgen.h"

#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <numeric>
#include <numbers>
#include <random>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate::Grid {
namespace {

constexpr int Rate      = 44100;
constexpr int Block     = 2048;
constexpr int HalfBlock = Block / 2;
constexpr double Pi     = std::numbers::pi;

/*!
 * "Decoded" transform-codec audio: overlap-added inverse MDCT frames of a
 * 2048-sample block whose coefficients are partly quantised to zero, with the
 * first frame at @p offset. Pink-ish coefficients, a faint noise floor.
 */
std::vector<float> mdctCoded(const std::vector<float>& window, double seconds, int offset, double zeroFraction,
                             uint32_t seed = 3)
{
    const auto total = static_cast<std::size_t>(seconds * Rate);
    std::vector<double> out(total + Block, 0.0);
    std::mt19937 rng{seed};
    std::normal_distribution<double> gauss;
    std::uniform_real_distribution<double> uniform;
    const double n0 = 0.5 + HalfBlock / 2.0;

    for(std::size_t start = static_cast<std::size_t>(offset); start + Block <= out.size(); start += HalfBlock) {
        std::vector<std::complex<double>> spectrum(Block);
        for(int k{0}; k < HalfBlock; ++k) {
            const double coefficient = uniform(rng) < zeroFraction ? 0.0 : gauss(rng) / std::sqrt(k + 1.0);
            spectrum[static_cast<std::size_t>(k)] = coefficient * std::polar(1.0, Pi * n0 * (k + 0.5) / HalfBlock);
        }
        Gen::fft(spectrum, true);
        for(int n{0}; n < Block; ++n) {
            const double value = (spectrum[static_cast<std::size_t>(n)] * std::polar(1.0, Pi * n / Block)).real();
            out[start + static_cast<std::size_t>(n)] += value * window[static_cast<std::size_t>(n)];
        }
    }

    const double peak = std::ranges::max(out, {}, [](double v) { return std::abs(v); });
    std::vector<float> result(total);
    for(std::size_t i{0}; i < total; ++i) {
        result[i] = static_cast<float>(0.5 * out[i] / peak + 1e-6 * gauss(rng));
    }
    return result;
}

// AAC long-window scalefactor band offsets at 44.1 kHz (ISO 14496-3).
constexpr std::array<int, 50> AacBands{0,   4,   8,   12,  16,  20,  24,  28,  32,  36,  40,  48,  56,  64,  72,  80,  88,
                                       96,  108, 120, 132, 144, 160, 176, 196, 216, 240, 264, 292, 320, 352, 384, 416, 448,
                                       480, 512, 544, 576, 608, 640, 672, 704, 736, 768, 800, 832, 864, 896, 928, 1024};

/*!
 * "Decoded" AAC-like audio: every coefficient is rebuilt as sign · q^(4/3) · step
 * with integer q and one step per scalefactor band (largest q 3-10), then
 * overlap-added from @p offset. @p envelope (0 = none) adds a slow gain wobble
 * of that depth, the way a limiter rides the level.
 */
std::vector<float> mdctQuantised(const std::vector<float>& window, double seconds, int offset, double envelope = 0.0,
                                 uint32_t seed = 4)
{
    const auto total = static_cast<std::size_t>(seconds * Rate);
    std::vector<double> out(total + Block, 0.0);
    std::mt19937 rng{seed};
    std::normal_distribution<double> gauss;
    std::uniform_real_distribution<double> uniform;
    const double n0 = 0.5 + HalfBlock / 2.0;

    for(std::size_t start = static_cast<std::size_t>(offset); start + Block <= out.size(); start += HalfBlock) {
        std::vector<double> raw(HalfBlock);
        for(int k{0}; k < HalfBlock; ++k) {
            raw[static_cast<std::size_t>(k)] = gauss(rng) / std::sqrt(k + 1.0);
        }
        std::vector<std::complex<double>> spectrum(Block);
        for(std::size_t b{0}; b + 1 < AacBands.size(); ++b) {
            double peak{0.0};
            for(int k{AacBands[b]}; k < AacBands[b + 1]; ++k) {
                peak = std::max(peak, std::abs(raw[static_cast<std::size_t>(k)]));
            }
            const double step = peak / std::pow(3.0 + 7.0 * uniform(rng), 4.0 / 3.0);
            for(int k{AacBands[b]}; k < AacBands[b + 1]; ++k) {
                const double value = raw[static_cast<std::size_t>(k)];
                const double q     = std::round(std::pow(std::abs(value) / step, 0.75));
                const double coefficient = std::copysign(std::pow(q, 4.0 / 3.0) * step, value);
                spectrum[static_cast<std::size_t>(k)] = coefficient * std::polar(1.0, Pi * n0 * (k + 0.5) / HalfBlock);
            }
        }
        Gen::fft(spectrum, true);
        for(int n{0}; n < Block; ++n) {
            const double value = (spectrum[static_cast<std::size_t>(n)] * std::polar(1.0, Pi * n / Block)).real();
            out[start + static_cast<std::size_t>(n)] += value * window[static_cast<std::size_t>(n)];
        }
    }

    const double peak = std::ranges::max(out, {}, [](double v) { return std::abs(v); });
    std::vector<float> result(total);
    for(std::size_t i{0}; i < total; ++i) {
        const double gain = 1.0 - envelope * (0.5 + 0.5 * std::sin(2.0 * Pi * 3.0 * static_cast<double>(i) / Rate));
        // 16-bit output, like a FLAC of the decoded stream.
        result[i] = static_cast<float>(std::round(0.5 * gain * out[i] / peak * 32767.0) / 32767.0);
    }
    return result;
}

std::vector<float> genuine(double seconds, uint32_t seed = 1)
{
    return Gen::shapedNoise(Rate, seconds, Gen::fullBand(), seed, 0.5);
}

// ---- Building blocks ----

TEST(CodecGrid, FftMatchesDirectDft)
{
    constexpr int N = 64;
    std::mt19937 rng{5};
    std::normal_distribution<float> gauss;
    std::vector<std::complex<float>> data(N);
    for(auto& value : data) {
        value = {gauss(rng), gauss(rng)};
    }
    const auto input = data;

    const ComplexFft fft{N};
    EXPECT_EQ(fft.size(), N);
    fft.transform(data);

    for(int k{0}; k < N; ++k) {
        std::complex<double> expected;
        for(int n{0}; n < N; ++n) {
            expected += std::complex<double>{input[n]} * std::polar(1.0, -2.0 * Pi * n * k / N);
        }
        EXPECT_NEAR(data[k].real(), expected.real(), 1e-3);
        EXPECT_NEAR(data[k].imag(), expected.imag(), 1e-3);
    }
}

TEST(CodecGrid, WindowsArePowerComplementary)
{
    for(const auto& window : {kbdWindow(Block), vorbisWindow(Block), kbdWindow(256, 6.0)}) {
        const auto n = window.size();
        for(std::size_t i{0}; i < n / 2; ++i) {
            EXPECT_NEAR(window[i] * window[i] + window[i + n / 2] * window[i + n / 2], 1.0, 1e-5);
            EXPECT_FLOAT_EQ(window[i], window[n - 1 - i]);  // symmetric
        }
    }
}

TEST(CodecGrid, MdctMatchesDirectFormula)
{
    constexpr int N    = 256;
    constexpr int Half = N / 2;
    const auto window  = vorbisWindow(N);
    std::mt19937 rng{9};
    std::normal_distribution<float> gauss;
    std::vector<float> input(N);
    std::ranges::generate(input, [&] { return gauss(rng); });

    Mdct mdct{window, 10, 100};
    EXPECT_EQ(mdct.length(), N);
    EXPECT_EQ(mdct.binCount(), 90);
    std::vector<float> mags(90);
    mdct.magnitudes(input, mags);

    for(int k{10}; k < 100; ++k) {
        double expected{0.0};
        for(int n{0}; n < N; ++n) {
            expected += input[n] * window[n] * std::cos(Pi / Half * (n + 0.5 + Half / 2.0) * (k + 0.5));
        }
        EXPECT_NEAR(mags[k - 10], std::abs(expected), 1e-3);
    }
}

TEST(CodecGrid, HoleFraction)
{
    EXPECT_FALSE(holeFraction({}, 33, 40.0).energetic);

    std::vector<float> flat(200, 1.0F);
    auto count = holeFraction(flat, 33, 40.0);
    EXPECT_TRUE(count.energetic);
    EXPECT_DOUBLE_EQ(count.fraction, 0.0);

    // One bin 60 dB down is a hole, one only 20 dB down is not. A lone dip
    // in the first bin is not either: edges replicate, so it fills half of
    // its own window (scipy's "nearest" mode behaves the same).
    flat[100] = 1e-3F;
    flat[120] = 0.1F;
    flat[0]   = 1e-4F;
    count     = holeFraction(flat, 33, 40.0);
    EXPECT_DOUBLE_EQ(count.fraction, 1.0 / 200.0);
    flat[0]   = 1.0F;
    flat[1]   = 1e-4F;  // next to the edge it is a hole
    EXPECT_DOUBLE_EQ(holeFraction(flat, 33, 40.0).fraction, 2.0 / 200.0);

    // Most of the frame is digital silence: not worth counting.
    std::vector<float> quiet(200, 1e-9F);
    std::fill_n(quiet.begin(), 50, 1.0F);
    EXPECT_FALSE(holeFraction(quiet, 33, 40.0).energetic);
}

// ---- MDCT alignment (AAC / Vorbis) ----

TEST(CodecGrid, MdctGridFoundAtTheEncoderAlignment)
{
    const auto coded = mdctCoded(kbdWindow(Block), 10.0, 300, 0.5);
    const auto kbd   = mdctAlignment(coded, Rate, MdctWindowShape::Kbd);
    ASSERT_TRUE(kbd.has_value());
    EXPECT_GT(kbd->ratio, 5.0);
    EXPECT_EQ(kbd->offset, 300);

    const auto vorbisCoded = mdctCoded(vorbisWindow(Block), 10.0, 1000, 0.5);
    const auto vorbis      = mdctAlignment(vorbisCoded, Rate, MdctWindowShape::Vorbis);
    ASSERT_TRUE(vorbis.has_value());
    EXPECT_GT(vorbis->ratio, 5.0);
    EXPECT_EQ(vorbis->offset, 1000);
}

TEST(CodecGrid, GenuineAudioHasNoMdctGrid)
{
    const auto audio = genuine(10.0);
    for(const auto shape : {MdctWindowShape::Kbd, MdctWindowShape::Vorbis}) {
        const auto reading = mdctAlignment(audio, Rate, shape);
        ASSERT_TRUE(reading.has_value());
        EXPECT_LT(reading->ratio, 1.6);
    }
}

TEST(CodecGrid, MdctAlignmentAbstains)
{
    EXPECT_FALSE(mdctAlignment(genuine(0.04), Rate, MdctWindowShape::Kbd).has_value());  // too short
    EXPECT_FALSE(mdctAlignment(genuine(5.0), 0, MdctWindowShape::Kbd).has_value());
    EXPECT_FALSE(mdctAlignment(genuine(5.0), 3000, MdctWindowShape::Kbd).has_value());  // no 2-16 kHz band
    const std::vector<float> silence(static_cast<std::size_t>(5 * Rate), 0.0F);
    EXPECT_FALSE(mdctAlignment(silence, Rate, MdctWindowShape::Kbd).has_value());
    // A bare tone: the 2-16 kHz band is nearly empty and a ratio would be noise.
    EXPECT_FALSE(mdctAlignment(Gen::sine(Rate, 5.0, 3000.0, 0.2), Rate, MdctWindowShape::Kbd).has_value());
}

// ---- MP3 granule alignment ----

TEST(CodecGrid, GenuineAudioHasNoMp3Grid)
{
    const auto reading = mp3GranuleAlignment(genuine(6.0));
    ASSERT_TRUE(reading.has_value());
    EXPECT_LT(reading->ratio, 1.6);
    EXPECT_GE(reading->offset, 0);
    EXPECT_LT(reading->offset, 576);
}

TEST(CodecGrid, Mp3AlignmentAbstains)
{
    EXPECT_FALSE(mp3GranuleAlignment({}).has_value());
    EXPECT_FALSE(mp3GranuleAlignment(genuine(0.05)).has_value());
    const std::vector<float> silence(static_cast<std::size_t>(3 * Rate), 0.0F);
    EXPECT_FALSE(mp3GranuleAlignment(silence).has_value());
}

// ---- Whole analysis ----

TEST(CodecGrid, AnalyseReportsEveryReading)
{
    EXPECT_FALSE(analyse(Excerpt{}, Rate).measured);
    EXPECT_FALSE(analyse(genuine(1.0), 0).measured);

    const auto audio  = genuine(6.0);
    const auto result = analyse(audio, Rate);
    EXPECT_TRUE(result.measured);
    EXPECT_NEAR(result.excerptSeconds, 6.0, 1e-3);
    ASSERT_TRUE(result.aacRatio && result.vorbisRatio && result.mp3Ratio);
    const auto strongest = result.strongest();
    ASSERT_TRUE(strongest.has_value());
    EXPECT_DOUBLE_EQ(strongest->ratio, std::max({*result.aacRatio, *result.vorbisRatio, *result.mp3Ratio}));
    EXPECT_LT(strongest->ratio, 1.6);

    const auto coded = analyse(mdctCoded(kbdWindow(Block), 6.0, 77, 0.5), Rate);
    ASSERT_TRUE(coded.strongest().has_value());
    EXPECT_EQ(coded.strongest()->family, CodecFamily::Aac);
    EXPECT_GT(coded.strongest()->ratio, 5.0);
}

TEST(CodecGrid, StrongestIgnoresMissingReadings)
{
    CodecGridAnalysis grid;
    EXPECT_FALSE(grid.strongest().has_value());
    grid.vorbisRatio = 2.5;
    ASSERT_TRUE(grid.strongest().has_value());
    EXPECT_EQ(grid.strongest()->family, CodecFamily::Vorbis);
    grid.mp3Ratio = 4.0;
    EXPECT_EQ(grid.strongest()->family, CodecFamily::Mp3);
}

// ---- Quantizer steps ----

TEST(CodecGridSteps, HitNeedsAnEvenGridOfPowerLawLevels)
{
    // |X| = q^(4/3) · step: on the grid at any step size (gain-free).
    std::vector<float> band;
    std::mt19937 rng{9};
    std::uniform_int_distribution<int> level{0, 7};
    for(int i{0}; i < 24; ++i) {
        band.push_back(static_cast<float>(std::pow(level(rng), 4.0 / 3.0) * 0.0137));
    }
    band[3] = static_cast<float>(std::pow(7.0, 4.0 / 3.0) * 0.0137);
    std::vector<int> lines(band.size());
    std::iota(lines.begin(), lines.end(), 0);
    EXPECT_EQ(stepsHit(band, lines), std::optional{true});

    std::vector<float> scaled = band;
    std::ranges::transform(scaled, scaled.begin(), [](float v) { return v * 0.61F; });
    EXPECT_EQ(stepsHit(scaled, lines), std::optional{true});

    // Continuous magnitudes are not on any grid.
    std::uniform_real_distribution<float> uniform{0.0F, 1.0F};
    int hits{0};
    for(int trial{0}; trial < 200; ++trial) {
        std::vector<float> noise(24);
        std::ranges::generate(noise, [&] { return uniform(rng); });
        hits += stepsHit(noise, lines).value_or(false) ? 1 : 0;
    }
    EXPECT_LT(hits, 6);

    // Silent or empty bands abstain; so do bands too small for a 3σ test.
    EXPECT_FALSE(stepsHit(std::vector<float>(24, 1e-5F), lines).has_value());
    EXPECT_FALSE(stepsHit(band, {}).has_value());
    EXPECT_FALSE(stepsHit(band, std::vector<int>{0, 1}).has_value());
}

TEST(CodecGridSteps, AacStepsFoundAtTheEncoderAlignment)
{
    const auto coded = mdctQuantised(kbdWindow(Block), 8.0, 211);
    const std::array<std::span<const float>, 1> channels{std::span<const float>{coded}};
    const auto reading = aacStepsAlignment(channels, Rate, MdctWindowShape::Kbd);
    ASSERT_TRUE(reading.has_value());
    EXPECT_EQ(reading->offset, 211);
    EXPECT_GT(reading->fraction, 0.6);
    EXPECT_LT(reading->baseline, 0.1);

    // The wrong window shape blurs the levels.
    const auto sine = aacStepsAlignment(channels, Rate, MdctWindowShape::Sine);
    ASSERT_TRUE(sine.has_value());
    EXPECT_LT(sine->fraction, reading->fraction);
}

TEST(CodecGridSteps, AacStepsSurviveALimiterThatFillsTheHoles)
{
    const auto coded = mdctQuantised(sineWindow(Block), 8.0, 40, 0.3);
    const std::array<std::span<const float>, 1> channels{std::span<const float>{coded}};
    const auto reading = aacStepsAlignment(channels, Rate, MdctWindowShape::Sine);
    ASSERT_TRUE(reading.has_value());
    EXPECT_EQ(reading->offset, 40);
    EXPECT_GT(reading->fraction - reading->baseline, 0.3);
}

TEST(CodecGridSteps, GenuineAudioHasNoSteps)
{
    const auto audio = genuine(8.0);
    const std::array<std::span<const float>, 1> channels{std::span<const float>{audio}};
    for(const auto shape : {MdctWindowShape::Kbd, MdctWindowShape::Sine, MdctWindowShape::Vorbis}) {
        const auto aac = aacStepsAlignment(channels, Rate, shape);
        ASSERT_TRUE(aac.has_value());
        EXPECT_LT(aac->fraction - aac->baseline, 0.1);
    }
    const auto mp3 = mp3StepsAlignment(channels, Rate);
    ASSERT_TRUE(mp3.has_value());
    EXPECT_LT(mp3->fraction - mp3->baseline, 0.1);
}

TEST(CodecGridSteps, StepsAbstain)
{
    const auto audio = genuine(8.0);
    const std::array<std::span<const float>, 1> channels{std::span<const float>{audio}};
    EXPECT_FALSE(aacStepsAlignment(channels, 96000, MdctWindowShape::Kbd).has_value());
    EXPECT_FALSE(aacStepsAlignment({}, Rate, MdctWindowShape::Kbd).has_value());
    EXPECT_FALSE(mp3StepsAlignment(channels, 22050).has_value());
    EXPECT_FALSE(mp3StepsAlignment({}, Rate).has_value());
    EXPECT_TRUE(mp3StepsAlignment(channels, 48000).has_value());
    EXPECT_TRUE(mp3StepsAlignment(channels, 32000).has_value());

    const auto shortAudio = genuine(0.05);
    const std::array<std::span<const float>, 1> tooShort{std::span<const float>{shortAudio}};
    EXPECT_FALSE(aacStepsAlignment(tooShort, Rate, MdctWindowShape::Kbd).has_value());
    EXPECT_FALSE(mp3StepsAlignment(tooShort, Rate).has_value());

    const std::vector<float> silence(static_cast<std::size_t>(8 * Rate), 0.0F);
    const std::array<std::span<const float>, 1> silent{std::span<const float>{silence}};
    EXPECT_FALSE(aacStepsAlignment(silent, Rate, MdctWindowShape::Kbd).has_value());
    EXPECT_FALSE(mp3StepsAlignment(silent, Rate).has_value());
}

TEST(CodecGridSteps, AnalyseReadsEveryStereoChannel)
{
    // Steps only in the left channel (L/R stereo); the mix blurs them.
    const auto coded = mdctQuantised(kbdWindow(Block), 8.0, 500);
    const auto other = genuine(8.0, 4);
    Excerpt excerpt;
    excerpt.left  = coded;
    excerpt.right = other;
    for(std::size_t i{0}; i < coded.size(); ++i) {
        excerpt.mono.push_back((coded[i] + other[i]) * 0.5F);
    }
    const auto stereo = analyse(excerpt, Rate);
    ASSERT_TRUE(stereo.aacSteps.has_value());
    EXPECT_GT(stereo.aacSteps->excess(), 0.4);
    const auto strongest = stereo.strongestSteps();
    ASSERT_TRUE(strongest.has_value());
    EXPECT_EQ(strongest->family, CodecFamily::Aac);

    const auto monoOnly = analyse(excerpt.mono, Rate);
    ASSERT_TRUE(monoOnly.aacSteps.has_value());
    EXPECT_LT(monoOnly.aacSteps->excess(), stereo.aacSteps->excess());
}

TEST(CodecGridSteps, StrongestStepsPicksTheLargestExcess)
{
    CodecGridAnalysis grid;
    EXPECT_FALSE(grid.strongestSteps().has_value());
    grid.aacSteps = CodecGridAnalysis::Steps{.fraction = 0.5, .baseline = 0.3};
    grid.mp3Steps = CodecGridAnalysis::Steps{.fraction = 0.4, .baseline = 0.05};
    ASSERT_TRUE(grid.strongestSteps().has_value());
    EXPECT_EQ(grid.strongestSteps()->family, CodecFamily::Mp3);
    EXPECT_NEAR(grid.strongestSteps()->steps.excess(), 0.35, 1e-12);
}

// ---- Real encoders (needs ffmpeg with libmp3lame / libvorbis) ----

class RealEncoderGrid : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if(QStandardPaths::findExecutable(u"ffmpeg"_s).isEmpty()) {
            GTEST_SKIP() << "ffmpeg not available";
        }
        ASSERT_TRUE(m_dir.isValid());
        m_source = m_dir.filePath(u"source.wav"_s);
        ASSERT_TRUE(ffmpeg({u"-f"_s, u"lavfi"_s, u"-i"_s,
                            u"anoisesrc=color=pink:amplitude=0.25:duration=12:seed=7[n];sine=f=440:d=12[a];"
                            u"sine=f=1250:d=12[b];[n][a][b]amix=inputs=3:normalize=0"_s,
                            u"-ar"_s, u"44100"_s, u"-ac"_s, u"2"_s, m_source}));
    }

    bool ffmpeg(const QStringList& args)
    {
        QProcess process;
        process.start(u"ffmpeg"_s, QStringList{u"-v"_s, u"error"_s, u"-y"_s} + args);
        return process.waitForFinished(120000) && process.exitStatus() == QProcess::NormalExit
            && process.exitCode() == 0;
    }

    //! Encodes the source with @p codecArgs and decodes it back to mono float.
    std::optional<std::vector<float>> roundTrip(const QStringList& codecArgs, const QString& extension)
    {
        const QString encoded = m_dir.filePath(u"encoded."_s + extension);
        if(!ffmpeg(QStringList{u"-i"_s, m_source} + codecArgs + QStringList{encoded})) {
            return {};
        }
        QProcess decode;
        decode.start(u"ffmpeg"_s, {u"-v"_s, u"error"_s, u"-i"_s, encoded, u"-ac"_s, u"1"_s, u"-ar"_s, u"44100"_s,
                                   u"-f"_s, u"f32le"_s, u"-"_s});
        if(!decode.waitForFinished(120000) || decode.exitCode() != 0) {
            return {};
        }
        const QByteArray raw = decode.readAllStandardOutput();
        std::vector<float> samples(static_cast<std::size_t>(raw.size()) / sizeof(float));
        std::memcpy(samples.data(), raw.constData(), samples.size() * sizeof(float));
        return samples;
    }

    QTemporaryDir m_dir;
    QString m_source;
};

TEST_F(RealEncoderGrid, LosslessSourceHasNoGrid)
{
    const auto audio = roundTrip({u"-c:a"_s, u"flac"_s}, u"flac"_s);
    ASSERT_TRUE(audio.has_value());
    const auto grid = analyse(*audio, Rate);
    ASSERT_TRUE(grid.strongest().has_value());
    EXPECT_LT(grid.strongest()->ratio, 1.6);
}

TEST_F(RealEncoderGrid, LameV0)
{
    const auto audio = roundTrip({u"-c:a"_s, u"libmp3lame"_s, u"-q:a"_s, u"0"_s}, u"mp3"_s);
    if(!audio) {
        GTEST_SKIP() << "ffmpeg without libmp3lame";
    }
    const auto grid = analyse(*audio, Rate);
    ASSERT_TRUE(grid.strongest().has_value());
    EXPECT_EQ(grid.strongest()->family, CodecFamily::Mp3);
    EXPECT_GT(grid.strongest()->ratio, 3.0);
}

TEST_F(RealEncoderGrid, FfmpegAac256)
{
    const auto audio = roundTrip({u"-c:a"_s, u"aac"_s, u"-b:a"_s, u"256k"_s}, u"m4a"_s);
    ASSERT_TRUE(audio.has_value());
    const auto grid = analyse(*audio, Rate);
    ASSERT_TRUE(grid.strongest().has_value());
    EXPECT_EQ(grid.strongest()->family, CodecFamily::Aac);
    EXPECT_GT(grid.strongest()->ratio, 3.0);
}

TEST_F(RealEncoderGrid, VorbisQ6)
{
    const auto audio = roundTrip({u"-c:a"_s, u"libvorbis"_s, u"-q:a"_s, u"6"_s}, u"ogg"_s);
    if(!audio) {
        GTEST_SKIP() << "ffmpeg without libvorbis";
    }
    const auto grid = analyse(*audio, Rate);
    ASSERT_TRUE(grid.vorbisRatio.has_value());
    EXPECT_GT(*grid.vorbisRatio, 3.0);
}

TEST_F(RealEncoderGrid, LimitedAac320KeepsItsSteps)
{
    const auto audio = roundTrip({u"-c:a"_s, u"aac"_s, u"-b:a"_s, u"320k"_s, u"-cutoff"_s, u"22000"_s, u"-af"_s,
                                  u"alimiter=limit=0.5:level=false"_s},
                                 u"m4a"_s);
    ASSERT_TRUE(audio.has_value());
    const auto grid = analyse(*audio, Rate);
    ASSERT_TRUE(grid.aacSteps.has_value());
    EXPECT_GT(grid.aacSteps->excess(), 0.3);
}

TEST_F(RealEncoderGrid, LameV0Steps)
{
    const auto audio = roundTrip({u"-c:a"_s, u"libmp3lame"_s, u"-q:a"_s, u"0"_s}, u"mp3"_s);
    if(!audio) {
        GTEST_SKIP() << "ffmpeg without libmp3lame";
    }
    const auto grid = analyse(*audio, Rate);
    ASSERT_TRUE(grid.mp3Steps.has_value());
    EXPECT_GT(grid.mp3Steps->excess(), 0.2);
    const auto lossless = roundTrip({u"-c:a"_s, u"flac"_s}, u"flac"_s);
    ASSERT_TRUE(lossless.has_value());
    const auto clean = analyse(*lossless, Rate);
    ASSERT_TRUE(clean.strongestSteps().has_value());
    EXPECT_LT(clean.strongestSteps()->steps.excess(), 0.1);
}

// ---- Excerpt collector ----

constexpr auto Chunk = static_cast<std::size_t>(ExcerptCollector::ChunkFrames);

//! @p chunks stereo chunks; chunk i has mono value values[i] (channels differ by ±0.01).
std::vector<float> chunks(std::initializer_list<float> values, std::size_t frames = Chunk)
{
    std::vector<float> data;
    for(const float value : values) {
        for(std::size_t f{0}; f < frames; ++f) {
            data.push_back(value - 0.01F);
            data.push_back(value + 0.01F);
        }
    }
    return data;
}

std::vector<float> chunkValues(const std::vector<float>& mono)
{
    std::vector<float> values;
    for(std::size_t i{0}; i < mono.size(); i += Chunk) {
        values.push_back(mono[i]);
    }
    return values;
}

TEST(ExcerptCollector, ChunkLengthKeepsEveryCodecAlignment)
{
    static_assert(ExcerptCollector::ChunkFrames % 576 == 0);
    static_assert(ExcerptCollector::ChunkFrames % 1024 == 0);
}

TEST(ExcerptCollector, PrefersUnclippedThenLoudChunks)
{
    ExcerptCollector collector{2, 2 * Chunk, Chunk};
    auto data = chunks({0.1F, 0.2F, 0.3F, 0.15F});
    data[2 * Chunk * 2 + 10] = 1.0F;  // one clipped sample in the loudest chunk (0.3)
    collector.add(data);
    // 0.3 is clipped; of the clean ones the two loudest are kept, in stream order.
    const auto excerpt = collector.excerpt().mono;
    ASSERT_EQ(excerpt.size(), 2 * Chunk);
    const auto values = chunkValues(excerpt);
    EXPECT_FLOAT_EQ(values[0], 0.2F);
    EXPECT_FLOAT_EQ(values[1], 0.15F);
}

TEST(ExcerptCollector, StereoKeepsBothChannels)
{
    ExcerptCollector collector{2, Chunk, Chunk};
    collector.add(chunks({0.4F}));
    const auto excerpt = collector.excerpt();
    ASSERT_EQ(excerpt.left.size(), Chunk);
    ASSERT_EQ(excerpt.right.size(), Chunk);
    EXPECT_FLOAT_EQ(excerpt.left.front(), 0.39F);
    EXPECT_FLOAT_EQ(excerpt.right.front(), 0.41F);
    EXPECT_FLOAT_EQ(excerpt.mono.front(), 0.4F);
}

TEST(ExcerptCollector, LeastClippedWhenEveryChunkClips)
{
    ExcerptCollector collector{1, Chunk, Chunk};
    std::vector<float> data(3 * Chunk, 0.5F);
    for(std::size_t i{0}; i < 30; ++i) {
        data[i]             = 1.0F;   // chunk 0: 30 clipped
        data[Chunk + i * 2] = -1.0F;  // chunk 1: 30 clipped
    }
    data[2 * Chunk] = 1.0F;  // chunk 2: one
    collector.add(data);
    const auto excerpt = collector.excerpt();
    ASSERT_EQ(excerpt.mono.size(), Chunk);
    EXPECT_FLOAT_EQ(excerpt.mono.front(), 1.0F);
    EXPECT_TRUE(excerpt.left.empty());  // mono streams keep no channel copies
    EXPECT_TRUE(excerpt.right.empty());
}

TEST(ExcerptCollector, RunsAfterDiscontinuities)
{
    ExcerptCollector collector{2, 4 * Chunk, Chunk};
    collector.add(chunks({0.1F}));
    collector.add(chunks({0.9F}, Chunk / 2));  // partial chunk: dropped at the discontinuity
    collector.markDiscontinuity();
    collector.add(chunks({0.2F, 0.3F}));
    collector.markDiscontinuity();
    collector.add(chunks({0.4F}));
    // The second run has the most chunks.
    const auto values = chunkValues(collector.excerpt().mono);
    ASSERT_EQ(values.size(), 2U);
    EXPECT_FLOAT_EQ(values[0], 0.2F);
    EXPECT_FLOAT_EQ(values[1], 0.3F);
}

TEST(ExcerptCollector, TooLittleAudioGivesNoExcerpt)
{
    ExcerptCollector collector{1, 10 * Chunk, 2 * Chunk};
    collector.add(std::vector<float>(Chunk + Chunk / 2, 0.1F));
    EXPECT_TRUE(collector.excerpt().mono.empty());
    collector.add(std::vector<float>(Chunk, 0.1F));
    EXPECT_EQ(collector.excerpt().mono.size(), 2 * Chunk);

    ExcerptCollector zeroChannels{0, Chunk, Chunk};  // treated as mono
    zeroChannels.add(std::vector<float>(Chunk, 0.1F));
    EXPECT_EQ(zeroChannels.excerpt().mono.size(), Chunk);
    EXPECT_TRUE(ExcerptCollector(2, Chunk, Chunk).excerpt().mono.empty());
}

TEST(ExcerptCollector, ClippedPassagesNoLongerHideTheGrid)
{
    // A grid that clips everywhere except a quieter first 6 s (overshooting decoded audio).
    auto coded = mdctCoded(kbdWindow(Block), 24.0, 300, 0.5);
    for(std::size_t i{static_cast<std::size_t>(6 * Rate)}; i < coded.size(); ++i) {
        coded[i] = std::clamp(coded[i] * 4.0F, -1.0F, 1.0F);
    }

    const auto whole = mdctAlignment(coded, Rate, MdctWindowShape::Kbd);
    ASSERT_TRUE(whole.has_value());

    ExcerptCollector collector{1, static_cast<uint64_t>(5 * Rate), static_cast<uint64_t>(4 * Rate)};
    collector.add(coded);
    const auto excerpt = collector.excerpt().mono;
    const auto selected = mdctAlignment(excerpt, Rate, MdctWindowShape::Kbd);
    ASSERT_TRUE(selected.has_value());
    EXPECT_GT(selected->ratio, 5.0);
    EXPECT_GT(selected->ratio, whole->ratio * 2.0);
    EXPECT_EQ(selected->offset, 300);  // chunk boundaries keep the alignment
}

} // namespace
} // namespace Fooyin::FakeBitrate::Grid
