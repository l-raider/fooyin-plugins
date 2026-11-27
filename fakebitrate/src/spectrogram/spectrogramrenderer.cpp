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

#include "spectrogramrenderer.h"

#include "spectrogram/axes.h"
#include "spectrogram/palette.h"

#include <algorithm>
#include <cmath>

namespace Fooyin::FakeBitrate {

namespace {
struct IndexRange
{
    int first;
    int last;  // inclusive
};
} // namespace

ViewRange fullRange(const SpectrogramData& data)
{
    return {.startSeconds = 0.0, .endSeconds = data.durationSeconds(), .loHz = 0.0, .hiHz = data.nyquistHz()};
}

QImage renderSpectrogram(const SpectrogramData& data, const RenderOptions& options, QSize size)
{
    if(size.isEmpty()) {
        return {};
    }
    QImage image{size, QImage::Format_RGB32};
    image.fill(Qt::black);
    if(!data.isValid() || data.readyColumns() == 0 || options.range.endSeconds <= options.range.startSeconds) {
        return image;
    }

    const int width  = size.width();
    const int height = size.height();

    // ---- Columns per pixel x ----
    const double colsPerSecond = data.columns() / std::max(1e-9, data.durationSeconds());
    std::vector<IndexRange> cols(static_cast<std::size_t>(width));
    for(int x{0}; x < width; ++x) {
        const double t0 = std::lerp(options.range.startSeconds, options.range.endSeconds, static_cast<double>(x) / width);
        const double t1 = std::lerp(options.range.startSeconds, options.range.endSeconds, static_cast<double>(x + 1) / width);
        int first       = static_cast<int>(std::floor(t0 * colsPerSecond));
        int last        = static_cast<int>(std::ceil(t1 * colsPerSecond)) - 1;
        first           = std::clamp(first, 0, data.columns() - 1);
        last            = std::clamp(std::max(last, first), 0, data.columns() - 1);
        cols[static_cast<std::size_t>(x)] = {first, last};
    }

    // ---- Bins per pixel row y (y = 0 is the top) ----
    const FrequencyScale scale{options.range.loHz, options.range.hiHz, options.logFrequency};
    const double binHz = data.binHz();
    std::vector<IndexRange> rows(static_cast<std::size_t>(height));
    for(int y{0}; y < height; ++y) {
        const double hzLo = scale.toHz(1.0 - static_cast<double>(y + 1) / height);
        const double hzHi = scale.toHz(1.0 - static_cast<double>(y) / height);
        int first         = static_cast<int>(std::ceil(hzLo / binHz));
        int last          = static_cast<int>(std::floor(hzHi / binHz));
        if(last < first) {
            first = last = static_cast<int>(std::lround((hzLo + hzHi) / 2.0 / binHz));
        }
        rows[static_cast<std::size_t>(y)] = {std::clamp(first, 0, data.bins() - 1), std::clamp(last, 0, data.bins() - 1)};
    }

    // ---- Level → palette index LUT over the 256 quantised levels ----
    const PaletteLut palette = paletteLut(options.palette);
    std::array<QRgb, 256> colourForLevel{};
    const double range = std::max(1e-6, options.maxDb - options.minDb);
    for(int level{0}; level < 256; ++level) {
        const double db = SpectrogramData::dequantise(static_cast<uint8_t>(level));
        const double t  = std::clamp((db - options.minDb) / range, 0.0, 1.0);
        colourForLevel[static_cast<std::size_t>(level)]
            = palette[static_cast<std::size_t>(std::lround(t * (PaletteSize - 1)))];
    }

    const auto levels = data.view();
    const int ready   = data.readyColumns();
    for(int y{0}; y < height; ++y) {
        auto* line            = reinterpret_cast<QRgb*>(image.scanLine(y));
        const IndexRange bins = rows[static_cast<std::size_t>(y)];
        for(int x{0}; x < width; ++x) {
            const IndexRange span = cols[static_cast<std::size_t>(x)];
            if(span.first >= ready) {
                continue;
            }
            uint8_t best{0};
            for(int c{span.first}; c <= std::min(span.last, ready - 1); ++c) {
                for(int b{bins.first}; b <= bins.last; ++b) {
                    best = std::max(best, levels[static_cast<std::size_t>(c), static_cast<std::size_t>(b)]);
                }
            }
            line[x] = colourForLevel[best];
        }
    }
    return image;
}

} // namespace Fooyin::FakeBitrate
