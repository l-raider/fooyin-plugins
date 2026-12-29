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

#include "verdict.h"

#include <algorithm>
#include <cmath>

namespace Fooyin::FakeBitrate {

namespace {

// Lossy material from 44.1/48 kHz sources: judge walls against the CD band
// even inside hi-res containers.
constexpr double AudioBandNyquist = 22050.0;

constexpr int GenuineMaxConfidence    = 95;
constexpr int GenuineMinConfidence    = 50;
constexpr int BandLimitedConfidence   = 65;
constexpr int SlopeConfidence         = 70;
constexpr int ConsistentLossyConf     = 80;
constexpr int DisputedCutoffConfidence = 45;

struct GridEvidence
{
    std::optional<CodecFamily> family;  ///< Set when either test reaches review level
    std::optional<double> ratio;        ///< Strongest hole reading, when measured
    std::optional<CodecGridAnalysis::StrongestSteps> steps;  ///< Strongest step reading, when measured
    bool holesReview{false};
    bool holesStrong{false};
    bool stepsReview{false};
    bool stepsStrong{false};
    bool review{false};
    bool strong{false};
};

GridEvidence gridEvidence(const VerdictInputs& in, const DetectorParams& params)
{
    GridEvidence evidence;
    if(!in.stream.lossless || !in.grid.measured) {
        return evidence;
    }
    if(const auto strongest = in.grid.strongest()) {
        evidence.ratio       = strongest->ratio;
        evidence.holesReview = strongest->ratio >= params.gridReviewRatio;
        evidence.holesStrong = strongest->ratio >= params.gridStrongRatio;
        if(evidence.holesReview) {
            evidence.family = strongest->family;  // holes also tell Vorbis from AAC
        }
    }
    if(const auto steps = in.grid.strongestSteps()) {
        evidence.steps       = steps;
        evidence.stepsReview = steps->steps.excess() >= params.stepsReviewExcess;
        evidence.stepsStrong = steps->steps.excess() >= params.stepsStrongExcess;
        if(evidence.stepsReview && !evidence.holesReview) {
            evidence.family = steps->family;
        }
    }
    evidence.review = evidence.holesReview || evidence.stepsReview;
    evidence.strong = evidence.holesStrong || evidence.stepsStrong;
    return evidence;
}

void addGridReason(const GridEvidence& grid, AnalysisResult& result)
{
    if(grid.holesReview) {
        result.reasons.push_back({.kind = ReasonKind::CodecGrid,
                                  .a    = *grid.ratio,
                                  .b    = grid.holesStrong ? 1.0 : 0.0,
                                  .text = std::string{codecFamilyName(*grid.family)}});
    }
    if(grid.stepsReview) {
        result.reasons.push_back({.kind = ReasonKind::QuantizerSteps,
                                  .a    = grid.steps->steps.fraction,
                                  .b    = grid.steps->steps.baseline,
                                  .c    = grid.stepsStrong ? 1.0 : 0.0,
                                  .text = std::string{codecFamilyName(grid.steps->family)}});
    }
    if(!grid.review && grid.ratio) {
        result.reasons.push_back({.kind = ReasonKind::NoCodecGrid, .a = *grid.ratio});
    }
}

//! Confidence of a conviction resting on the codec grid alone.
int gridOnlyConfidence(const GridEvidence& grid)
{
    int confidence{0};
    if(grid.holesStrong) {
        confidence = std::clamp(static_cast<int>(std::lround(70.0 + 5.0 * *grid.ratio)), 80, 95);
    }
    if(grid.stepsStrong) {
        const double excess = grid.steps->steps.excess();
        confidence = std::max(confidence, std::clamp(static_cast<int>(std::lround(70.0 + 50.0 * excess)), 80, 95));
    }
    return confidence;
}

struct ClassifierEvidence
{
    std::optional<ClassifierReading> reading;
    bool support{false};  ///< Counts as an evidence family
    bool strong{false};   ///< Convicts a full-band file alone
};

ClassifierEvidence classifierEvidence(const VerdictInputs& in, const DetectorParams& params)
{
    ClassifierEvidence evidence;
    if(!in.stream.lossless || !in.classifier) {
        return evidence;
    }
    evidence.reading = in.classifier;
    evidence.support = in.classifier->probability >= params.classifierSupport;
    evidence.strong  = in.classifier->probability >= params.classifierStrong;
    return evidence;
}

void addClassifierReason(const ClassifierEvidence& classifier, AnalysisResult& result)
{
    if(!classifier.reading) {
        return;
    }
    result.reasons.push_back({.kind = ReasonKind::Classifier,
                              .a    = classifier.reading->probability,
                              .b    = classifier.reading->bitrateKbps,
                              .c    = classifier.strong ? 2.0 : classifier.support ? 1.0 : 0.0,
                              .text = classifier.reading->encoder});
}

//! Confidence of a conviction resting on the classifier: 80 at the strong threshold, 95 at certainty.
int classifierConfidence(const ClassifierEvidence& classifier, const DetectorParams& params)
{
    if(!classifier.strong) {
        return 0;
    }
    const double headroom = std::max(1e-6, 1.0 - params.classifierStrong);
    const double above    = (classifier.reading->probability - params.classifierStrong) / headroom;
    return std::clamp(static_cast<int>(std::lround(80.0 + 15.0 * above)), 80, 95);
}

//! "Opus ~160 kbps", the classifier's estimate of the source.
std::string classifierSource(const ClassifierReading& reading)
{
    return reading.encoder + " ~" + std::to_string(std::lround(reading.bitrateKbps)) + " kbps";
}

/*!
 * Lossy input: lossprint's bitrate head estimates the bitrate the audio was
 * last encoded at with all its information intact. A file re-encoded from a
 * lower bitrate reads near the source bitrate, not the declared one. The
 * reading at the declared bitrate disputes a cutoff conviction instead: an
 * honest encode of a band-limited master has the cutoff of a re-encode.
 */
void applyLossyBitrate(const VerdictInputs& in, const DetectorParams& params, AnalysisResult& result)
{
    if(in.stream.lossless || !in.classifier || in.stream.declaredKbps <= 0) {
        return;
    }
    if(result.verdict != LosslessVerdict::ConsistentLossy && result.verdict != LosslessVerdict::FakeBitrate) {
        return;
    }
    const double declared = in.stream.declaredKbps;
    const double kbps     = in.classifier->bitrateKbps;
    const double ratio    = kbps / declared;
    const bool low        = ratio < params.lossyBitrateRatio;
    result.reasons.push_back({.kind = ReasonKind::ClassifierBitrate, .a = kbps, .b = declared, .c = low ? 1.0 : 0.0});
    if(result.verdict == LosslessVerdict::FakeBitrate && ratio >= params.lossyIntactRatio) {
        result.verdict    = LosslessVerdict::Uncertain;
        result.confidence = DisputedCutoffConfidence;
        result.estimatedKbps.reset();
        result.reasons.push_back({.kind = ReasonKind::BitrateContradictsCutoff, .a = kbps, .b = declared});
        return;
    }
    if(!low) {
        return;
    }
    // 70 at the threshold, 95 at half of it.
    const double depth   = (params.lossyBitrateRatio - ratio) / (params.lossyBitrateRatio / 2.0);
    const int confidence = std::clamp(static_cast<int>(std::lround(70.0 + 25.0 * depth)), 70, 95);
    if(result.verdict == LosslessVerdict::FakeBitrate) {
        result.confidence = std::max(result.confidence, confidence);
        return;
    }
    result.verdict       = LosslessVerdict::FakeBitrate;
    result.confidence    = confidence;
    result.estimatedKbps = static_cast<int>(std::lround(kbps));
}

void decideHiRes(const VerdictInputs& in, AnalysisResult& result)
{
    if(!in.checkHiRes) {
        return;
    }

    const bool upsampled = in.hires.applicable && in.hires.sourceRate.has_value();
    const bool limited   = in.hires.applicable && !upsampled && in.hires.limited;
    const bool padded    = in.bits.padded();

    if(upsampled) {
        result.upsampledFrom = in.hires.sourceRate;
        result.reasons.push_back({.kind = ReasonKind::Upsampled,
                                  .a    = static_cast<double>(*in.hires.sourceRate),
                                  .b    = in.hires.contentEdgeHz});
    }
    if(limited) {
        result.reasons.push_back(
            {.kind = ReasonKind::LimitedHiRes, .a = in.hires.contentEdgeHz, .b = in.stream.nyquistHz()});
    }
    if(padded || in.bits.partlyUsed()) {
        result.reasons.push_back({.kind = padded ? ReasonKind::PaddedBits : ReasonKind::PartialBits,
                                  .a    = static_cast<double>(in.bits.effectiveBits),
                                  .b    = static_cast<double>(in.bits.containerBits)});
    }

    if(upsampled && padded) {
        result.hires = HiResVerdict::UpsampledAndPadded;
    }
    else if(upsampled) {
        result.hires = HiResVerdict::Upsampled;
    }
    else if(padded) {
        result.hires = HiResVerdict::PaddedBitDepth;
    }
    else if(limited) {
        result.hires = HiResVerdict::Limited;
    }
    else if(in.hires.applicable || in.bits.containerBits > 16) {
        result.hires = HiResVerdict::Genuine;
    }
}

// A hi-res container whose content is a lossy transcode cannot be genuine
// hi-res: the lossy wall hides the resampling knee, so report the lowest base
// rate that holds the wall instead.
void promoteLossyHiRes(const VerdictInputs& in, const WallFeatures& wall, AnalysisResult& result)
{
    if(!in.checkHiRes || !in.hires.applicable || result.upsampledFrom
       || result.verdict != LosslessVerdict::LikelyTranscode) {
        return;
    }
    constexpr int LowestBaseRate = 44100;
    result.upsampledFrom = LowestBaseRate;
    std::erase_if(result.reasons, [](const Reason& reason) { return reason.kind == ReasonKind::LimitedHiRes; });
    result.reasons.push_back({.kind = ReasonKind::Upsampled, .a = LowestBaseRate, .b = wall.cutoffHz});
    result.hires = result.hires == HiResVerdict::PaddedBitDepth ? HiResVerdict::UpsampledAndPadded
                                                                : HiResVerdict::Upsampled;
}

void decideNoWall(const VerdictInputs& in, const DetectorParams& params, const GridEvidence& grid,
                  const ClassifierEvidence& classifier, AnalysisResult& result)
{
    const double bestContrast = in.cutoff.wall ? in.cutoff.wall->contrastDb : 0.0;
    const bool fullBand
        = in.cutoff.extentHz >= params.fullBandFraction * std::min(in.stream.nyquistHz(), AudioBandNyquist);

    // A codec grid or the classifier needs no lowpass: that is how
    // full-band transcodes (and Opus, MP2, time-stretched files) are caught.
    if(grid.family || classifier.support) {
        const bool together = grid.review && classifier.support;
        const bool convict  = grid.strong || classifier.strong || together;
        result.verdict      = convict ? LosslessVerdict::LikelyTranscode : LosslessVerdict::Uncertain;
        result.confidence   = convict ? std::max({grid.strong ? gridOnlyConfidence(grid) : 0,
                                                  classifierConfidence(classifier, params), together ? 85 : 0})
                                      : 45;
        result.sourceEstimate = grid.family ? describeGridSource(*grid.family, {}, false)
                                            : classifierSource(*classifier.reading);
        if(fullBand) {
            result.reasons.push_back({.kind = ReasonKind::FullBand, .a = in.cutoff.extentHz});
        }
        result.reasons.push_back({.kind = ReasonKind::NoWall, .a = bestContrast});
        addGridReason(grid, result);
        addClassifierReason(classifier, result);
        return;
    }

    if(in.cutoff.extentHz < params.lowContentExtentHz) {
        result.verdict = LosslessVerdict::Inconclusive;
        result.reasons.push_back({.kind = ReasonKind::LittleHfContent, .a = in.cutoff.extentHz});
        return;
    }

    if(!in.stream.lossless) {
        result.verdict    = LosslessVerdict::ConsistentLossy;
        result.confidence = ConsistentLossyConf;
        const auto expected = in.stream.lossyFamily
                                ? expectedMinimumEdgeHz(*in.stream.lossyFamily, in.stream.declaredKbps)
                                : std::nullopt;
        result.reasons.push_back({.kind = ReasonKind::LossyCutoffExpected, .a = 0.0, .b = static_cast<double>(expected.value_or(0))});
        return;
    }

    result.verdict    = LosslessVerdict::Genuine;
    result.confidence = std::clamp(static_cast<int>(std::lround(GenuineMaxConfidence - std::max(0.0, bestContrast - 8.0) * 2.5)),
                                   GenuineMinConfidence, GenuineMaxConfidence);
    if(fullBand) {
        result.reasons.push_back({.kind = ReasonKind::FullBand, .a = in.cutoff.extentHz});
    }
    result.reasons.push_back({.kind = ReasonKind::NoWall, .a = bestContrast});
    addGridReason(grid, result);
    addClassifierReason(classifier, result);
}

void decideLossyWall(const VerdictInputs& in, const DetectorParams& params, const WallFeatures& wall,
                     AnalysisResult& result)
{
    const auto family   = in.stream.lossyFamily;
    const auto expected = family ? expectedMinimumEdgeHz(*family, in.stream.declaredKbps) : std::nullopt;

    if(expected && wall.cutoffHz < *expected - params.fakeBitrateMarginHz && wall.stepDb >= params.wallStepDb) {
        result.verdict       = LosslessVerdict::FakeBitrate;
        // The cutoff is known to be far too low; the nearest class (within a
        // wider window) is still the most useful estimate.
        constexpr double EstimateToleranceScale = 2.0;
        result.estimatedKbps = estimateTrueKbps(*family, wall.cutoffHz, EstimateToleranceScale);
        const double excess  = *expected - params.fakeBitrateMarginHz - wall.cutoffHz;
        result.confidence    = std::clamp(static_cast<int>(std::lround(60.0 + excess / 50.0)), 60, 98);
        result.reasons.push_back({.kind = ReasonKind::LossyCutoffTooLow,
                                  .a    = wall.cutoffHz,
                                  .b    = static_cast<double>(*expected),
                                  .c    = static_cast<double>(result.estimatedKbps.value_or(0))});
        return;
    }

    result.verdict    = LosslessVerdict::ConsistentLossy;
    result.confidence = ConsistentLossyConf;
    result.reasons.push_back(
        {.kind = ReasonKind::LossyCutoffExpected, .a = wall.cutoffHz, .b = static_cast<double>(expected.value_or(0))});
}

void decideLosslessWall(const VerdictInputs& in, const DetectorParams& params, const WallFeatures& wall,
                        const std::vector<SourceCandidate>& candidates, const GridEvidence& grid,
                        const ClassifierEvidence& classifier, AnalysisResult& result)
{
    const double silenceDb = std::max(in.cutoff.midRefDb - params.silenceBelowMidDb,
                                      params.quantisationFloorDb(in.stream.containerBits) + params.quantMarginDb);
    const bool silentAbove = wall.floorDb <= silenceDb;
    const bool consistent  = in.cutoff.segmentConsistency && *in.cutoff.segmentConsistency >= params.consistentFraction;
    const bool signature   = !candidates.empty();

    result.reasons.push_back({.kind = silentAbove ? ReasonKind::DigitalSilenceAbove : ReasonKind::ContentAboveWall,
                              .a    = wall.floorDb,
                              .b    = silenceDb});
    if(in.cutoff.segmentConsistency) {
        result.reasons.push_back(
            {.kind = consistent ? ReasonKind::ConsistentSegments : ReasonKind::InconsistentSegments,
             .a    = *in.cutoff.segmentConsistency,
             .b    = static_cast<double>(in.cutoff.loudSegments)});
    }
    if(signature) {
        result.reasons.push_back({.kind = ReasonKind::MatchesEncoder, .text = result.sourceEstimate});
    }
    else {
        result.reasons.push_back({.kind = ReasonKind::NoEncoderMatch});
    }
    addGridReason(grid, result);
    addClassifierReason(classifier, result);
    if(grid.family) {
        result.sourceEstimate = describeGridSource(*grid.family, candidates, true);
    }
    else if(!signature && classifier.support) {
        result.sourceEstimate = classifierSource(*classifier.reading);
    }

    if(wall.stepDb < params.wallStepDb) {
        result.reasons.push_back({.kind = ReasonKind::GentleSlope, .a = wall.stepDb});
        if(!silentAbove && !grid.strong && !classifier.strong) {
            result.verdict    = LosslessVerdict::BandLimited;
            result.confidence = SlopeConfidence;
            return;
        }
    }

    const int others = static_cast<int>(silentAbove) + static_cast<int>(consistent) + static_cast<int>(signature)
                     + static_cast<int>(grid.review);
    const int families = others + static_cast<int>(classifier.support);
    const bool nearNyquist = wall.cutoffHz >= params.nearNyquistFraction * std::min(in.stream.nyquistHz(), AudioBandNyquist);
    if(nearNyquist) {
        result.reasons.push_back({.kind = ReasonKind::NearNyquist, .a = wall.cutoffHz});
    }
    // A steep, silent, consistent wall is also what a band-limited master
    // looks like (a mastering brick wall near Nyquist, a 32 kHz or broadcast
    // source lower down); only the codec grid or the classifier tells them
    // apart. Where the codec tests read the file and found nothing the wall
    // alone does not convict; where they give no reading (a short track) or
    // cannot see a grid (above 48 kHz the lossy source was resampled, which
    // erases it) it still does, except near Nyquist.
    const int required    = nearNyquist ? 3 : params.convictFamilies;
    const bool telling    = grid.review || classifier.support;
    constexpr int HighestLossyRate = 48000;
    const bool gridRead            = in.stream.sampleRate <= HighestLossyRate
                         && (grid.ratio.has_value() || grid.steps.has_value());
    const bool needsTraces = nearNyquist || gridRead;
    const bool convicting = grid.strong || (classifier.strong && others >= 1)
                         || (families >= required && (!needsTraces || telling));
    if(!convicting && !nearNyquist && gridRead && !telling && families >= required) {
        result.reasons.push_back({.kind = ReasonKind::NoCodecTraces, .a = wall.cutoffHz});
    }

    if(convicting) {
        result.verdict    = LosslessVerdict::LikelyTranscode;
        result.confidence = std::min(99, 55 + 15 * families);
        if(grid.strong) {
            result.confidence = std::max(result.confidence, gridOnlyConfidence(grid));
        }
        result.confidence = std::max(result.confidence, classifierConfidence(classifier, params));
    }
    else if(nearNyquist && gridRead && classifier.reading && classifier.reading->probability < params.classifierClean) {
        // Both codec tests read the file and found nothing: a mastering
        // brick wall. No fake in the test sets (about 1,800, every one with
        // a wall this high caught by a codec test) reads like this.
        result.verdict    = LosslessVerdict::BandLimited;
        result.confidence = BandLimitedConfidence;
        result.reasons.push_back({.kind = ReasonKind::NoCodecTraces, .a = wall.cutoffHz});
    }
    else if(families >= 1) {
        result.verdict    = LosslessVerdict::Uncertain;
        result.confidence = 35 + 10 * families;
    }
    else {
        result.verdict    = LosslessVerdict::BandLimited;
        result.confidence = BandLimitedConfidence;
    }
}

} // namespace

AnalysisResult decide(const VerdictInputs& in, const DetectorParams& params)
{
    AnalysisResult result;
    result.analysedSeconds = in.secondsSeen;
    result.extentHz        = in.cutoff.extentHz;
    result.effectiveBits   = in.bits.effectiveBits;
    result.contentEdgeHz         = in.hires.contentEdgeHz;
    result.contentEdgeContrastDb = in.hires.edgeContrastDb;

    decideHiRes(in, result);
    if(in.classifier) {
        result.classifier = in.classifier;  // reported even when the verdict is inconclusive
    }

    if(!in.stream.lossless && !in.checkLossy) {
        result.verdict = LosslessVerdict::NotChecked;
        return result;
    }
    if(in.secondsSeen < params.minDurationSeconds) {
        result.verdict = LosslessVerdict::Inconclusive;
        result.reasons.push_back({.kind = ReasonKind::TooShort, .a = in.secondsSeen});
        return result;
    }
    if(in.windowsUsed == 0) {
        result.verdict = LosslessVerdict::Inconclusive;
        result.reasons.push_back({.kind = ReasonKind::TooQuiet});
        return result;
    }

    const GridEvidence grid             = gridEvidence(in, params);
    const ClassifierEvidence classifier = classifierEvidence(in, params);
    result.gridRatio        = grid.ratio;
    result.gridFamily       = grid.family;
    if(in.stream.lossless && in.grid.measured) {
        result.gridSteps = in.grid.strongestSteps();
    }

    const double audioNyquist = std::min(in.stream.nyquistHz(), AudioBandNyquist);
    const auto& wall          = in.cutoff.wall;
    const bool isWall         = wall && wall->contrastDb >= params.wallContrastDb
                     && wall->cutoffHz < params.fullBandFraction * audioNyquist;

    if(!isWall) {
        decideNoWall(in, params, grid, classifier, result);
        applyLossyBitrate(in, params, result);
        return result;
    }

    const auto candidates = estimateSources(wall->cutoffHz, params.signatureToleranceScale);
    result.cutoffHz       = wall->cutoffHz;
    result.wall           = wall;
    result.sourceEstimate = describeSources(candidates);
    result.reasons.push_back({.kind = ReasonKind::WallFound, .a = wall->cutoffHz, .b = wall->contrastDb});

    if(in.stream.lossless) {
        decideLosslessWall(in, params, *wall, candidates, grid, classifier, result);
        promoteLossyHiRes(in, *wall, result);
    }
    else {
        decideLossyWall(in, params, *wall, result);
        applyLossyBitrate(in, params, result);
    }
    return result;
}

} // namespace Fooyin::FakeBitrate
