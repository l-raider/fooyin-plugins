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

#include "analysis/encodertable.h"

#include <gtest/gtest.h>

#include <ranges>

namespace Fooyin::FakeBitrate {
namespace {

TEST(EncoderTable, ExactEdgeMatchesProfileFirst)
{
    const auto candidates = estimateSources(18600.0);
    ASSERT_FALSE(candidates.empty());
    EXPECT_EQ(candidates.front().profile->label, "MP3 192k");
    EXPECT_EQ(candidates.front().distanceHz, 0);
}

TEST(EncoderTable, CandidatesAreSortedByDistance)
{
    const auto candidates = estimateSources(19800.0);
    ASSERT_GE(candidates.size(), 2U);
    EXPECT_TRUE(std::ranges::is_sorted(candidates, {}, &SourceCandidate::distanceHz));
    for(const auto& candidate : candidates) {
        EXPECT_LE(candidate.distanceHz, candidate.profile->toleranceHz);
    }
}

TEST(EncoderTable, NoCandidateFarFromAnyEdge)
{
    EXPECT_TRUE(estimateSources(5000.0).empty());
    EXPECT_TRUE(estimateSources(21800.0).empty());
}

TEST(EncoderTable, ToleranceScaleWidensAndNarrows)
{
    // 18 950 Hz is 350 Hz from MP3 192k (tolerance 300) and 50 Hz from Vorbis q4.
    const auto normal = estimateSources(18950.0);
    const auto wide   = estimateSources(18950.0, 2.0);
    const auto narrow = estimateSources(18950.0, 0.1);
    EXPECT_GT(wide.size(), normal.size());
    EXPECT_TRUE(narrow.empty());
}

TEST(EncoderTable, OpusEdgeIsRecognised)
{
    const auto candidates = estimateSources(20010.0);
    const bool hasOpus    = std::ranges::any_of(
        candidates, [](const SourceCandidate& c) { return c.profile->family == CodecFamily::Opus; });
    EXPECT_TRUE(hasOpus);
}

TEST(EncoderTable, DescribeJoinsBestCandidates)
{
    const auto candidates = estimateSources(17200.0);
    ASSERT_GE(candidates.size(), 2U);
    const std::string description = describeSources(candidates, 2);
    EXPECT_NE(description.find(" / "), std::string::npos);
    EXPECT_EQ(describeSources(candidates, 1), std::string{candidates.front().profile->label});
    EXPECT_TRUE(describeSources({}).empty());
}

TEST(EncoderTable, ExpectedEdgeForDeclaredMp3Bitrate)
{
    EXPECT_EQ(expectedMinimumEdgeHz(CodecFamily::Mp3, 320), 20300);
    EXPECT_EQ(expectedMinimumEdgeHz(CodecFamily::Mp3, 128), 16100);
    // 5 % slack: a 122 kbps average still counts as 128 kbps class.
    EXPECT_EQ(expectedMinimumEdgeHz(CodecFamily::Mp3, 122), 16100);
    // Below the table
    EXPECT_FALSE(expectedMinimumEdgeHz(CodecFamily::Mp3, 32).has_value());
    EXPECT_FALSE(expectedMinimumEdgeHz(CodecFamily::Mp3, 0).has_value());
}

TEST(EncoderTable, ExpectedAacEdgeUsesMostAggressiveEncoder)
{
    // FDK cuts lower than FFmpeg at 128k; the expectation must not accuse FDK.
    EXPECT_EQ(expectedMinimumEdgeHz(CodecFamily::Aac, 128), 15500);
    EXPECT_EQ(expectedMinimumEdgeHz(CodecFamily::Aac, 256), 20000);
}

TEST(EncoderTable, EstimateTrueBitrate)
{
    EXPECT_EQ(estimateTrueKbps(CodecFamily::Mp3, 16150.0), 128);
    EXPECT_EQ(estimateTrueKbps(CodecFamily::Mp3, 20300.0), 320);
    EXPECT_EQ(estimateTrueKbps(CodecFamily::Vorbis, 17200.0), 112);
    EXPECT_FALSE(estimateTrueKbps(CodecFamily::Mp3, 9000.0).has_value());
}

TEST(EncoderTable, CodecFamilyFromFooyinNames)
{
    EXPECT_EQ(codecFamilyFromName("MP3"), CodecFamily::Mp3);
    EXPECT_EQ(codecFamilyFromName("MPEG-1 Layer 3"), CodecFamily::Mp3);
    EXPECT_EQ(codecFamilyFromName("AAC"), CodecFamily::Aac);
    EXPECT_EQ(codecFamilyFromName("aac (mp4a)"), CodecFamily::Aac);
    EXPECT_EQ(codecFamilyFromName("Vorbis"), CodecFamily::Vorbis);
    EXPECT_EQ(codecFamilyFromName("Opus"), CodecFamily::Opus);
    EXPECT_FALSE(codecFamilyFromName("FLAC").has_value());
    EXPECT_FALSE(codecFamilyFromName("").has_value());
}

} // namespace
} // namespace Fooyin::FakeBitrate
