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

#include "palette.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace Fooyin::FakeBitrate {

namespace {

int channel(double value)
{
    return std::clamp(static_cast<int>(value * 255.0 + 0.5), 0, 255);
}

// SoX palette by Rob Sykes, as used by Spek (spek-palette.cc).
QRgb soxColour(double level)
{
    using std::numbers::pi;
    const double r = level < 0.13 ? 0.0 : level < 0.73 ? std::sin((level - 0.13) / 0.60 * pi / 2.0) : 1.0;
    const double g = level < 0.60 ? 0.0 : level < 0.91 ? std::sin((level - 0.60) / 0.31 * pi / 2.0) : 1.0;
    const double b = level < 0.60 ? 0.5 * std::sin(level / 0.60 * pi) : level < 0.78 ? 0.0 : (level - 0.78) / 0.22;
    return qRgb(channel(r), channel(g), channel(b));
}

// Spek's modified Dan Bruton wavelength palette.
QRgb spectrumColour(double level)
{
    const double l = level * 0.6625;
    double r{0.0};
    double g{0.0};
    double b{0.0};
    if(l < 0.15) {
        r = (0.15 - l) / (0.15 + 0.075);
        b = 1.0;
    }
    else if(l < 0.275) {
        g = (l - 0.15) / (0.275 - 0.15);
        b = 1.0;
    }
    else if(l < 0.325) {
        g = 1.0;
        b = (0.325 - l) / (0.325 - 0.275);
    }
    else if(l < 0.5) {
        r = (l - 0.325) / (0.5 - 0.325);
        g = 1.0;
    }
    else {
        r = 1.0;
        g = (0.6625 - l) / (0.6625 - 0.5);
    }
    // Fade to black at the bottom of the range.
    const double fade = l < 0.1 ? l / 0.1 : 1.0;
    return qRgb(channel(r * fade), channel(g * fade), channel(b * fade));
}

QRgb gradientColour(std::span<const std::pair<double, QRgb>> stops, double level)
{
    const auto upper = std::ranges::find_if(stops, [level](const auto& stop) { return stop.first >= level; });
    if(upper == stops.begin()) {
        return upper->second;
    }
    if(upper == stops.end()) {
        return stops.back().second;
    }
    const auto lower = std::prev(upper);
    const double t   = (level - lower->first) / (upper->first - lower->first);
    const auto mix   = [t](int a, int b) { return static_cast<int>(std::lround(a + (b - a) * t)); };
    return qRgb(mix(qRed(lower->second), qRed(upper->second)), mix(qGreen(lower->second), qGreen(upper->second)),
                mix(qBlue(lower->second), qBlue(upper->second)));
}

constexpr std::array<std::pair<double, QRgb>, 9> MagmaStops{{
    {0.000, 0xff000004},
    {0.125, 0xff1c1044},
    {0.250, 0xff4f127b},
    {0.375, 0xff812581},
    {0.500, 0xffb5367a},
    {0.625, 0xffe55964},
    {0.750, 0xfffb8761},
    {0.875, 0xfffec287},
    {1.000, 0xfffcfdbf},
}};

} // namespace

QRgb paletteColour(PaletteKind kind, double level)
{
    level = std::clamp(level, 0.0, 1.0);
    switch(kind) {
        case PaletteKind::Sox:
            return soxColour(level);
        case PaletteKind::Spectrum:
            return spectrumColour(level);
        case PaletteKind::Magma:
            return gradientColour(MagmaStops, level);
        case PaletteKind::Mono:
            return qRgb(channel(level), channel(level), channel(level));
    }
    std::unreachable();
}

PaletteLut paletteLut(PaletteKind kind)
{
    PaletteLut lut{};
    for(int i{0}; i < PaletteSize; ++i) {
        lut[static_cast<std::size_t>(i)] = paletteColour(kind, static_cast<double>(i) / (PaletteSize - 1));
    }
    return lut;
}

QString paletteName(PaletteKind kind)
{
    switch(kind) {
        case PaletteKind::Sox:
            return QCoreApplication::translate("FakeBitrate", "SoX (Spek)");
        case PaletteKind::Spectrum:
            return QCoreApplication::translate("FakeBitrate", "Spectrum");
        case PaletteKind::Magma:
            return QCoreApplication::translate("FakeBitrate", "Magma");
        case PaletteKind::Mono:
            return QCoreApplication::translate("FakeBitrate", "Mono");
    }
    std::unreachable();
}

} // namespace Fooyin::FakeBitrate
