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

#include "ui/verdicttext.h"

#include <gtest/gtest.h>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {
namespace {

TrackResult transcode()
{
    TrackResult result;
    result.status                    = TrackResult::Status::Analysed;
    result.analysis.verdict          = LosslessVerdict::LikelyTranscode;
    result.analysis.confidence       = 85;
    result.analysis.cutoffHz         = 19640.0;
    result.analysis.wall             = WallFeatures{.cutoffHz = 19640.0, .contrastDb = 33.4};
    result.analysis.sourceEstimate   = "MP3 256k / AAC 256k";
    result.analysis.reasons          = {{.kind = ReasonKind::WallFound, .a = 19640.0, .b = 33.4},
                                        {.kind = ReasonKind::MatchesEncoder, .text = "MP3 256k"}};
    return result;
}

TEST(VerdictText, EveryVerdictHasText)
{
    for(int v{0}; v <= static_cast<int>(LosslessVerdict::NotChecked); ++v) {
        EXPECT_FALSE(verdictText(static_cast<LosslessVerdict>(v)).isEmpty()) << v;
    }
    EXPECT_TRUE(hiresText(HiResVerdict::NotApplicable).isEmpty());
    for(int v{1}; v <= static_cast<int>(HiResVerdict::Limited); ++v) {
        EXPECT_FALSE(hiresText(static_cast<HiResVerdict>(v)).isEmpty()) << v;
    }
}

TEST(VerdictText, SeverityMapping)
{
    using enum LosslessVerdict;
    EXPECT_EQ(verdictSeverity(LikelyTranscode, HiResVerdict::NotApplicable), Severity::Critical);
    EXPECT_EQ(verdictSeverity(FakeBitrate, HiResVerdict::NotApplicable), Severity::Critical);
    EXPECT_EQ(verdictSeverity(Uncertain, HiResVerdict::NotApplicable), Severity::Warning);
    EXPECT_EQ(verdictSeverity(Genuine, HiResVerdict::Upsampled), Severity::Serious);
    EXPECT_EQ(verdictSeverity(Genuine, HiResVerdict::Genuine), Severity::Good);
    EXPECT_EQ(verdictSeverity(Genuine, HiResVerdict::Limited), Severity::Good);
    EXPECT_EQ(verdictSeverity(ConsistentLossy, HiResVerdict::NotApplicable), Severity::Good);
    EXPECT_EQ(verdictSeverity(Inconclusive, HiResVerdict::NotApplicable), Severity::Neutral);
    EXPECT_EQ(verdictSeverity(Inconclusive, HiResVerdict::Upsampled), Severity::Serious);
    EXPECT_EQ(verdictSeverity(NotChecked, HiResVerdict::PaddedBitDepth), Severity::Serious);
    EXPECT_EQ(verdictSeverity(NotChecked, HiResVerdict::Genuine), Severity::Neutral);
    for(int s{0}; s <= static_cast<int>(Severity::Neutral); ++s) {
        EXPECT_TRUE(severityColour(static_cast<Severity>(s)).isValid());
        EXPECT_FALSE(severityIcon(static_cast<Severity>(s)).isNull());
    }
    // Cached
    EXPECT_EQ(severityIcon(Severity::Good).cacheKey(), severityIcon(Severity::Good).cacheKey());
}

TEST(VerdictText, CombinedText)
{
    TrackResult result = transcode();
    EXPECT_EQ(combinedVerdictText(result), u"Likely transcode"_s);
    result.analysis.verdict = LosslessVerdict::Genuine;
    result.analysis.hires   = HiResVerdict::Upsampled;
    EXPECT_EQ(combinedVerdictText(result), u"Genuine · Upsampled"_s);
    result.status = TrackResult::Status::Skipped;
    EXPECT_EQ(combinedVerdictText(result), u"Skipped"_s);
    result.status = TrackResult::Status::Error;
    EXPECT_EQ(combinedVerdictText(result), u"Error"_s);
    result.status = TrackResult::Status::Cancelled;
    EXPECT_EQ(combinedVerdictText(result), u"Cancelled"_s);
}

TEST(VerdictText, EveryReasonHasText)
{
    for(int k{0}; k <= static_cast<int>(ReasonKind::PartialBits); ++k) {
        const Reason reason{.kind = static_cast<ReasonKind>(k), .a = 1.0, .b = 2.0, .c = 128.0, .text = "X"};
        EXPECT_FALSE(reasonText(reason).isEmpty()) << k;
    }
    EXPECT_NE(reasonText({.kind = ReasonKind::LossyCutoffExpected, .a = 0.0}),
              reasonText({.kind = ReasonKind::LossyCutoffExpected, .a = 16000.0}));
    EXPECT_NE(reasonText({.kind = ReasonKind::LossyCutoffTooLow, .a = 1.0, .b = 2.0, .c = 0.0}),
              reasonText({.kind = ReasonKind::LossyCutoffTooLow, .a = 1.0, .b = 2.0, .c = 128.0}));
    EXPECT_TRUE(reasonText({.kind = ReasonKind::ConsistentSegments, .a = 0.95, .b = 20}).contains(u"95%"_s));

    const QString strongGrid = reasonText({.kind = ReasonKind::CodecGrid, .a = 5.43, .b = 1.0, .text = "MP3"});
    const QString reviewGrid = reasonText({.kind = ReasonKind::CodecGrid, .a = 2.4, .b = 0.0, .text = "AAC"});
    EXPECT_TRUE(strongGrid.contains(u"MP3"_s));
    EXPECT_TRUE(strongGrid.contains(u"5.4"_s));
    EXPECT_TRUE(reviewGrid.startsWith(u"Possible AAC"_s));
    EXPECT_TRUE(reasonText({.kind = ReasonKind::NoCodecGrid, .a = 1.27}).contains(u"1.3×"_s));

    const QString strongSteps
        = reasonText({.kind = ReasonKind::QuantizerSteps, .a = 0.62, .b = 0.031, .c = 1.0, .text = "AAC"});
    EXPECT_TRUE(strongSteps.startsWith(u"AAC quantizer steps found"_s));
    EXPECT_TRUE(strongSteps.contains(u"62%"_s));
    EXPECT_TRUE(strongSteps.contains(u"3%"_s));
    EXPECT_TRUE(reasonText({.kind = ReasonKind::QuantizerSteps, .a = 0.2, .b = 0.05, .c = 0.0, .text = "MP3"})
                    .startsWith(u"Possible MP3 quantizer steps"_s));

    const QString strongModel
        = reasonText({.kind = ReasonKind::Classifier, .a = 0.99991, .b = 163.4, .c = 2.0, .text = "Opus"});
    EXPECT_TRUE(strongModel.contains(u"Opus transcode"_s));
    EXPECT_TRUE(strongModel.contains(u">99.9%"_s));
    EXPECT_TRUE(strongModel.contains(u"163 kbps"_s));
    EXPECT_TRUE(reasonText({.kind = ReasonKind::Classifier, .a = 0.934, .c = 1.0, .text = "MP2"})
                    .contains(u"suggests a MP2 transcode (93.4%"_s));
    EXPECT_TRUE(reasonText({.kind = ReasonKind::Classifier, .a = 0.0001, .c = 0.0, .text = "AAC"})
                    .contains(u"no transcode (<0.1%"_s));

    const QString lowBitrate = reasonText({.kind = ReasonKind::ClassifierBitrate, .a = 147.6, .b = 320.0, .c = 1.0});
    EXPECT_TRUE(lowBitrate.contains(u"about 148 kbps, far below the declared 320 kbps"_s));
    EXPECT_TRUE(reasonText({.kind = ReasonKind::ClassifierBitrate, .a = 310.0, .b = 320.0, .c = 0.0})
                    .contains(u"consistent with the declared 320 kbps"_s));
    EXPECT_TRUE(reasonText({.kind = ReasonKind::NoCodecTraces, .a = 15400.0}).contains(u"band-limited master"_s));
    EXPECT_TRUE(reasonText({.kind = ReasonKind::BitrateContradictsCutoff, .a = 301.2, .b = 320.0})
                    .contains(u"about 301 kbps, close to the declared 320 kbps"_s));
    EXPECT_TRUE(reasonText({.kind = ReasonKind::PartialBits, .a = 20.0, .b = 24.0}).startsWith(u"20 of 24 bits"_s));
}

TEST(VerdictText, Tooltip)
{
    TrackResult result = transcode();
    const QString tip  = verdictTooltip(result);
    EXPECT_TRUE(tip.contains(u"Likely transcode"_s));
    EXPECT_TRUE(tip.contains(u"85%"_s));
    EXPECT_TRUE(tip.contains(u"<li>"_s));

    result.status = TrackResult::Status::Error;
    result.error  = u"No decoder <available>"_s;
    EXPECT_TRUE(verdictTooltip(result).contains(u"&lt;available&gt;"_s));

    result.status    = TrackResult::Status::Skipped;
    result.storedTag = u"Genuine"_s;
    EXPECT_TRUE(verdictTooltip(result).contains(u"Genuine"_s));
}

TEST(VerdictText, CutoffLabel)
{
    EXPECT_EQ(cutoffLabel(transcode().analysis), u"cutoff 19.64 kHz · −33 dB wall · ≈MP3 256k / AAC 256k"_s);
    EXPECT_TRUE(cutoffLabel(AnalysisResult{}).isEmpty());
}

TEST(VerdictText, TagValues)
{
    TrackResult result = transcode();
    EXPECT_EQ(formatTagValue(u"%summary%"_s, result), u"Likely transcode (19.64 kHz, ≈MP3 256k / AAC 256k)"_s);
    EXPECT_EQ(formatTagValue(u"%verdict%|%cutoff%|%confidence%"_s, result), u"Likely transcode|19.64 kHz|85"_s);

    result.analysis.verdict       = LosslessVerdict::FakeBitrate;
    result.analysis.estimatedKbps = 128;
    EXPECT_EQ(formatTagValue(u"%summary%"_s, result), u"Fake bitrate (19.64 kHz, ≈128 kbps)"_s);

    TrackResult genuine;
    genuine.status           = TrackResult::Status::Analysed;
    genuine.analysis.verdict = LosslessVerdict::Genuine;
    EXPECT_EQ(formatTagValue(u"%summary%"_s, genuine), u"Genuine"_s);
    EXPECT_EQ(formatTagValue(u"%cutoff%"_s, genuine), u"full band"_s);

    TrackResult inconclusive;
    inconclusive.analysis.verdict = LosslessVerdict::Inconclusive;
    EXPECT_EQ(formatTagValue(u"%verdict% %cutoff%"_s, inconclusive), u"Inconclusive"_s);

    genuine.analysis.hires         = HiResVerdict::Upsampled;
    genuine.analysis.upsampledFrom = 44100;
    EXPECT_EQ(formatTagValue(u"%summary%"_s, genuine), u"Genuine; Upsampled from 44.1 kHz"_s);
    EXPECT_EQ(formatTagValue(u" %hires% "_s, genuine), u"Upsampled"_s);
}

} // namespace
} // namespace Fooyin::FakeBitrate
