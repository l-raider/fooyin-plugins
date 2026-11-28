/*
 * Fooyin BPM Analyzer Plugin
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

// Eight-float vectors (GCC/Clang vector extensions) for the Beat This!
// model. Everything is always_inline so that it compiles with the target of
// the target_clones kernel that uses it (an out-of-line V8 function would
// use the baseline ABI).

#include <cstdint>
#include <cstring>

namespace Fooyin::BpmAnalyzer::BeatThis::Vec {

using V8 = float __attribute__((vector_size(32)));
using I8 = int32_t __attribute__((vector_size(32)));

#define BEATTHIS_INLINE inline __attribute__((always_inline))

#if defined(__x86_64__) && !defined(__clang__)
#define BEATTHIS_KERNEL __attribute__((target_clones("arch=x86-64-v3", "default")))
#else
#define BEATTHIS_KERNEL
#endif

BEATTHIS_INLINE V8 load(const float* p)
{
    V8 v;
    std::memcpy(&v, p, sizeof(V8));
    return v;
}

BEATTHIS_INLINE void store(float* p, V8 v)
{
    std::memcpy(p, &v, sizeof(V8));
}

BEATTHIS_INLINE V8 splat(float x)
{
    return V8{} + x;
}

//! mask ? a : b, lane by lane (mask lanes all ones or all zeros).
BEATTHIS_INLINE V8 select(I8 mask, V8 a, V8 b)
{
    return reinterpret_cast<V8>((mask & reinterpret_cast<I8>(a)) | (~mask & reinterpret_cast<I8>(b)));
}

BEATTHIS_INLINE V8 min(V8 a, V8 b)
{
    return select(a < b, a, b);
}

BEATTHIS_INLINE V8 max(V8 a, V8 b)
{
    return select(a > b, a, b);
}

BEATTHIS_INLINE float horizontalSum(V8 v)
{
    float sum{0.0F};
    for(int i{0}; i < 8; ++i) {
        sum += v[i];
    }
    return sum;
}

BEATTHIS_INLINE float horizontalMax(V8 v)
{
    float best = v[0];
    for(int i{1}; i < 8; ++i) {
        best = v[i] > best ? v[i] : best;
    }
    return best;
}

/*!
 * e^x (Cephes expf: range reduction by ln 2, degree-6 polynomial; about one
 * ulp). Inputs below -87.3 give 0; inputs are capped at 88 (e^88 ≈ 1.65e38),
 * where 2^n stays finite.
 */
BEATTHIS_INLINE V8 exp(V8 x)
{
    const V8 input = x;
    x              = min(max(x, splat(-87.3365447F)), splat(88.0F));
    // n = round(x / ln 2), as floor(x·log2(e) + 0.5).
    V8 fx        = x * 1.44269504088896341F + 0.5F;
    const I8 t   = __builtin_convertvector(fx, I8); // truncates
    V8 tf        = __builtin_convertvector(t, V8);
    tf           = select(tf > fx, tf - 1.0F, tf);
    const I8 n   = __builtin_convertvector(tf, I8);
    x            = x - tf * 0.693359375F - tf * -2.12194440e-4F;
    const V8 z   = x * x;
    V8 y         = splat(1.9875691500E-4F);
    y            = y * x + 1.3981999507E-3F;
    y            = y * x + 8.3334519073E-3F;
    y            = y * x + 4.1665795894E-2F;
    y            = y * x + 1.6666665459E-1F;
    y            = y * x + 5.0000001201E-1F;
    y            = y * z + x + 1.0F;
    const V8 pow = reinterpret_cast<V8>((n + 127) << 23);
    return select(input < -87.3365447F, V8{}, y * pow);
}

/*!
 * erf(x) as a rational function of x on [-4, 4] (the float approximation
 * used by Eigen and XLA; |error| below 1e-6). Saturates to ±1 outside.
 */
BEATTHIS_INLINE V8 erf(V8 x)
{
    x          = min(max(x, splat(-4.0F)), splat(4.0F));
    const V8 z = x * x;
    V8 p       = splat(-2.72614225801306e-10F);
    p          = p * z + 2.77068142495902e-08F;
    p          = p * z + -2.10102402082508e-06F;
    p          = p * z + -5.69250639462346e-05F;
    p          = p * z + -7.34990630326855e-04F;
    p          = p * z + -2.95459980854025e-03F;
    p          = p * z + -1.60960333262415e-02F;
    p          = p * x;
    V8 q       = splat(-1.45660718464996e-05F);
    q          = q * z + -2.13374055278905e-04F;
    q          = q * z + -1.68282697438203e-03F;
    q          = q * z + -7.37332916720468e-03F;
    q          = q * z + -1.42647390514189e-02F;
    return p / q;
}

//! nn.GELU() (exact form): x·(1 + erf(x/√2))/2.
BEATTHIS_INLINE V8 gelu(V8 x)
{
    return 0.5F * x * (1.0F + erf(x * 0.70710678118654752F));
}

} // namespace Fooyin::BpmAnalyzer::BeatThis::Vec
