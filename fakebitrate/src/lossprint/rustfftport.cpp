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

// This file must be compiled without floating-point contraction: every
// multiply and add below rounds separately, exactly as in rustfft, and the
// fused operations are spelled out with std::fma.

#include "rustfftport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace Fooyin::FakeBitrate::Lossprint {

namespace {

using C = std::complex<float>;

// ---- Lane operations (avx_vector.rs) ----

inline C add(C a, C b)
{
    return {a.real() + b.real(), a.imag() + b.imag()};
}

inline C sub(C a, C b)
{
    return {a.real() - b.real(), a.imag() - b.imag()};
}

//! Forward Rotation90: xor the real sign, then swap: (re, im) → (im, -re).
inline C rot(C a)
{
    return {a.imag(), -a.real()};
}

inline C neg(C a)
{
    return {-a.real(), -a.imag()};
}

//! mul_complex(left, right) = fmaddsub(dup_re(left), right, dup_im(left) · swap(right)).
inline C mul(C left, C right)
{
    const float rightTerm  = left.imag() * right.imag();  // real lane of the product
    const float imagTerm   = left.imag() * right.real();
    return {std::fma(left.real(), right.real(), -rightTerm), std::fma(left.real(), right.imag(), imagTerm)};
}

//! sqrt(0.5) in f32, broadcast by half_root2().
constexpr float HalfRoot2 = 0.70710677F;  // f32 sqrt(0.5), 0x3F3504F3

inline C scale(float factor, C a)
{
    return {factor * a.real(), factor * a.imag()};
}

inline C twiddle1(C a)  // apply_butterfly8_twiddle1
{
    return scale(HalfRoot2, add(rot(a), a));
}

inline C twiddle3(C a)  // apply_butterfly8_twiddle3
{
    return scale(HalfRoot2, sub(rot(a), a));
}

//! twiddles.rs compute_twiddle (forward).
C twiddle(std::size_t index, std::size_t length)
{
    const double constant = -2.0 * std::numbers::pi / static_cast<double>(length);
    const double angle    = constant * static_cast<double>(index);
    return {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))};
}

// ---- Column butterflies ----

std::array<C, 2> butterfly2(C a, C b)
{
    return {add(a, b), sub(a, b)};
}

std::array<C, 4> butterfly4(C r0, C r1, C r2, C r3)
{
    const auto [mid0, mid2] = butterfly2(r0, r2);
    const auto [mid1, mid3] = butterfly2(r1, r3);
    const C mid3Rotated     = rot(mid3);
    const auto [out0, out1] = butterfly2(mid0, mid1);
    const auto [out2, out3] = butterfly2(mid2, mid3Rotated);
    return {out0, out2, out1, out3};
}

std::array<C, 8> butterfly8(const std::array<C, 8>& rows)
{
    const auto mid0 = butterfly4(rows[0], rows[2], rows[4], rows[6]);
    auto mid1       = butterfly4(rows[1], rows[3], rows[5], rows[7]);
    mid1[1]         = twiddle1(mid1[1]);
    mid1[2]         = rot(mid1[2]);
    mid1[3]         = twiddle3(mid1[3]);
    const auto [o0, o1] = butterfly2(mid0[0], mid1[0]);
    const auto [o2, o3] = butterfly2(mid0[1], mid1[1]);
    const auto [o4, o5] = butterfly2(mid0[2], mid1[2]);
    const auto [o6, o7] = butterfly2(mid0[3], mid1[3]);
    return {o0, o2, o4, o6, o1, o3, o5, o7};
}

struct Twiddles
{
    std::array<C, 6> of32;  // compute_twiddle(1, 2, 3, 5, 6, 7 of 32)
    std::array<C, 2> of16;  // compute_twiddle(1, 3 of 16)
};

const Twiddles& butterflyTwiddles()
{
    static const Twiddles twiddles{
        .of32 = {twiddle(1, 32), twiddle(2, 32), twiddle(3, 32), twiddle(5, 32), twiddle(6, 32), twiddle(7, 32)},
        .of16 = {twiddle(1, 16), twiddle(3, 16)}};
    return twiddles;
}

