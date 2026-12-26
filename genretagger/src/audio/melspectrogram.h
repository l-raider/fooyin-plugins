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

#include <array>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace Fooyin::GenreTagger {

constexpr std::size_t MelBands = 96;

/*!
 * The input of Discogs-EffNet as Essentia's TensorflowInputMusiCNN computes it
 * from 16 kHz mono audio: frames of 512 samples every 256 samples, symmetric
 * Hann window, power spectrum, 96 triangular bands on Slaney's mel scale up to
 * 8 kHz, then log10(1 + 10000 x).
 */
class MelSpectrogram
{
public:
    using Frame = std::array<float, MelBands>;
    using Sink  = std::function<void(const Frame&)>;

    MelSpectrogram();

    //! Passes every frame that is complete to @p sink.
    void add(std::span<const float> samples, const Sink& sink);
    //! Passes on the last frames, filled up with silence.
    void finish(const Sink& sink);

private:
    static constexpr std::size_t FrameSize = 512;
    static constexpr std::size_t HopSize   = 256;
    static constexpr std::size_t BinCount  = FrameSize / 2 + 1;

    struct Band
    {
        std::size_t firstBin{0};
        std::vector<float> weights;
    };

    void computeFrame(std::size_t start, const Sink& sink);
    void computePowerSpectrum();

    std::array<float, FrameSize> m_window{};
    std::array<Band, MelBands> m_bands;
    std::array<std::complex<float>, FrameSize> m_twiddles{};
    std::array<std::size_t, FrameSize / 2> m_bitReversed{};

    std::vector<float> m_pending;
    uint64_t m_samples{0};
    uint64_t m_frames{0};
    std::array<float, FrameSize> m_input{};
    std::array<std::complex<float>, FrameSize / 2> m_fft{};
    std::array<float, BinCount> m_power{};
};

} // namespace Fooyin::GenreTagger
