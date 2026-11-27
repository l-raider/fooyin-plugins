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
    const auto candidates = estimateSources(18740.0);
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
    // 19 150 Hz: 200 Hz from AAC 192k (FFmpeg), 410 Hz from MP3 192k (tolerance 250).
    const auto normal = estimateSources(19150.0);
    const auto wide   = estimateSources(19150.0, 2.0);
    const auto narrow = estimateSources(19150.0, 0.1);
    EXPECT_GT(wide.size(), normal.size());
    EXPECT_TRUE(narrow.empty());
}

TEST(EncoderTable, OpusEdgeIsRecognised)
{
    const auto candidates = estimateSources(20070.0);
    const bool hasOpus    = std::ranges::any_of(
        candidates, [](const SourceCandidate& c) { return c.profile->family == CodecFamily::Opus; });
    EXPECT_TRUE(hasOpus);
}

TEST(EncoderTable, DescribeJoinsBestCandidates)
{
    const auto candidates = estimateSources(17285.0);
    ASSERT_GE(candidates.size(), 2U);
    const std::string description = describeSources(candidates, 2);
    EXPECT_NE(description.find(" / "), std::string::npos);
    EXPECT_EQ(describeSources(candidates, 1), std::string{candidates.front().profile->label});
    EXPECT_TRUE(describeSources({}).empty());
}

TEST(EncoderTable, ExpectedEdgeForDeclaredMp3Bitrate)
{
    EXPECT_EQ(expectedMinimumEdgeHz(CodecFamily::Mp3, 320), 20100);
    EXPECT_EQ(expectedMinimumEdgeHz(CodecFamily::Mp3, 128), 16620);
    // 5 % slack: a 122 kbps average still counts as 128 kbps class.
    EXPECT_EQ(expectedMinimumEdgeHz(CodecFamily::Mp3, 122), 16620);
    // VBR averages never define the class (V5 averages 130 kbps).
    EXPECT_EQ(expectedMinimumEdgeHz(CodecFamily::Mp3, 133), 16620);
    // Below the table
    EXPECT_FALSE(expectedMinimumEdgeHz(CodecFamily::Mp3, 32).has_value());
    EXPECT_FALSE(expectedMinimumEdgeHz(CodecFamily::Mp3, 0).has_value());
}

TEST(EncoderTable, ExpectedAacEdgeUsesMostAggressiveEncoder)
{
    // FDK cuts lower than FFmpeg at 128k; the expectation must not accuse FDK.
    EXPECT_EQ(expectedMinimumEdgeHz(CodecFamily::Aac, 128), 15540);
    // FDK keeps ~17 kHz at 256k
    EXPECT_EQ(expectedMinimumEdgeHz(CodecFamily::Aac, 256), 17050);
}

TEST(EncoderTable, EstimateTrueBitrate)
{
    EXPECT_EQ(estimateTrueKbps(CodecFamily::Mp3, 16645.0), 128);
    EXPECT_EQ(estimateTrueKbps(CodecFamily::Mp3, 20150.0), 320);
    EXPECT_EQ(estimateTrueKbps(CodecFamily::Vorbis, 17280.0), 112);
    EXPECT_FALSE(estimateTrueKbps(CodecFamily::Mp3, 9000.0).has_value());
    // 16.18 kHz is 440 Hz below MP3 128k: outside 1×, inside 2× tolerance.
    EXPECT_FALSE(estimateTrueKbps(CodecFamily::Mp3, 16180.0).has_value());
    EXPECT_EQ(estimateTrueKbps(CodecFamily::Mp3, 16180.0, 2.0), 128);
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

TEST(EncoderTable, CodecFamilyNames)
{
    EXPECT_EQ(codecFamilyName(CodecFamily::Mp3), "MP3");
    EXPECT_EQ(codecFamilyName(CodecFamily::Aac), "AAC");
    EXPECT_EQ(codecFamilyName(CodecFamily::Vorbis), "Vorbis");
    EXPECT_EQ(codecFamilyName(CodecFamily::Opus), "Opus");
    EXPECT_TRUE(codecFamilyName(static_cast<CodecFamily>(99)).empty());
}

TEST(EncoderTable, GridSourceDescription)
{
    // Wall candidates of the grid's family win.
    const auto mixed = estimateSources(20090.0);  // MP3 320k and Opus
    EXPECT_EQ(describeGridSource(CodecFamily::Mp3, mixed, true), "MP3 320k");
    EXPECT_EQ(describeGridSource(CodecFamily::Opus, mixed, true), "Opus");
    EXPECT_EQ(describeGridSource(CodecFamily::Aac, mixed, true), "AAC 256k");
    // A wall that matches no profile of that family: just the family.
    EXPECT_EQ(describeGridSource(CodecFamily::Aac, estimateSources(11170.0), true), "AAC");
    // No wall: the encoders that keep the whole band.
    EXPECT_EQ(describeGridSource(CodecFamily::Mp3, {}, false), "MP3 V0 / no lowpass");
    EXPECT_EQ(describeGridSource(CodecFamily::Aac, {}, false), "AAC 256k+ / no lowpass");
    EXPECT_EQ(describeGridSource(CodecFamily::Vorbis, {}, false), "Vorbis q6+ / no lowpass");
    EXPECT_EQ(describeGridSource(CodecFamily::Opus, {}, false), "Opus");
}

} // namespace
} // namespace Fooyin::FakeBitrate