//! column_butterfly16_loadfn
std::array<C, 16> butterfly16(const std::array<C, 16>& in)
{
    const auto& t = butterflyTwiddles().of16;
    auto mid1     = butterfly4(in[1], in[5], in[9], in[13]);
    mid1[1]       = mul(mid1[1], t[0]);
    mid1[2]       = twiddle1(mid1[2]);
    mid1[3]       = mul(mid1[3], t[1]);
    auto mid2     = butterfly4(in[2], in[6], in[10], in[14]);
    mid2[1]       = twiddle1(mid2[1]);
    mid2[2]       = rot(mid2[2]);
    mid2[3]       = twiddle3(mid2[3]);
    auto mid3     = butterfly4(in[3], in[7], in[11], in[15]);
    mid3[1]       = mul(mid3[1], t[1]);
    mid3[2]       = twiddle3(mid3[2]);
    mid3[3]       = mul(mid3[3], neg(t[0]));
    const auto mid0 = butterfly4(in[0], in[4], in[8], in[12]);

    std::array<C, 16> out{};
    for(std::size_t i{0}; i < 4; ++i) {
        const auto o = butterfly4(mid0[i], mid1[i], mid2[i], mid3[i]);
        out[i]       = o[0];
        out[i + 4]   = o[1];
        out[i + 8]   = o[2];
        out[i + 12]  = o[3];
    }
    return out;
}

//! column_butterfly32_loadfn
std::array<C, 32> butterfly32(const std::array<C, 32>& in)
{
    const auto& t = butterflyTwiddles().of32;
    auto mid1     = butterfly4(in[1], in[9], in[17], in[25]);
    mid1[1]       = mul(mid1[1], t[0]);
    mid1[2]       = mul(mid1[2], t[1]);
    mid1[3]       = mul(mid1[3], t[2]);
    auto mid2     = butterfly4(in[2], in[10], in[18], in[26]);
    mid2[1]       = mul(mid2[1], t[1]);
    mid2[2]       = twiddle1(mid2[2]);
    mid2[3]       = mul(mid2[3], t[4]);
    auto mid3     = butterfly4(in[3], in[11], in[19], in[27]);
    mid3[1]       = mul(mid3[1], t[2]);
    mid3[2]       = mul(mid3[2], t[4]);
    mid3[3]       = mul(mid3[3], rot(t[0]));
    auto mid4     = butterfly4(in[4], in[12], in[20], in[28]);
    mid4[1]       = twiddle1(mid4[1]);
    mid4[2]       = rot(mid4[2]);
    mid4[3]       = twiddle3(mid4[3]);
    auto mid5     = butterfly4(in[5], in[13], in[21], in[29]);
    mid5[1]       = mul(mid5[1], t[3]);
    mid5[2]       = mul(mid5[2], rot(t[1]));
    mid5[3]       = mul(mid5[3], rot(t[5]));
    auto mid6     = butterfly4(in[6], in[14], in[22], in[30]);
    mid6[1]       = mul(mid6[1], t[4]);
    mid6[2]       = twiddle3(mid6[2]);
    mid6[3]       = mul(mid6[3], neg(t[1]));
    auto mid7     = butterfly4(in[7], in[15], in[23], in[31]);
    mid7[1]       = mul(mid7[1], t[5]);
    mid7[2]       = mul(mid7[2], rot(t[4]));
    mid7[3]       = mul(mid7[3], neg(t[3]));
    const auto mid0 = butterfly4(in[0], in[8], in[16], in[24]);

    std::array<C, 32> out{};
    for(std::size_t i{0}; i < 4; ++i) {
        const auto o = butterfly8({mid0[i], mid1[i], mid2[i], mid3[i], mid4[i], mid5[i], mid6[i], mid7[i]});
        for(std::size_t k{0}; k < 8; ++k) {
            out[i + 4 * k] = o[k];
        }
    }
    return out;
}

// ---- Base butterflies (avx32_butterflies.rs) ----

//! Butterfly256Avx: FFT-8 down 32 columns, twiddles, FFT-32 along the 8 rows.
void butterfly256(std::span<const C> in, std::span<C> out)
{
    static const auto twiddles = [] {
        std::array<C, 8 * 32> table{};
        for(std::size_t r{0}; r < 8; ++r) {
            for(std::size_t c{0}; c < 32; ++c) {
                table[r * 32 + c] = twiddle(r * c, 256);
            }
        }
        return table;
    }();
    std::array<std::array<C, 32>, 8> rows{};
    for(std::size_t c{0}; c < 32; ++c) {
        std::array<C, 8> column{};
        for(std::size_t r{0}; r < 8; ++r) {
            column[r] = in[c + 32 * r];
        }
        auto mid = butterfly8(column);
        for(std::size_t r{1}; r < 8; ++r) {
            mid[r] = mul(mid[r], twiddles[r * 32 + c]);
        }
        for(std::size_t r{0}; r < 8; ++r) {
            rows[r][c] = mid[r];
        }
    }
    for(std::size_t r{0}; r < 8; ++r) {
        const auto result = butterfly32(rows[r]);
        for(std::size_t k{0}; k < 32; ++k) {
            out[r + 8 * k] = result[k];
        }
    }
}

