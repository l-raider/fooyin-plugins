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

#include <cstdint>
#include <span>
#include <vector>

namespace Fooyin::GenreTagger {

//! The rate Discogs-EffNet was trained on.
constexpr int ModelSampleRate = 16000;

/*!
 * Mixes audio down to mono and resamples it to 16 kHz, block by block.
 *
 * Uses plain linear interpolation without a filter, because the training data
 * of the models was made that way (Essentia's MonoLoader with
 * resampleQuality=4, which is libsamplerate's SRC_LINEAR). A better resampler
 * gives results further from the original ones.
 */
class Resampler
{
public:
    explicit Resampler(int sampleRate);

    //! Appends the 16 kHz samples that are ready to @p out.
    void add(std::span<const float> interleaved, int channels, std::vector<float>& out);
    //! Appends the last samples, at the end of the audio.
    void finish(std::vector<float>& out);

private:
    void emitReady(std::vector<float>& out, bool finishing);

    bool m_resamples;
    double m_step;                //!< Input samples per output sample
    std::vector<float> m_pending; //!< Mono input that is still needed
    uint64_t m_base{0};           //!< Position of its first sample
    uint64_t m_next{0};           //!< Number of the next output sample
};

} // namespace Fooyin::GenreTagger
