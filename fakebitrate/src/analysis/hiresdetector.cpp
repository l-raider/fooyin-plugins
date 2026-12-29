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

#include "hiresdetector.h"

#include "analysis/cellprofile.h"
#include "analysis/cutoffdetector.h"

#include <bit>
#include <cmath>
#include <ranges>

namespace Fooyin::FakeBitrate {

namespace {
// Bands relative to a candidate base-rate Nyquist B: two bands below it
// give the natural slope, one band above it shows the drop.
constexpr double SlopeLo  = 0.68;
constexpr double SlopeMid = 0.82;
constexpr double SlopeHi  = 0.95;
constexpr double AboveLo  = 1.13;
constexpr double AboveHi  = 1.36;
// Above B and the leakage of ordinary resamplers: ffmpeg's default filter
// lets images through up to about 1.10 B.
constexpr double CrossLo = 1.11;
constexpr double CrossHi = 1.16;

double bandCentreOctaves(double lo1, double hi1, double lo2, double hi2)
{
    return std::log2(((lo2 + hi2) / 2.0) / ((lo1 + hi1) / 2.0));
}
} // namespace

HiResDetector::HiResDetector(const DetectorParams& params)
    : m_params{params}
{ }

std::optional<double> HiResDetector::kneeAt(const CellProfile& profile, double boundaryHz) const
{
    const auto low  = profile.mean(SlopeLo * boundaryHz, SlopeMid * boundaryHz);
    const auto mid  = profile.mean(SlopeMid * boundaryHz, SlopeHi * boundaryHz);
    const auto high = profile.mean(AboveLo * boundaryHz, AboveHi * boundaryHz);
    if(!low || !mid || !high || AboveHi * boundaryHz > profile.topHz()) {
        return {};
    }

    // Natural slope (dB/octave, positive = falling) extrapolated across the boundary.
    const double slope    = (*low - *mid) / bandCentreOctaves(SlopeLo, SlopeMid, SlopeMid, SlopeHi);
    const double expected = std::max(0.0, slope) * bandCentreOctaves(SlopeMid, SlopeHi, AboveLo, AboveHi);
    return (*mid - *high) - expected;
}

bool HiResDetector::contentCrosses(const CellProfile& profile, double boundaryHz, double contentDb) const
{
    const auto low = profile.mean(SlopeLo * boundaryHz, SlopeMid * boundaryHz);
    const auto mid = profile.mean(SlopeMid * boundaryHz, SlopeHi * boundaryHz);
    // Median: the wall itself may lie inside this band.
    const auto cross = profile.median(CrossLo * boundaryHz, CrossHi * boundaryHz);
    // Under a steep slope the noise floor alone would match the extrapolation.
    if(!low || !mid || !cross || *cross <= contentDb) {
        return false;
    }
    const double slope    = (*low - *mid) / bandCentreOctaves(SlopeLo, SlopeMid, SlopeMid, SlopeHi);
    const double expected = std::max(0.0, slope) * bandCentreOctaves(SlopeMid, SlopeHi, CrossLo, CrossHi);
    return (*mid - *cross) - expected <= m_params.hiresPassToleranceDb;
}

bool HiResDetector::contentContinuesTo(const CellProfile& profile, double lowerNyquist, double upperNyquist) const
{
    constexpr double GapLo = 1.02;
    constexpr double GapHi = 0.97;
    const auto gap = profile.median(GapLo * lowerNyquist, GapHi * upperNyquist);
    const auto mid = profile.mean(SlopeMid * lowerNyquist, SlopeHi * lowerNyquist);
    return gap && mid && *gap >= *mid - m_params.hiresGapToleranceDb;
}

HiResAnalysis HiResDetector::analyse(const SpectrumSummary& summary) const
{
    HiResAnalysis analysis;
    analysis.applicable = summary.sampleRate > 48000;
    if(!analysis.applicable || summary.meanPower.empty() || summary.windowsUsed == 0) {
        return analysis;
    }

    std::vector<float> cells = cellsFromPower(summary.meanPower, summary.binHz(), m_params.cellHz);
    const double ref         = midBandReference(cells, m_params.cellHz);
    clampCells(cells, ref - m_params.clampBelowMidDb);
    const CellProfile profile{cells, m_params.cellHz};

    const double edgeLevel = ref - m_params.hiresEdgeBelowRefDb;
    for(int i = profile.size() - 1; i >= 0; --i) {
        if(profile[i] > edgeLevel) {
            analysis.contentEdgeHz = (i + 1) * m_params.cellHz;
            break;
        }
    }

    // Smallest base rate whose Nyquist shows a knee explains the content,
    // unless the content goes on beyond that Nyquist.
    bool wallElsewhere{false};
    for(std::size_t i{0}; i < BaseSampleRates.size() && BaseSampleRates[i] < summary.sampleRate; ++i) {
        const int rate  = BaseSampleRates[i];
        const auto knee = kneeAt(profile, rate / 2.0);
        if(!knee) {
            continue;
        }
        analysis.edgeContrastDb = std::max(analysis.edgeContrastDb, *knee);
        if(*knee < m_params.hiresKneeDb) {
            continue;
        }

        // 44.1/48k (and their multiples) sit close together: a 48 kHz source
        // also shows a knee at 22.05 kHz, but still has content between the
        // two Nyquist frequencies.
        int sourceRate        = rate;
        const bool hasSibling = i % 2 == 0 && i + 1 < BaseSampleRates.size()
                             && BaseSampleRates[i + 1] < summary.sampleRate;
        if(hasSibling && contentContinuesTo(profile, rate / 2.0, BaseSampleRates[i + 1] / 2.0)) {
            sourceRate = BaseSampleRates[i + 1];
        }
        if(contentCrosses(profile, sourceRate / 2.0, edgeLevel)) {
            wallElsewhere = true;
            continue;
        }

        analysis.sourceRate     = sourceRate;
        analysis.edgeContrastDb = *knee;
        break;
    }

    analysis.limited = !analysis.sourceRate && analysis.contentEdgeHz > 0.0
                    && (analysis.contentEdgeHz <= m_params.hiresLimitedEdgeHz
                        || (wallElsewhere && analysis.contentEdgeHz <= m_params.hiresLimitedWallHz));
    return analysis;
}

void BitDepthAnalyzer::addLeftAligned(std::span<const int32_t> samples)
{
    for(const int32_t sample : samples) {
        m_bits |= static_cast<uint32_t>(sample);
    }
}

void BitDepthAnalyzer::addS16(std::span<const int16_t> samples)
{
    for(const int16_t sample : samples) {
        m_bits |= static_cast<uint32_t>(static_cast<uint16_t>(sample)) << 16U;
    }
}

int BitDepthAnalyzer::effectiveBits() const
{
    return m_bits == 0 ? 0 : 32 - std::countr_zero(m_bits);
}

} // namespace Fooyin::FakeBitrate
