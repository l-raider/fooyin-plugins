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

#include "fakebitratesettings.h"

#include <QColor>
#include <QString>

#include <array>

namespace Fooyin::FakeBitrate {

constexpr int PaletteSize = 256;
using PaletteLut          = std::array<QRgb, PaletteSize>;

/*!
 * Colour for a normalised level in [0, 1] (values outside are clamped).
 *
 * Sox: Rob Sykes' SoX palette (Spek's default).
 * Spectrum: Spek's modified Dan Bruton wavelength palette.
 * Magma: matplotlib magma (perceptually uniform).
 * Mono: black → white.
 */
[[nodiscard]] QRgb paletteColour(PaletteKind kind, double level);

//! Pre-sampled lookup table: index = level × 255.
[[nodiscard]] PaletteLut paletteLut(PaletteKind kind);

//! Translated display name.
[[nodiscard]] QString paletteName(PaletteKind kind);

} // namespace Fooyin::FakeBitrate
