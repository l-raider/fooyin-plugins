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

namespace Fooyin::FakeBitrate {

struct VerdictInputs
{
    StreamInfo stream;
    bool checkLossy{true};
    bool checkHiRes{true};
    double secondsSeen{0.0};
    uint64_t windowsUsed{0};
    CutoffAnalysis cutoff;
    HiResAnalysis hires;
    BitDepthAnalysis bits;
    CodecGridAnalysis grid;
};

/*!
 * Turns measurements into a verdict with evidence.
 *
 * Lossless axis: a wall alone never convicts. Supporting evidence families
 * are (1) digital silence above the wall, (2) the wall recurring in loud
 * segments, (3) a known encoder edge, (4) a codec frame grid at or above
 * the review ratio. LikelyTranscode needs DetectorParams::convictFamilies of
 * them. Near Nyquist, where mastering brick walls live too, it needs three
 * and one of them must be a codec grid. A grid
 * at or above the strong ratio convicts on its own, with or without a wall:
 * it reads the encoder's arithmetic, not its lowpass. A gentle slope is a mastering roll-off
 * unless the region above is digitally silent.
 *
 * Lossy axis: a wall far below what the declared bitrate class produces
 * means the file was transcoded from a lower bitrate.
 *
 * Hi-res axis (independent): upsampling and padded bit depth.
 */
[[nodiscard]] AnalysisResult decide(const VerdictInputs& inputs, const DetectorParams& params);

} // namespace Fooyin::FakeBitrate
