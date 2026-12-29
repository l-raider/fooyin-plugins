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

#include <cmath>
#include <cstdint>

namespace Fooyin::FakeBitrate {

//! User-facing sensitivity preset; selects a DetectorParams set.
enum class Sensitivity : uint8_t
{
    Conservative = 0, ///< Fewer false positives, misses some high-bitrate sources
    Balanced,         ///< Default
    Aggressive,       ///< Flags borderline walls as well
};

/*!
 * Every tunable constant used by the detector, in one place.
 *
 * Defaults are calibrated against LAME/FFmpeg/libvorbis/libopus transcodes and
 * the thresholds published by FLAC_Detective (MIT) and flaccheck (MIT).
 */
struct DetectorParams
{
    // ---- Spectrum accumulation ----
    int fftSize{8192};             ///< FFT length for the averaged spectrum
    double segmentSeconds{10.0};   ///< Length of a consistency segment
    double frameGateDbfs{-50.0};   ///< Frames quieter than this (RMS) are ignored
    double loudSegmentDb{-16.0};   ///< Segment is "loud" when within this of the loudest segment
    double minDurationSeconds{10.0}; ///< Shorter material is inconclusive

    // ---- Cell profile ----
    double cellHz{250.0};          ///< Width of a profile cell
    double clampBelowMidDb{100.0}; ///< Levels are clamped at (mid-band reference - this)

    // ---- Wall search ----
    double searchStartHz{2000.0};    ///< Lowest frequency considered for a wall
    double contrastInnerHz{250.0};   ///< Gap around the wall excluded from contrast
    double contrastOuterHz{1500.0};  ///< Outer edge of each contrast band
    double wallContrastDb{20.0};     ///< Minimum contrast to call it a wall at all
    double strongContrastDb{28.0};   ///< Contrast giving a strong wall
    double upperStdMaxDb{8.0};       ///< Max std-dev of the band above a strong wall
    double wallStepDb{12.0};         ///< Max 2-cell fall near the wall; below = mastering slope
    double silenceBelowMidDb{80.0};  ///< Floor this far below the mid-band reference is silent...
    double quantMarginDb{12.0};      ///< ...as is a floor within this of the container's quantisation noise
    double fullBandFraction{0.95};   ///< Walls at/above this fraction of Nyquist are ignored
    double nearNyquistFraction{0.895};///< Walls above this (≈19.7 kHz at 44.1k) also need a codec grid
    double maxAudioBandHz{24000.0};  ///< Wall search ceiling for hi-res material

    // ---- Segment consistency ----
    double segmentContrastScale{0.75}; ///< Segment agrees if its contrast at the wall ≥ this × wallContrastDb
    double consistentFraction{0.75};   ///< Fraction of loud segments that must agree
    int minSegmentsForConsistency{2};

    // ---- Encoder signature ----
    double signatureToleranceScale{1.0}; ///< Scales EncoderProfile::toleranceHz

    // ---- Little high-frequency content ----
    double lowContentExtentHz{13000.0};  ///< Below this extent with no wall → inconclusive
    double extentBelowMidDb{65.0};       ///< Extent = last cell above (mid ref - this)

    // ---- Lossy-file bitrate check ----
    double fakeBitrateMarginHz{2000.0};  ///< Cutoff this far below expectation = fake bitrate

    // ---- Hi-res ----
    double hiresEdgeBelowRefDb{65.0};    ///< Content edge = last cell above (ref - this)
    double hiresKneeDb{20.0};            ///< Excess drop across a base-rate Nyquist meaning "upsampled"
    double hiresGapToleranceDb{10.0};    ///< 44.1 vs 48k: content between both Nyquists within this of the band below
    double hiresPassToleranceDb{10.0};   ///< Content crosses a Nyquist when a little above it the excess drop is within this
    double hiresLimitedEdgeHz{25000.0};  ///< Content ending at or below this is not ultrasonic: limited hi-res
    double hiresLimitedWallHz{32000.0};  ///< ... as is content ending below this in a wall that is no base-rate Nyquist

