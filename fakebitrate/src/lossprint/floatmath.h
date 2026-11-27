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

#include <cmath>

/*!
 * Single-precision maths that does not depend on the C library's float
 * functions.
 *
 * Their results differ between libm versions (glibc 2.43 made logf, log10f,
 * sqrtf and friends correctly rounded, and versioned the new symbols, so a
 * plugin linking them cannot load in an older runtime such as fooyin's
 * Flatpak). Evaluating in double and rounding once gives the correctly
 * rounded float result (barring astronomically rare double-rounding ties),
 * the same on every system, and matches the reference lossprint built
 * against a current libm (checked on 2·10⁶ inputs each).
 *
 * cosf is the exception: glibc's is not correctly rounded, and the Hann
 * window must match lossprint's to the bit, so the frontend keeps calling
 * it (an unversioned symbol, unchanged since glibc 2.28; a test compares
 * the windows with lossprint's).
 */
namespace Fooyin::FakeBitrate::Lossprint::FloatMath {

inline float log10(float x)
{
    return static_cast<float>(std::log10(static_cast<double>(x)));
}

inline float log2(float x)
{
    return static_cast<float>(std::log2(static_cast<double>(x)));
}

inline float exp(float x)
{
    return static_cast<float>(std::exp(static_cast<double>(x)));
}

inline float exp2(float x)
{
    return static_cast<float>(std::exp2(static_cast<double>(x)));
}

//! √(x² + y²): the squares and their sum are exact in double.
inline float hypot(float x, float y)
{
    const double dx = x;
    const double dy = y;
    return static_cast<float>(std::sqrt(dx * dx + dy * dy));
}

} // namespace Fooyin::FakeBitrate::Lossprint::FloatMath
