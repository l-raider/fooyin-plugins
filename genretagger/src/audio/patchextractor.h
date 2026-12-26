/*
 * Fooyin Genre Tagger Plugin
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

#include "melspectrogram.h"
#include "resampler.h"

#include <cstddef>
#include <functional>
#include <span>
#include <vector>

namespace Fooyin::GenreTagger {

//! Spectrogram frames Discogs-EffNet sees at once, about 2 seconds.
constexpr std::size_t PatchFrames = 128;
//! Values of one patch, frame by frame.
constexpr std::size_t PatchSize = PatchFrames * MelBands;

//! Turns decoded audio into the overlapping pieces of spectrogram Discogs-EffNet takes, block by block.
class PatchExtractor
{
public:
    using Sink = std::function<void(std::span<const float>)>;

    //! @p sink receives each patch (PatchSize values).
    PatchExtractor(int sampleRate, Sink sink);

    void addSamples(std::span<const float> interleaved, int channels);
    //! At the end of the audio. An incomplete last patch is dropped, as in Essentia.
    void finish();

private:
    static constexpr std::size_t PatchHop = 62;

    void addFrame(const MelSpectrogram::Frame& frame);

    Sink m_sink;
    Resampler m_resampler;
    MelSpectrogram m_spectrogram;
    std::vector<float> m_mono;
    std::vector<float> m_patch;
};

} // namespace Fooyin::GenreTagger
