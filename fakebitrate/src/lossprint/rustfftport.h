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

#include <complex>
#include <cstdint>
#include <span>
#include <vector>

namespace Fooyin::FakeBitrate::Lossprint {

/*!
 * Forward FFT that reproduces rustfft 6.4's AVX+FMA results bit for bit, for
 * the power-of-two sizes lossprint uses (512 to 8192).
 *
 * lossprint scores log-magnitude spectrograms, and in quiet bins the last
 * bits of the FFT decide the log value, so the model only agrees with the
 * Rust tool when the FFT rounds the same way. This follows the plans rustfft's
 * AVX planner builds (avx/avx_planner.rs):
 *
 *   512  Butterfly512 (16 × 32)        2048 MixedRadix8xn(Butterfly256)
 *   1024 MixedRadix4xn(Butterfly256)   4096 MixedRadix8xn(Butterfly512)
 *   8192 MixedRadix4xn(MixedRadix8xn(Butterfly256))
 *
 * with Butterfly256 = 8 × 32. Every SIMD operation is evaluated lane by lane
 * with the same rounding: adds and subtracts as is, complex products as
 * fmaddsub(re(a)·b, im(a)·swap(b)) (avx_vector.rs mul_complex), rotations by
 * ±90° exactly, the ±45° twiddles as √½·(rot(x) ± x), and twiddle factors as
 * f64 cos/sin rounded to f32 (twiddles.rs compute_twiddle).
 */
class RustFft
{
public:
    //! @p size must be 512, 1024, 2048, 4096 or 8192.
    explicit RustFft(int size);

    [[nodiscard]] int size() const
    {
        return m_size;
    }
    [[nodiscard]] static bool supports(int size);

    void transform(std::span<std::complex<float>> data) const;

private:
    struct Stage
    {
        int rows{0};                                 // 4 or 8
        std::vector<std::complex<float>> twiddles;  // [row][column], row 0 unused
    };

    void transformLevel(std::span<std::complex<float>> data, std::size_t stage,
                        std::span<std::complex<float>> scratch) const;

    int m_size;
    int m_base;                  // 256 or 512
    std::vector<Stage> m_stages;  // innermost first
    mutable std::vector<std::complex<float>> m_scratch;
};

} // namespace Fooyin::FakeBitrate::Lossprint
