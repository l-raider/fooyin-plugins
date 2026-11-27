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
#include "spectrogram/spectrogramdata.h"

#include <QImage>
#include <QSize>

namespace Fooyin::FakeBitrate {

//! Visible region of a spectrogram.
struct ViewRange
{
    double startSeconds{0.0};
    double endSeconds{0.0};
    double loHz{0.0};
    double hiHz{0.0};

    friend bool operator==(const ViewRange&, const ViewRange&) = default;
};

struct RenderOptions
{
    double minDb{-120.0};
    double maxDb{0.0};
    PaletteKind palette{PaletteKind::Sox};
    bool logFrequency{false};
    ViewRange range;

    friend bool operator==(const RenderOptions&, const RenderOptions&) = default;
};

//! Full-track, full-band range for @p data.
[[nodiscard]] ViewRange fullRange(const SpectrogramData& data);

/*!
 * Renders the visible range to an image of @p size pixels (top row = highest
 * frequency). Each pixel takes the maximum level of the columns and bins it
 * covers, which keeps narrow lowpass edges and tones visible at any size;
 * pixels narrower than a bin use the nearest bin. Columns not generated yet
 * are black.
 */
[[nodiscard]] QImage renderSpectrogram(const SpectrogramData& data, const RenderOptions& options, QSize size);

} // namespace Fooyin::FakeBitrate
