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
    double digitalSilenceDb{-58.0};  ///< Floor above wall relative to level below wall
    double fullBandFraction{0.95};   ///< Walls at/above this fraction of Nyquist are ignored
    double nearNyquistFraction{0.91};///< Walls above this need every evidence family
    double maxAudioBandHz{24000.0};  ///< Wall search ceiling for hi-res material

    // ---- Segment consistency ----
    double segmentToleranceHz{375.0}; ///< Segment wall must be within this of the track wall
    double consistentFraction{0.8};   ///< Fraction of loud segments that must agree
    int minSegmentsForConsistency{2};

    // ---- Encoder signature ----
    double signatureToleranceScale{1.0}; ///< Scales EncoderProfile::toleranceHz

    // ---- Little high-frequency content ----
    double lowContentExtentHz{13000.0};  ///< Below this extent with no wall → inconclusive
    double extentBelowMidDb{65.0};       ///< Extent = last cell above (mid ref - this)

    // ---- Lossy-file bitrate check ----
    double fakeBitrateMarginHz{2000.0};  ///< Cutoff this far below expectation = fake bitrate

    // ---- Hi-res ----
    double hiresEdgeBelowRefDb{40.0};    ///< Content edge = last cell above (ref - this)
    double hiresEmptyBelowRefDb{70.0};   ///< Region above edge must be this far below ref
    double hiresEdgeTolerance{0.06};     ///< Edge within ±6 % of a base-rate Nyquist

    // ---- Verdict ----
    int convictFamilies{2};              ///< Supporting families needed beyond the wall

    [[nodiscard]] static constexpr DetectorParams forSensitivity(Sensitivity sensitivity)
    {
        DetectorParams params;
        switch(sensitivity) {
            case Sensitivity::Conservative:
                params.wallContrastDb   = 24.0;
                params.strongContrastDb = 32.0;
                params.digitalSilenceDb = -62.0;
                params.convictFamilies  = 3;
                break;
            case Sensitivity::Balanced:
                break;
            case Sensitivity::Aggressive:
                params.wallContrastDb   = 16.0;
                params.strongContrastDb = 24.0;
                params.digitalSilenceDb = -50.0;
                params.convictFamilies  = 1;
                break;
        }
        return params;
    }
};

} // namespace Fooyin::FakeBitrate
