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

#include "cutoffdetector.h"

#include "analysis/cellprofile.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <ranges>

namespace Fooyin::FakeBitrate {

namespace {
constexpr double MidRefLoHz     = 1000.0;
constexpr double MidRefHiHz     = 4000.0;
constexpr double FloorReachHz   = 1000.0;  // floor measured from cutoff + this
constexpr double FloorTopFactor = 0.99;    // ... up to this fraction of Nyquist
constexpr double RefineSpanHz   = 1000.0;  // refinement window each side
constexpr double SmoothHz       = 100.0;   // boxcar for bin-level refinement
constexpr int StepSearchCells   = 4;
} // namespace

double midBandReference(std::span<const float> cellsDb, double cellHz)
{
    const CellProfile profile{cellsDb, cellHz};
    return profile.median(MidRefLoHz, MidRefHiHz).value_or(-300.0);
}

CutoffDetector::CutoffDetector(const DetectorParams& params)
    : m_params{params}
{ }

double CutoffDetector::searchCeilingHz(double nyquistHz) const
{
    // Leave room for at least two cells in the upper contrast band.
    const double top = std::min(nyquistHz, m_params.maxAudioBandHz);
    return top - m_params.contrastInnerHz - 2.0 * m_params.cellHz;
}

std::optional<WallFeatures> CutoffDetector::findWall(std::span<const float> cellsDb, double nyquistHz,
                                                     std::span<const double> binPower, double binHz) const
{
    const CellProfile profile{cellsDb, m_params.cellHz};
    const double ceilingHz = std::min(nyquistHz, m_params.maxAudioBandHz);
    const double lastBoundary = searchCeilingHz(nyquistHz);

    // The guard bands turn a clean step into a plateau of equal contrast;
    // track the run of maximal boundaries and use its middle.
    constexpr double TieDb = 1e-6;
    std::optional<int> runStart;
    int runEnd{0};
    double bestContrast{-1e9};

    const int firstCell = static_cast<int>(std::ceil(m_params.searchStartHz / m_params.cellHz));
    const int lastCell  = static_cast<int>(std::floor(lastBoundary / m_params.cellHz));
    for(int cell{firstCell}; cell <= lastCell; ++cell) {
        const auto contrast = profile.contrastAt(cell * m_params.cellHz, m_params.contrastInnerHz,
                                                 m_params.contrastOuterHz, ceilingHz);
        if(!contrast) {
            continue;
        }
        if(*contrast > bestContrast + TieDb) {
            bestContrast = *contrast;
            runStart     = cell;
            runEnd       = cell;
        }
        else if(*contrast >= bestContrast - TieDb && runEnd == cell - 1) {
            runEnd = cell;
        }
    }

    if(!runStart) {
        return {};
    }

    const double boundary = ((*runStart + runEnd) / 2) * m_params.cellHz;
    const double below
        = profile.mean(boundary - m_params.contrastOuterHz, boundary - m_params.contrastInnerHz).value_or(0.0);
    const double aboveTop = std::min(boundary + m_params.contrastOuterHz, ceilingHz);
    const double above    = profile.mean(boundary + m_params.contrastInnerHz, aboveTop).value_or(0.0);

    WallFeatures wall;
    wall.contrastDb = bestContrast;
    wall.upperStdDb = profile.stddev(boundary + m_params.contrastInnerHz, aboveTop).value_or(0.0);
    wall.cutoffHz   = refinePosition(boundary, below, above, binPower, binHz);

    // Largest 2-cell fall around the boundary: separates a codec wall from a
    // mastering slope that achieves the same contrast over a wider span.
    const int centre = profile.indexOf(boundary);
    for(int i{centre - StepSearchCells}; i <= centre + StepSearchCells; ++i) {
        if(i - 1 >= 0 && i + 1 < profile.size()) {
            wall.stepDb = std::max(wall.stepDb, static_cast<double>(profile[i - 1] - profile[i + 1]));
        }
    }

    const double floorLo = wall.cutoffHz + FloorReachHz;
    const double floorHi = std::min(nyquistHz * FloorTopFactor, ceilingHz);
    wall.floorDb         = profile.median(floorLo, floorHi).value_or(above);

    return wall;
}

double CutoffDetector::refinePosition(double boundaryHz, double levelBelow, double levelAbove,
                                      std::span<const double> binPower, double binHz) const
{
    if(binPower.empty() || binHz <= 0.0) {
        return boundaryHz;
    }

    const double midpoint = 0.5 * (levelBelow + levelAbove);
    const auto half       = std::max<std::ptrdiff_t>(1, std::lround(SmoothHz / binHz / 2.0));
    const auto bins       = static_cast<std::ptrdiff_t>(binPower.size());
    const auto first      = std::max<std::ptrdiff_t>(half, std::lround((boundaryHz - RefineSpanHz) / binHz));
    const auto last       = std::min<std::ptrdiff_t>(bins - half - 1, std::lround((boundaryHz + RefineSpanHz) / binHz));

    std::optional<std::ptrdiff_t> lastAbove;
    for(std::ptrdiff_t bin{first}; bin <= last; ++bin) {
        const auto window = binPower.subspan(static_cast<std::size_t>(bin - half), static_cast<std::size_t>(2 * half + 1));
        const double power = std::reduce(window.begin(), window.end(), 0.0) / static_cast<double>(window.size());
        if(powerToDb(power) > midpoint) {
            lastAbove = bin;
        }
    }
    return lastAbove ? static_cast<double>(*lastAbove) * binHz : boundaryHz;
}

CutoffAnalysis CutoffDetector::analyse(const SpectrumSummary& summary) const
{
    CutoffAnalysis analysis;
    if(summary.meanPower.empty() || summary.windowsUsed == 0) {
        return analysis;
    }

    const double nyquist = summary.sampleRate / 2.0;
    std::vector<float> cells = cellsFromPower(summary.meanPower, summary.binHz(), m_params.cellHz);
    analysis.midRefDb        = midBandReference(cells, m_params.cellHz);
    clampCells(cells, analysis.midRefDb - m_params.clampBelowMidDb);

    // Extent: the top of the last cell still carrying meaningful content.
    const double extentLevel = analysis.midRefDb - m_params.extentBelowMidDb;
    for(int i = static_cast<int>(cells.size()) - 1; i >= 0; --i) {
        if(cells[static_cast<std::size_t>(i)] > extentLevel) {
            analysis.extentHz = (i + 1) * m_params.cellHz;
            break;
        }
    }

    analysis.wall = findWall(cells, nyquist, summary.meanPower, summary.binHz());
    if(!analysis.wall) {
        return analysis;
    }

    // ---- Segment consistency ----
    // A codec wall is present in every loud passage at the same place; a
    // musical feature or a short lossy insert is not.
    const double loudest = std::ranges::fold_left(summary.segments | std::views::transform(&SegmentProfile::rmsDb),
                                                  -300.0, [](double a, double b) { return std::max(a, b); });
    const double boundary  = std::round(analysis.wall->cutoffHz / m_params.cellHz) * m_params.cellHz;
    const double ceilingHz = std::min(nyquist, m_params.maxAudioBandHz);
    int agreeing{0};
    for(const auto& segment : summary.segments) {
        if(segment.rmsDb < loudest + m_params.loudSegmentDb) {
            continue;
        }
        ++analysis.loudSegments;

        std::vector<float> segCells = segment.cellsDb;
        clampCells(segCells, midBandReference(segCells, m_params.cellHz) - m_params.clampBelowMidDb);
        const CellProfile segProfile{segCells, m_params.cellHz};
        double best{-1e9};
        for(const double shift : {-m_params.cellHz, 0.0, m_params.cellHz}) {
            best = std::max(best, segProfile
                                      .contrastAt(boundary + shift, m_params.contrastInnerHz,
                                                  m_params.contrastOuterHz, ceilingHz)
                                      .value_or(-1e9));
        }
        if(best >= m_params.wallContrastDb * m_params.segmentContrastScale) {
            ++agreeing;
        }
    }

    if(analysis.loudSegments >= m_params.minSegmentsForConsistency) {
        analysis.segmentConsistency = static_cast<double>(agreeing) / static_cast<double>(analysis.loudSegments);
    }

    return analysis;
}

} // namespace Fooyin::FakeBitrate
