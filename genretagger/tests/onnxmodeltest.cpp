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

// ONNX Runtime loaded at run time, with small made-up models.

#include "onnx/onnxmodel.h"
#include "onnx/onnxruntimelibrary.h"

#include <gtest/gtest.h>

#include <QFileInfo>

#include <array>
#include <cmath>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {
namespace {

QString data(const QString& name)
{
    return QStringLiteral(GENRETAGGER_TEST_SOURCE_DIR "/data/") + name;
}

TEST(OnnxRuntime, IsLookedUpNextToTheCode)
{
    EXPECT_EQ(onnxRuntimePath(), QStringLiteral(GENRETAGGER_TEST_BINARY_DIR "/onnxruntime/libonnxruntime.so"));
    EXPECT_TRUE(QFileInfo::exists(onnxRuntimePath()));
    EXPECT_EQ(&onnxRuntimeApi(), &onnxRuntimeApi());
}

// embeddings = mean over the frames of bands 0..8, activations = sigmoid(embeddings · W).
TEST(OnnxModel, RunsABatch)
{
    OnnxModel model{data(u"tiny-effnet-dynamic.onnx"_s), "melspectrogram", {"embeddings", "activations"}, 2};
    std::vector<float> patches(static_cast<size_t>(3 * 128 * 96));
    for(size_t i{0}; i < patches.size(); ++i) {
        patches[i] = static_cast<float>(i / (128 * 96)) + static_cast<float>(i % 96);
    }
    const auto result
        = model.run(patches, std::array<int64_t, 3>{3, 128, 96}, std::array<size_t, 2>{8, 4});
    ASSERT_EQ(result.size(), 2);
    ASSERT_EQ(result[0].size(), 3 * 8);
    ASSERT_EQ(result[1].size(), 3 * 4);
    EXPECT_NEAR(result[0][0], 0.0, 1e-4);
    EXPECT_NEAR(result[0][7], 7.0, 1e-4);
    EXPECT_NEAR(result[0][2 * 8 + 1], 3.0, 1e-4);
    for(const float score : result[1]) {
        EXPECT_GE(score, 0.0F);
        EXPECT_LE(score, 1.0F);
    }
}

TEST(OnnxModel, ReportsProblemsAsExceptions)
{
    const auto load = [](const QString& name) {
        return OnnxModel{data(name), "melspectrogram", {"embeddings"}, 1};
    };
    EXPECT_THROW((void)load(u"missing.onnx"_s), std::exception);
    EXPECT_THROW((void)load(u"not-a-model.onnx"_s), std::exception);

    auto model = load(u"tiny-effnet-dynamic.onnx"_s);
    const std::vector<float> patch(static_cast<size_t>(128 * 96));
    constexpr std::array<int64_t, 3> Shape{1, 128, 96};
    EXPECT_THROW((void)model.run(patch, Shape, std::array<size_t, 1>{1280}), std::exception) << "wrong width";
    EXPECT_THROW((void)model.run(patch, std::array<int64_t, 3>{2, 128, 96}, std::array<size_t, 1>{8}), std::exception);
    EXPECT_NO_THROW((void)model.run(patch, Shape, std::array<size_t, 1>{8}));
}

} // namespace
} // namespace Fooyin::GenreTagger
