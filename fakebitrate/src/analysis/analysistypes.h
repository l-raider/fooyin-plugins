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

#pragma once

#include "analysis/encodertable.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Fooyin::FakeBitrate {

//! What the container claims about the stream.
struct StreamInfo
{
    int sampleRate{0};
    int channels{0};
    int containerBits{0};  ///< Declared bit depth; 0 when unknown or lossy
    bool lossless{true};
    std::optional<CodecFamily> lossyFamily;  ///< Set for lossy input
    int declaredKbps{0};                     ///< Container bitrate, 0 when unknown
    uint64_t estimatedFrames{0};             ///< From the track's duration; 0 when unknown

    [[nodiscard]] double nyquistHz() const
    {
        return sampleRate / 2.0;
    }
};

//! lossprint neural classifier reading (see Lossprint::TrackScore).
struct ClassifierReading
{
    double probability{0.0};  ///< P(transcode), averaged over the windows
    std::string encoder;      ///< Most likely source encoder, e.g. "Opus"
    double bitrateKbps{0.0};  ///< Estimated source bitrate (meaningful when flagged)
    int windows{0};

    friend bool operator==(const ClassifierReading&, const ClassifierReading&) = default;
};

//! Averaged spectrum over one segment: 250 Hz cells in dB (full scale sine = 0 dB).
struct SegmentProfile
{
    double startSeconds{0.0};
    double rmsDb{-300.0};
    std::vector<float> cellsDb;
};

//! Everything the streaming accumulator produces for one track.
struct SpectrumSummary
{
    int sampleRate{0};
    int fftSize{0};
    double cellHz{250.0};
    std::vector<double> meanPower;  ///< Linear power per FFT bin over loud frames
    std::vector<SegmentProfile> segments;
    uint64_t framesSeen{0};     ///< Audio frames (samples per channel) fed in
    uint64_t windowsUsed{0};    ///< FFT windows that passed the loudness gate
    uint64_t windowsTotal{0};   ///< FFT windows computed

    [[nodiscard]] double binHz() const
    {
        return fftSize > 0 ? static_cast<double>(sampleRate) / fftSize : 0.0;
    }

    [[nodiscard]] double secondsSeen() const
    {
        return sampleRate > 0 ? static_cast<double>(framesSeen) / sampleRate : 0.0;
    }
};

//! Measurements around the most prominent spectral wall.
struct WallFeatures
{
    double cutoffHz{0.0};      ///< Refined wall position
    double contrastDb{0.0};    ///< mean(below band) - mean(above band)
    double upperStdDb{0.0};    ///< Std-dev of the band above the wall
    double stepDb{0.0};        ///< Largest fall across 2 cells near the wall
    double floorDb{0.0};       ///< Median absolute level (dB per bin) above the wall
};

struct CutoffAnalysis
{
    double midRefDb{-300.0};  ///< Median level of 1–4 kHz cells
    double extentHz{0.0};     ///< Highest frequency with meaningful content
    std::optional<WallFeatures> wall;  ///< Best wall candidate, if any contrast was found
    std::optional<double> segmentConsistency;  ///< Fraction of loud segments agreeing; nullopt if too few
    int loudSegments{0};
};

struct HiResAnalysis
{
    bool applicable{false};          ///< Sample rate above 48 kHz
    double contentEdgeHz{0.0};       ///< Highest frequency with meaningful content
    double edgeContrastDb{0.0};      ///< Largest knee (excess drop, dB) at a base-rate Nyquist
    std::optional<int> sourceRate;   ///< Likely original sample rate when upsampled
    bool limited{false};             ///< Not upsampled, but little or no ultrasonic content
};

struct BitDepthAnalysis
{
    int containerBits{0};  ///< Declared bits (0 unknown)
    int effectiveBits{0};  ///< Bits actually used (0 when not measurable)

    [[nodiscard]] bool padded() const
    {
        return containerBits > 16 && effectiveBits > 0 && effectiveBits <= 16;
    }

    //! More than 16 bits, but fewer than declared (e.g. a 20-bit master in a 24-bit file).
    [[nodiscard]] bool partlyUsed() const
    {
        return effectiveBits > 16 && effectiveBits < containerBits;
    }
};

//! Codec frame-grid readings (peak/median hole-fraction ratio, ≈1.3 for genuine audio).
struct CodecGridAnalysis
{
    bool measured{false};  ///< An excerpt was captured and analysed
    double excerptSeconds{0.0};
    std::optional<double> aacRatio;     ///< 2048-sample MDCT, KBD window
    std::optional<double> vorbisRatio;  ///< 2048-sample MDCT, Vorbis window
    std::optional<double> mp3Ratio;     ///< MPEG-1 Layer III hybrid filterbank

    struct Strongest
    {
        CodecFamily family;
        double ratio;
    };

    //! The highest reading and the codec family it points to.
    [[nodiscard]] std::optional<Strongest> strongest() const
    {
        std::optional<Strongest> best;
        const auto consider = [&best](CodecFamily family, const std::optional<double>& ratio) {
            if(ratio && (!best || *ratio > best->ratio)) {
                best = Strongest{.family = family, .ratio = *ratio};
            }
        };
        consider(CodecFamily::Mp3, mp3Ratio);
        consider(CodecFamily::Aac, aacRatio);
        consider(CodecFamily::Vorbis, vorbisRatio);
        return best;
    }

    //! Quantizer-step reading: share of bands on the codec's step grid (see Grid::stepsHit).
    struct Steps
    {
        double fraction{0.0};  ///< At the best alignment
        double baseline{0.0};  ///< Median over other alignments