    // ---- Codec frame grid (see Grid::analyse) ----
    double gridExcerptSeconds{30.0};     ///< Mono excerpt, assembled from the least clipped chunks
    double gridMinSeconds{8.0};          ///< Shorter contiguous audio is not read
    double gridReviewRatio{2.0};         ///< Grid counts as supporting evidence (genuine p99.9 ≈ 1.6)
    double gridStrongRatio{3.0};         ///< Grid alone convicts
    double stepsReviewExcess{0.10};      ///< Quantizer steps count as support (genuine max ≈ 0.04)
    double stepsStrongExcess{0.15};      ///< Quantizer steps alone convict

    // ---- lossprint classifier ----
    double classifierSupport{0.90};      ///< P(transcode) that counts as an evidence family
    double classifierStrong{0.99};       ///< Convicts a full-band file alone, a wall with one more family
    double classifierClean{0.50};        ///< Below this the classifier clears a near-Nyquist wall
    /*!
     * Lossy input: lossprint kbps / declared kbps below this = fake bitrate.
     * On 222 genuine LAME/FFmpeg/FDK MP3 and AAC encodes of 16 songs
     * (128-320 kbps, CBR and VBR) the ratio was 0.91-1.26; on 1148 more of
     * 287 songs 0.82-1.12, with one FDK outlier at 0.74. 1010 re-encodes
     * from 128-192 kbps read 0.37-0.77 (two more, 0.81 and 0.93, only by
     * their cutoff).
     */
    double lossyBitrateRatio{0.80};
    /*!
     * Lossy input: at or above this ratio lossprint disputes a low cutoff, and
     * a cutoff-only FakeBitrate becomes Uncertain. Honest 320s of masters
     * band-limited at 15-16 kHz read 0.898-1.01; of 71 re-encodes caught by
     * their cutoff one read above 0.81 (0.93). 0.85 splits that gap.
     */
    double lossyIntactRatio{0.85};

    // ---- Verdict ----
    int convictFamilies{2};              ///< Supporting families needed beyond the wall

    [[nodiscard]] static constexpr DetectorParams forSensitivity(Sensitivity sensitivity)
    {
        DetectorParams params;
        switch(sensitivity) {
            case Sensitivity::Conservative:
                params.wallContrastDb   = 24.0;
                params.strongContrastDb = 32.0;
                params.silenceBelowMidDb = 90.0;
                params.convictFamilies  = 3;
                params.gridReviewRatio  = 2.5;
                params.gridStrongRatio  = 4.0;
                params.stepsReviewExcess = 0.15;
                params.stepsStrongExcess = 0.25;
                params.classifierSupport = 0.95;
                params.classifierStrong  = 0.995;
                params.lossyBitrateRatio = 0.65;
                params.lossyIntactRatio  = 0.80;
                break;
            case Sensitivity::Balanced:
                break;
            case Sensitivity::Aggressive:
                params.wallContrastDb   = 16.0;
                params.strongContrastDb = 24.0;
                params.silenceBelowMidDb = 70.0;
                params.convictFamilies  = 1;
                params.gridReviewRatio  = 1.8;
                params.gridStrongRatio  = 2.5;
                params.stepsReviewExcess = 0.07;
                params.stepsStrongExcess = 0.12;
                params.classifierSupport = 0.80;
                params.classifierStrong  = 0.97;
                params.lossyBitrateRatio = 0.85;
                params.lossyIntactRatio  = 0.90;
                break;
        }
        return params;
    }

    /*!
     * Per-bin level of plain quantisation noise for an integer container of
     * @p bits, as seen by the analysis FFT (Blackman-Harris, ENBW ≈ 2 bins,
     * full-scale sine = 0 dB). 16-bit at N = 8192 gives ≈ -131 dB.
     */
    [[nodiscard]] double quantisationFloorDb(int bits) const;

    friend bool operator==(const DetectorParams&, const DetectorParams&) = default;
};

inline double DetectorParams::quantisationFloorDb(int bits) const
{
    constexpr double BlackmanHarrisEnbw = 2.0044;
    const int effectiveBits = bits > 0 ? bits : 16;
    const double lsb        = std::ldexp(1.0, -(effectiveBits - 1));
    const double noisePower = lsb * lsb / 12.0;
    const double binGain    = 4.0 * BlackmanHarrisEnbw / fftSize;
    return 10.0 * std::log10(noisePower * binGain);
}

} // namespace Fooyin::FakeBitrate
