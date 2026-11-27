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

#include <optional>
#include <span>
#include <vector>

namespace Fooyin::FakeBitrate {

//! Power → dB with a -300 dB floor for zero power.
[[nodiscard]] double powerToDb(double power);

/*!
 * Collapses a linear power spectrum (bin k at k·binHz) into fixed-width
 * cells, each the median dB of its bins. The median ignores isolated tones
 * and empty bins, which keeps walls crisp. Cell i spans [i·cellHz, (i+1)·cellHz).
 */
[[nodiscard]] std::vector<float> cellsFromPower(std::span<const double> power, double binHz, double cellHz);

/*!
 * Read-only view over a cell profile with frequency-based helpers.
 *
 * Bands are half-open [loHz, hiHz) and clipped to the profile. Every
 * statistic returns nullopt for an empty band.
 */
class CellProfile
{
public:
    CellProfile(std::span<const float> cellsDb, double cellHz);

    [[nodiscard]] double cellHz() const
    {
        return m_cellHz;
    }
    [[nodiscard]] int size() const
    {
        return static_cast<int>(m_cells.size());
    }
    [[nodiscard]] double topHz() const
    {
        return m_cellHz * size();
    }
    [[nodiscard]] float operator[](int index) const
    {
        return m_cells[static_cast<std::size_t>(index)];
    }
    //! Index of the cell containing hz (may be out of range).
    [[nodiscard]] int indexOf(double hz) const;

    [[nodiscard]] std::optional<double> mean(double loHz, double hiHz) const;
    [[nodiscard]] std::optional<double> median(double loHz, double hiHz) const;
    [[nodiscard]] std::optional<double> stddev(double loHz, double hiHz) const;
    [[nodiscard]] std::optional<double> max(double loHz, double hiHz) const;

    /*!
     * Wall contrast at a boundary: mean of [b-outer, b-inner) minus mean of
     * [b+inner, min(b+outer, ceilingHz)). nullopt if either band is empty.
     */
    [[nodiscard]] std::optional<double> contrastAt(double boundaryHz, double innerHz, double outerHz,
                                                   double ceilingHz) const;

private:
    [[nodiscard]] std::span<const float> band(double loHz, double hiHz) const;

    std::span<const float> m_cells;
    double m_cellHz;
};

//! Clamps every cell to at least floorDb (digital silence must not dominate statistics).
void clampCells(std::span<float> cellsDb, double floorDb);

} // namespace Fooyin::FakeBitrate
