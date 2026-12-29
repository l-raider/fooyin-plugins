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

#include "analysis/analysistypes.h"
#include "analysis/detectorparams.h"

#include "analysis/cellprofile.h"

#include <array>
#include <optional>
#include <span>

namespace Fooyin::FakeBitrate {

//! Common base sample rates an upsampled file may originate from.
inline constexpr std::array BaseSampleRates{44100, 48000, 88200, 96000, 176400, 192000};

/*!
 * Upsampling detector for files above 48 kHz.
 *
 * Resampling from a base rate leaves a knee at that rate's Nyquist: the level
 * drops far more across it than the slope just below predicts, regardless of
 * whether the resampler leaves a clean or a noisy floor above. Genuine hi-res
 * content keeps its natural slope and shows no knee. A lowpass somewhat above
 * a base-rate Nyquist also shows a knee there, but the content crosses that
 * Nyquist, which a file upsampled from that rate cannot do; such a file is
 * reported as limited instead.
 */
class HiResDetector
{
public:
    explicit HiResDetector(const DetectorParams& params);

    [[nodiscard]] HiResAnalysis analyse(const SpectrumSummary& summary) const;

    //! Excess drop (dB) across @p boundaryHz beyond the extrapolated slope; nullopt if out of range.
    [[nodiscard]] std::optional<double> kneeAt(const CellProfile& profile, double boundaryHz) const;

private:
    //! True when content (above @p contentDb) keeps its natural slope past @p boundaryHz and any resampler leakage.
    [[nodiscard]] bool contentCrosses(const CellProfile& profile, double boundaryHz, double contentDb) const;
    [[nodiscard]] bool contentContinuesTo(const CellProfile& profile, double lowerNyquist, double upperNyquist) const;

    DetectorParams m_params;
};

/*!
 * Measures how many bits are really used.
 *
 * Samples are fed left-aligned in 32 bits (S16 is shifted up by 16, S24In32
 * is already aligned). The OR of all samples has as many trailing zeros as
 * there are never-used low bits.
 */
class BitDepthAnalyzer
{
public:
    void addLeftAligned(std::span<const int32_t> samples);
    void addS16(std::span<const int16_t> samples);

    //! Bits in use, or 0 when only silence (or nothing) was seen.
    [[nodiscard]] int effectiveBits() const;

private:
    uint32_t m_bits{0};
};

} // namespace Fooyin::FakeBitrate
