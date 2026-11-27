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

#include "cellprofile.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <ranges>

namespace Fooyin::FakeBitrate {

namespace {
constexpr double MinPower = 1e-30;
constexpr double FloorDb  = -300.0;

double medianOf(std::vector<float>& values)
{
    const auto mid = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::ranges::nth_element(values, mid);
    if(values.size() % 2 == 1) {
        return *mid;
    }
    const float upper = *mid;
    const float lower = *std::ranges::max_element(values.begin(), mid);
    return 0.5 * (static_cast<double>(lower) + static_cast<double>(upper));
}
} // namespace

double powerToDb(double power)
{
    return power > MinPower ? 10.0 * std::log10(power) : FloorDb;
}

std::vector<float> cellsFromPower(std::span<const double> power, double binHz, double cellHz)
{
    if(power.empty() || binHz <= 0.0 || cellHz <= 0.0) {
        return {};
    }

    // The last bin sits exactly at Nyquist; cells cover [0, Nyquist).
    const double nyquist = binHz * static_cast<double>(power.size() - 1);
    const auto cellCount = static_cast<std::size_t>(std::max(1.0, std::floor(nyquist / cellHz)));

    std::vector<float> cells(cellCount, static_cast<float>(FloorDb));
    std::vector<float> scratch;

    for(std::size_t cell{0}; cell < cellCount; ++cell) {
        const double lo   = static_cast<double>(cell) * cellHz;
        const double hi   = lo + cellHz;
        const auto first  = static_cast<std::size_t>(std::ceil(lo / binHz));
        const auto last   = std::min(power.size(), static_cast<std::size_t>(std::ceil(hi / binHz)));
        scratch.clear();
        for(std::size_t bin{first}; bin < last; ++bin) {
            scratch.push_back(static_cast<float>(powerToDb(power[bin])));
        }
        if(scratch.empty()) {
            // Cell narrower than a bin: use the nearest bin.
            const auto nearest = std::min(power.size() - 1, static_cast<std::size_t>(std::lround((lo + hi) / 2.0 / binHz)));
            cells[cell]        = static_cast<float>(powerToDb(power[nearest]));
        }
        else {
            cells[cell] = static_cast<float>(medianOf(scratch));
        }
    }
    return cells;
}

CellProfile::CellProfile(std::span<const float> cellsDb, double cellHz)
    : m_cells{cellsDb}
    , m_cellHz{cellHz > 0.0 ? cellHz : 1.0}
{ }

int CellProfile::indexOf(double hz) const
{
    return static_cast<int>(std::floor(hz / m_cellHz));
}

std::span<const float> CellProfile::band(double loHz, double hiHz) const
{
    const int first = std::clamp(static_cast<int>(std::ceil(loHz / m_cellHz - 1e-9)), 0, size());
    const int last  = std::clamp(static_cast<int>(std::ceil(hiHz / m_cellHz - 1e-9)), 0, size());
    if(last <= first) {
        return {};
    }
    return m_cells.subspan(static_cast<std::size_t>(first), static_cast<std::size_t>(last - first));
}

std::optional<double> CellProfile::mean(double loHz, double hiHz) const
{
    const auto values = band(loHz, hiHz);
    if(values.empty()) {
        return {};
    }
    return std::ranges::fold_left(values, 0.0, std::plus{}) / static_cast<double>(values.size());
}

std::optional<double> CellProfile::median(double loHz, double hiHz) const
{
    const auto values = band(loHz, hiHz);
    if(values.empty()) {
        return {};
    }
    std::vector<float> copy{values.begin(), values.end()};
    return medianOf(copy);
}

std::optional<double> CellProfile::stddev(double loHz, double hiHz) const
{
    const auto values = band(loHz, hiHz);
    const auto avg    = mean(loHz, hiHz);
    if(!avg) {
        return {};
    }
    const double sumSq = std::ranges::fold_left(values | std::views::transform([m = *avg](float v) {
                                                    const double d = v - m;
                                                    return d * d;
                                                }),
                                                0.0, std::plus{});
    return std::sqrt(sumSq / static_cast<double>(values.size()));
}

std::optional<double> CellProfile::max(double loHz, double hiHz) const
{
    const auto values = band(loHz, hiHz);
    if(values.empty()) {
        return {};
    }
    return *std::ranges::max_element(values);
}

std::optional<double> CellProfile::contrastAt(double boundaryHz, double innerHz, double outerHz,
                                              double ceilingHz) const
{
    const auto below = mean(boundaryHz - outerHz, boundaryHz - innerHz);
    const auto above = mean(boundaryHz + innerHz, std::min(boundaryHz + outerHz, ceilingHz));
    if(!below || !above) {
        return {};
    }
    return *below - *above;
}

void clampCells(std::span<float> cellsDb, double floorDb)
{
    const auto floor = static_cast<float>(floorDb);
    for(float& cell : cellsDb) {
        cell = std::max(cell, floor);
    }
}

} // namespace Fooyin::FakeBitrate