        [[nodiscard]] double excess() const
        {
            return fraction - baseline;
        }
    };
    std::optional<Steps> aacSteps;  ///< Best of the KBD and sine windows
    std::optional<Steps> mp3Steps;

    struct StrongestSteps
    {
        CodecFamily family;
        Steps steps;
    };

    //! The step reading with the largest excess over its baseline.
    [[nodiscard]] std::optional<StrongestSteps> strongestSteps() const
    {
        std::optional<StrongestSteps> best;
        const auto consider = [&best](CodecFamily family, const std::optional<Steps>& steps) {
            if(steps && (!best || steps->excess() > best->steps.excess())) {
                best = StrongestSteps{.family = family, .steps = *steps};
            }
        };
        consider(CodecFamily::Mp3, mp3Steps);
        consider(CodecFamily::Aac, aacSteps);
        return best;
    }
};

enum class LosslessVerdict : uint8_t
{
    Genuine = 0,      ///< Full band, or no codec wall
    BandLimited,      ///< Low edge but a natural slope / analog floor
    Uncertain,        ///< Wall with too little supporting evidence
    LikelyTranscode,  ///< Lossless container holding lossy-sourced audio
    FakeBitrate,      ///< Lossy file whose cutoff is far below its bitrate class
    ConsistentLossy,  ///< Lossy file whose cutoff fits its bitrate
    Inconclusive,     ///< Too short, too quiet, or too little HF content
    NotChecked,       ///< Lossy file and lossy checking disabled
};

enum class HiResVerdict : uint8_t
{
    NotApplicable = 0,
    Genuine,
    Upsampled,
    PaddedBitDepth,
    UpsampledAndPadded,
    Limited,  ///< No sign of upsampling, but little or no ultrasonic content
};

//! Machine-readable evidence; the UI formats these into sentences.
enum class ReasonKind : uint8_t
{
    TooShort,             ///< a = analysed seconds
    TooQuiet,
    LittleHfContent,      ///< a = extent Hz
    FullBand,             ///< a = extent Hz
    NoWall,               ///< a = best contrast dB
    WallFound,            ///< a = cutoff Hz, b = contrast dB
    GentleSlope,          ///< a = step dB
    DigitalSilenceAbove,  ///< a = floor dB, b = silence threshold dB
    ContentAboveWall,     ///< a = floor dB, b = silence threshold dB
    ConsistentSegments,   ///< a = fraction 0..1, b = loud segments
    InconsistentSegments, ///< a = fraction 0..1, b = loud segments
    MatchesEncoder,       ///< text = encoder labels
    NoEncoderMatch,
    NearNyquist,          ///< a = cutoff Hz
    LossyCutoffExpected,  ///< a = cutoff Hz (0 = full band), b = expected Hz
    LossyCutoffTooLow,    ///< a = cutoff Hz, b = expected Hz, c = estimated true kbps (0 unknown)
    Upsampled,            ///< a = source rate Hz, b = content edge Hz
    PaddedBits,           ///< a = effective bits, b = container bits
    CodecGrid,            ///< a = ratio, b = 1 when strong (0 = review), text = codec family
    NoCodecGrid,          ///< a = strongest ratio
    QuantizerSteps,       ///< a = fraction, b = baseline, c = 1 when strong (0 = review), text = codec family
    Classifier,           ///< a = probability, b = kbps, c = 2 strong / 1 support / 0 clean, text = encoder
    ClassifierBitrate,    ///< lossy input: a = lossprint kbps, b = declared kbps, c = 1 when far below
    NoCodecTraces,        ///< a = cutoff Hz: the codec tests read the file and found nothing
    BitrateContradictsCutoff, ///< lossy input: a = lossprint kbps, b = declared kbps
    LimitedHiRes,         ///< a = content edge Hz, b = Nyquist Hz
    PartialBits,          ///< a = effective bits, b = container bits (more than 16 used)
};

struct Reason
{
    ReasonKind kind;
    double a{0.0};
    double b{0.0};
    double c{0.0};
    std::string text;

    friend bool operator==(const Reason&, const Reason&) = default;
};

struct AnalysisResult
{
    LosslessVerdict verdict{LosslessVerdict::Inconclusive};
    HiResVerdict hires{HiResVerdict::NotApplicable};
    int confidence{0};                  ///< 0–100
    std::optional<double> cutoffHz;     ///< Wall position when a wall is reported
    std::optional<WallFeatures> wall;
    std::string sourceEstimate;         ///< e.g. "MP3 192k / AAC 192k (FFmpeg)"
    std::optional<int> estimatedKbps;   ///< Lossy input: what the cutoff implies
    std::optional<int> upsampledFrom;   ///< Hz
    double contentEdgeHz{0.0};          ///< Hi-res: highest frequency with content
    double contentEdgeContrastDb{0.0};  ///< Hi-res: knee at the source-rate Nyquist (dB)
    int effectiveBits{0};
    std::optional<double> gridRatio;         ///< Strongest codec-grid reading, when measured
    std::optional<CodecFamily> gridFamily;   ///< Codec family of a grid at/above the review ratio
    std::optional<CodecGridAnalysis::StrongestSteps> gridSteps;  ///< Strongest quantizer-step reading
    std::optional<ClassifierReading> classifier;  ///< lossprint, when it ran
    double extentHz{0.0};
    double analysedSeconds{0.0};
    std::vector<float> spectrumCellsDb; ///< Whole-track profile for display
    double cellHz{250.0};
    std::vector<Reason> reasons;

    [[nodiscard]] bool hasReason(ReasonKind kind) const
    {
        for(const auto& reason : reasons) {
            if(reason.kind == kind) {
                return true;
            }
        }
        return false;
    }
};

} // namespace Fooyin::FakeBitrate
