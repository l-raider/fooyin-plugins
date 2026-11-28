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

// The benchmark's pipe framing: ffmpeg's output arrives in reads that need
// not end on a sample, let alone a frame.

#include "benchdecode.h"

#include <gtest/gtest.h>

#include <cstring>

namespace Fooyin::BpmAnalyzer::Bench {
namespace {

QByteArray floatsAsBytes(const std::vector<float>& values)
{
    return {reinterpret_cast<const char*>(values.data()), static_cast<qsizetype>(values.size() * sizeof(float))};
}

TEST(BenchDecode, KeepsWholeFramesAcrossReads)
{
    constexpr int Channels = 6;
    std::vector<float> samples(Channels * 100);
    for(std::size_t i{0}; i < samples.size(); ++i) {
        samples[i] = static_cast<float>(i);
    }
    const QByteArray bytes = floatsAsBytes(samples);

    // 4096-byte reads are not a multiple of a 24-byte frame; 7 is not even a sample.
    for(const qsizetype readSize : {qsizetype{4096}, qsizetype{7}, qsizetype{24}, qsizetype{1}}) {
        PcmFramer framer{Channels};
        std::vector<float> out;
        for(qsizetype pos{0}; pos < bytes.size(); pos += readSize) {
            const auto frames = framer.push(bytes.mid(pos, readSize));
            EXPECT_EQ(frames.size() % Channels, 0U);
            out.insert(out.end(), frames.begin(), frames.end());
        }
        EXPECT_EQ(out, samples) << "read size " << readSize;
        EXPECT_EQ(framer.pendingBytes(), 0);
    }
}

TEST(BenchDecode, HoldsBackAPartialFrame)
{
    PcmFramer framer{2};
    const QByteArray bytes = floatsAsBytes({1.0F, 2.0F, 3.0F});
    EXPECT_EQ(framer.push(bytes), (std::vector<float>{1.0F, 2.0F}));
    EXPECT_EQ(framer.pendingBytes(), 4);
}

TEST(BenchDecode, ParsesAlgorithmNames)
{
    EXPECT_EQ(algorithmsFromName(QStringLiteral("soundtouch")), (std::vector{BpmAlgorithm::SoundTouch}));
    EXPECT_EQ(algorithmsFromName(QStringLiteral("queenmary")), (std::vector{BpmAlgorithm::QueenMary}));
    EXPECT_EQ(algorithmsFromName(QStringLiteral("beatthis")), (std::vector{BpmAlgorithm::BeatThis}));
    EXPECT_EQ(algorithmsFromName(QStringLiteral("all")).size(), availableAlgorithms().size());
    EXPECT_TRUE(algorithmsFromName(QStringLiteral("nonsense")).empty());
}

} // namespace
} // namespace Fooyin::BpmAnalyzer::Bench