//! Butterfly512Avx: FFT-16 down 32 columns, twiddles, FFT-32 along the 16 rows.
void butterfly512(std::span<const C> in, std::span<C> out)
{
    static const auto twiddles = [] {
        std::array<C, 16 * 32> table{};
        for(std::size_t r{0}; r < 16; ++r) {
            for(std::size_t c{0}; c < 32; ++c) {
                table[r * 32 + c] = twiddle(r * c, 512);
            }
        }
        return table;
    }();
    std::array<std::array<C, 32>, 16> rows{};
    for(std::size_t c{0}; c < 32; ++c) {
        std::array<C, 16> column{};
        for(std::size_t r{0}; r < 16; ++r) {
            column[r] = in[c + 32 * r];
        }
        auto mid = butterfly16(column);
        for(std::size_t r{1}; r < 16; ++r) {
            mid[r] = mul(mid[r], twiddles[r * 32 + c]);
        }
        for(std::size_t r{0}; r < 16; ++r) {
            rows[r][c] = mid[r];
        }
    }
    for(std::size_t r{0}; r < 16; ++r) {
        const auto result = butterfly32(rows[r]);
        for(std::size_t k{0}; k < 32; ++k) {
            out[r + 16 * k] = result[k];
        }
    }
}

} // namespace

RustFft::RustFft(int size)
    : m_size{size}
    , m_base{0}
    , m_scratch(static_cast<std::size_t>(std::max(size, 0)) * 2)
{
    std::vector<int> radixes;  // innermost first
    switch(size) {
        case 512:
            m_base = 512;
            break;
        case 1024:
            m_base  = 256;
            radixes = {4};
            break;
        case 2048:
            m_base  = 256;
            radixes = {8};
            break;
        case 4096:
            m_base  = 512;
            radixes = {8};
            break;
        case 8192:
            m_base  = 256;
            radixes = {8, 4};
            break;
        default:
            m_size = 0;
            return;
    }
    // mixedradix_gen_data: twiddle (row, column) = compute_twiddle(row · column, rows · n).
    auto n = static_cast<std::size_t>(m_base);
    for(const int rows : radixes) {
        const std::size_t length = n * static_cast<std::size_t>(rows);
        Stage stage{.rows = rows, .twiddles = std::vector<C>(length)};
        for(std::size_t r{1}; r < static_cast<std::size_t>(rows); ++r) {
            for(std::size_t c{0}; c < n; ++c) {
                stage.twiddles[r * n + c] = twiddle(r * c, length);
            }
        }
        m_stages.push_back(std::move(stage));
        n = length;
    }
}

bool RustFft::supports(int size)
{
    return size == 512 || size == 1024 || size == 2048 || size == 4096 || size == 8192;
}

void RustFft::transformLevel(std::span<C> data, std::size_t stage, std::span<C> scratch) const
{
    if(stage == 0) {
        const auto copy = scratch.first(data.size());
        std::copy(data.begin(), data.end(), copy.begin());
        if(m_base == 256) {
            butterfly256(copy, data);
        }
        else {
            butterfly512(copy, data);
        }
        return;
    }

    // MixedRadix{rows}xnAvx: FFT-rows down the columns of a rows × n array
    // (the twiddle is the left operand here), the inner FFT along each row,
    // then a transpose.
    const Stage& level       = m_stages[stage - 1];
    const auto rows          = static_cast<std::size_t>(level.rows);
    const std::size_t length = data.size();
    const std::size_t n      = length / rows;
    for(std::size_t c{0}; c < n; ++c) {
        if(rows == 8) {
            std::array<C, 8> column{};
            for(std::size_t i{0}; i < 8; ++i) {
                column[i] = data[c + n * i];
            }
            const auto out = butterfly8(column);
            data[c]        = out[0];
            for(std::size_t i{1}; i < 8; ++i) {
                data[c + n * i] = mul(level.twiddles[i * n + c], out[i]);
            }
        }
        else {
            const auto out = butterfly4(data[c], data[c + n], data[c + 2 * n], data[c + 3 * n]);
            data[c]        = out[0];
            for(std::size_t i{1}; i < 4; ++i) {
                data[c + n * i] = mul(level.twiddles[i * n + c], out[i]);
            }
        }
    }
    for(std::size_t r{0}; r < rows; ++r) {
        transformLevel(data.subspan(r * n, n), stage - 1, scratch.subspan(length));
    }
    for(std::size_t r{0}; r < rows; ++r) {
        for(std::size_t k{0}; k < n; ++k) {
            scratch[r + rows * k] = data[r * n + k];
        }
    }
    std::copy_n(scratch.begin(), length, data.begin());
}

void RustFft::transform(std::span<std::complex<float>> data) const
{
    if(m_size == 0 || std::cmp_not_equal(data.size(), m_size)) {
        return;
    }
    transformLevel(data, m_stages.size(), m_scratch);
}

} // namespace Fooyin::FakeBitrate::Lossprint
