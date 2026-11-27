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
#include "analysis/codecgrid.h"
#include "analysis/detectorparams.h"
#include "analysis/hiresdetector.h"
#include "analysis/spectrumaccumulator.h"
#include "lossprint/lossprint.h"

#include <optional>
#include <span>

namespace Fooyin::FakeBitrate {

struct AnalysisOptions
{
    DetectorParams params;
    bool checkLossy{true};
    bool checkHiRes{true};
    bool checkCodecGrid{true};  ///< Lossless input only
    bool useLossprint{true};    ///< lossprint neural classifier on lossless input
    bool useLossprintLossy{true}; ///< lossprint's bitrate estimate on MP3 and AAC input

    friend bool operator==(const AnalysisOptions&, const AnalysisOptions&) = default;
};

/*!
 * Facade over the whole analysis pipeline for one track.
 *
 * Decoder-agnostic: callers push float frames for the spectrum and, when the
 * source is integer PCM, the same samples left-aligned for the bit-depth
 * check. Lossless input also keeps a mono excerpt for the codec-grid check. finish() runs every detector and returns the verdict.
 */
class TrackAnalyzer
{
public:
    TrackAnalyzer(const StreamInfo& stream, const AnalysisOptions& options);

    [[nodiscard]] bool isValid() const;

    void addFloat(std::span<const float> interleaved);
    void addLeftAligned(std::span<const int32_t> samples);
    void addS16(std::span<const int16_t> samples);
    void markDiscontinuity();

    [[nodiscard]] AnalysisResult finish();

private:
    StreamInfo m_stream;
    AnalysisOptions m_options;
    SpectrumAccumulator m_accumulator;
    BitDepthAnalyzer m_bits;
    std::optional<Grid::ExcerptCollector> m_excerpt;
    std::optional<Lossprint::ClipCollector> m_lossprint;
};

} // namespace Fooyin::FakeBitrate
