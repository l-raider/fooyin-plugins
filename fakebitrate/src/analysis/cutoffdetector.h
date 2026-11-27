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

#include <optional>
#include <span>

namespace Fooyin::FakeBitrate {

/*!
 * Locates a lowpass "wall" in a cell profile and measures its features.
 *
 * Search: for every cell boundary between searchStartHz and the audio-band
 * ceiling, compute the band contrast (mean of the 1.25 kHz below minus mean
 * of the 1.25 kHz above, with a 250 Hz guard each side). The strongest
 * boundary is the candidate; its position is then refined with the bin-level
 * spectrum to the last frequency above the midpoint between both bands.
 */
class CutoffDetector
{
public:
    explicit CutoffDetector(const DetectorParams& params);

    //! Analyses the whole-track summary (mean spectrum + segment profiles).
    [[nodiscard]] CutoffAnalysis analyse(const SpectrumSummary& summary) const;

    /*!
     * Best wall in one cell profile. @p binPower (optional) refines the
     * position; pass an empty span to keep cell resolution.
     * Cells must already be clamped. Returns nullopt when no boundary has a
     * computable contrast (e.g. profile too narrow).
     */
    [[nodiscard]] std::optional<WallFeatures> findWall(std::span<const float> cellsDb, double nyquistHz,
                                                       std::span<const double> binPower = {},
                                                       double binHz = 0.0) const;

    //! Highest wall-search boundary for a given Nyquist frequency.
    [[nodiscard]] double searchCeilingHz(double nyquistHz) const;

private:
    [[nodiscard]] double refinePosition(double boundaryHz, double levelBelow, double levelAbove,
                                        std::span<const double> binPower, double binHz) const;

    DetectorParams m_params;
};

//! Median of 1–4 kHz cells: the reference level for clamping and extent.
[[nodiscard]] double midBandReference(std::span<const float> cellsDb, double cellHz);

} // namespace Fooyin::FakeBitrate
