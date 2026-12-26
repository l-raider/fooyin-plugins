/*
 * Fooyin Genre Tagger Plugin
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

// The spectrogram and the model's output, compared with Essentia's.

#include "analysis/effnetclassifier.h"
#include "analysis/scoreaverage.h"
#include "audio/patchextractor.h"
#include "genre/genres.h"
#include "rules/moods.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {
namespace {

template <typename T>
std::vector<T> load(const QString& name)
{
    QFile file{QStringLiteral(GENRETAGGER_TEST_SOURCE_DIR "/data/essentia/") + name};
    EXPECT_TRUE(file.open(QIODevice::ReadOnly)) << name.toStdString();
    const QByteArray bytes = file.readAll();
    std::vector<T> values(static_cast<size_t>(bytes.size()) / sizeof(T));
    std::memcpy(values.data(), bytes.constData(), values.size() * sizeof(T));
    return values;
}

struct Clip
{
    std::vector<float> samples;
    int sampleRate;
    int channels;
};

Clip clip(const QString& name)
{
    if(name == "clip16k_a"_L1) {
        return {.samples = load<float>(u"clip16k_a.f32"_s), .sampleRate = 16000, .channels = 1};
    }
    std::vector<float> samples;
    for(const int16_t sample : load<int16_t>(u"clip44k_b.s16"_s)) {
        samples.push_back(static_cast<float>(sample) / 32768.0F);
    }
    return {.samples = samples, .sampleRate = 44100, .channels = 2};
}

float largestDifference(const std::vector<float>& a, const std::vector<float>& b)
{
    EXPECT_EQ(a.size(), b.size());
    float largest{0.0F};
    for(size_t i{0}; i < std::min(a.size(), b.size()); ++i) {
        largest = std::max(largest, std::abs(a[i] - b[i]));
    }
    return largest;
}

//! The patches of @p clip, passed in blocks of @p blockFrames frames.
std::vector<float> patchesOf(const Clip& clip, size_t blockFrames)
{
    std::vector<float> patches;
    PatchExtractor extractor{clip.sampleRate, [&patches](std::span<const float> patch) {
                                 patches.insert(patches.end(), patch.begin(), patch.end());
                             }};
    const size_t block = blockFrames * static_cast<size_t>(clip.channels);
    for(size_t start{0}; start < clip.samples.size(); start += block) {
        extractor.addSamples(std::span{clip.samples}.subspan(start, std::min(block, clip.samples.size() - start)),
                             clip.channels);
    }
    extractor.finish();
    return patches;
}

class AudioInputTest : public ::testing::TestWithParam<const char*>
{ };

TEST_P(AudioInputTest, SpectrogramMatchesEssentia)
{
    const QString name   = QString::fromLatin1(GetParam());
    const Clip audio     = clip(name);
    const auto reference = load<float>(name + u".mel.f32"_s);

    std::vector<float> mono;
    Resampler resampler{audio.sampleRate};
    resampler.add(audio.samples, audio.channels, mono);
    resampler.finish(mono);
    std::vector<float> frames;
    const auto sink = [&frames](const MelSpectrogram::Frame& frame) {
        frames.insert(frames.end(), frame.begin(), frame.end());
    };
    MelSpectrogram spectrogram;
    spectrogram.add(mono, sink);
    spectrogram.finish(sink);
    EXPECT_LT(largestDifference(frames, reference), 2e-3F);
}

TEST_P(AudioInputTest, BlockSizeDoesNotMatter)
{
    const Clip audio = clip(QString::fromLatin1(GetParam()));
    const auto whole = patchesOf(audio, audio.samples.size());
    EXPECT_EQ(whole.size(), 5 * PatchSize);
    EXPECT_EQ(patchesOf(audio, 1000), whole);
    EXPECT_EQ(patchesOf(audio, 7), whole);
}

//! Where the real models are, if they were downloaded: GENRETAGGER_MODELS or fooyin's data folder.
QString modelDirectory()
{
    const QString path = qEnvironmentVariable("GENRETAGGER_MODELS",
                                              QDir::homePath() + u"/.local/share/fooyin/genretagger/models"_s);
    const auto exists  = [&path](const char* file) { return QFile::exists(QDir{path}.filePath(QString::fromLatin1(file))); };
    return exists(EffnetFile) && exists(JamendoFile) ? path : QString{};
}

TEST_P(AudioInputTest, StyleScoresMatchEssentia)
{
    const QString models = modelDirectory();
    if(models.isEmpty()) {
        GTEST_SKIP() << "Discogs-EffNet is not downloaded";
    }
    const QString name = QString::fromLatin1(GetParam());
    EffnetClassifier classifier{models, 2};
    const auto scores = classifier.classify(patchesOf(clip(name), 4096), false);
    EXPECT_LT(largestDifference(scores.styles, load<float>(name + u".act_allpatches.f32"_s)), 2e-3F);
    EXPECT_EQ(scores.tags.size(), 5 * JamendoTagCount);
    EXPECT_TRUE(std::ranges::all_of(scores.tags, [](float score) { return score >= 0.0F && score <= 1.0F; }));
    EXPECT_TRUE(scores.moods.empty());
}

INSTANTIATE_TEST_SUITE_P(Clips, AudioInputTest, ::testing::Values("clip16k_a", "clip44k_b"),
                         [](const ::testing::TestParamInfo<const char*>& info) { return std::string{info.param}; });

TEST(EffnetClassifier, GivesOneScorePerMood)
{
    const QString models = modelDirectory();
    if(models.isEmpty()) {
        GTEST_SKIP() << "Discogs-EffNet is not downloaded";
    }
    EffnetClassifier classifier{models, 1};
    const auto scores = classifier.classify(patchesOf(clip(u"clip44k_b"_s), 4096), true);
    ASSERT_EQ(scores.moods.size(), 5 * BasicMoods.size());
    EXPECT_TRUE(std::ranges::all_of(scores.moods, [](float score) { return score >= 0.0F && score <= 1.0F; }));
}

TEST(EffnetClassifier, MissingModelsAreExceptions)
{
    EffnetClassifier classifier{u"/nonexistent"_s, 1};
    const std::vector<float> patch(PatchSize);
    EXPECT_THROW((void)classifier.classify(patch, false), std::exception);
    EXPECT_NO_THROW((void)classifier.classify({}, false));
}

TEST(PatchExtractor, ShortAudioGivesNoPatch)
{
    const Clip shortClip{.samples = std::vector<float>(30000, 0.1F), .sampleRate = 16000, .channels = 1};
    EXPECT_TRUE(patchesOf(shortClip, 1000).empty());
    EXPECT_TRUE(patchesOf({.samples = {}, .sampleRate = 44100, .channels = 2}, 1000).empty());
}

// Values 1, 2, 3… as the style scores of patches that are silent where @p loud is 0.
TEST(ScoreAverage, IgnoresSilenceAtBothEnds)
{
    const auto average = [](const std::vector<int>& loud, size_t batch) {
        ScoreAverage sums;
        for(size_t start{0}; start < loud.size(); start += batch) {
            std::vector<float> patches;
            PatchScores scores;
            for(size_t i{start}; i < std::min(start + batch, loud.size()); ++i) {
                patches.insert(patches.end(), PatchSize, loud[i] ? 1.0F : 0.0F);
                scores.styles.push_back(static_cast<float>(i + 1));
                scores.tags.push_back(static_cast<float>(i + 1) * 2.0F);
                scores.moods.push_back(0.5F);
            }
            sums.add(patches, scores);
        }
        if(!sums.hasSound()) {
            return -1.0F;
        }
        EXPECT_FLOAT_EQ(sums.result().tags.at(0), 2.0F * sums.result().styles.at(0));
        return sums.result().styles.at(0);
    };
    for(const size_t batch : {1, 2, 64}) {
        EXPECT_FLOAT_EQ(average({0, 0, 1, 1, 0}, batch), 3.5F);
        EXPECT_FLOAT_EQ(average({0, 1, 0, 0, 1, 0, 0}, batch), 3.5F) << "silence in between counts";
        EXPECT_FLOAT_EQ(average({0, 0, 0}, batch), -1.0F);
    }
}

} // namespace
} // namespace Fooyin::GenreTagger
