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

#include "axes.h"

#include <algorithm>
#include <array>
#include <cmath>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {

namespace {
constexpr std::array FrequencySteps{100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0, 50000.0};
constexpr std::array TimeSteps{0.1,  0.2,   0.5,   1.0,   2.0,    5.0,    10.0,  15.0,
                               30.0, 60.0, 120.0, 300.0, 600.0, 1200.0, 1800.0, 3600.0};
constexpr std::array DecibelSteps{1.0, 2.0, 5.0, 10.0, 20.0, 50.0};
constexpr std::array LogFrequencyTicks{20.0,   50.0,   100.0,   200.0,   500.0,   1000.0,  2000.0,
                                       5000.0, 10000.0, 20000.0, 50000.0, 100000.0};

QString frequencyTickLabel(double hz)
{
    if(hz >= 1000.0) {
        const double khz = hz / 1000.0;
        return std::abs(khz - std::round(khz)) < 1e-9 ? u"%1 kHz"_s.arg(static_cast<int>(std::round(khz)))
                                                       : u"%1 kHz"_s.arg(khz, 0, 'f', 1);
    }
    return hz <= 0.0 ? u"0"_s : u"%1 Hz"_s.arg(static_cast<int>(std::round(hz)));
}
} // namespace

FrequencyScale::FrequencyScale(double loHz, double hiHz, bool logarithmic)
    : m_lo{logarithmic ? std::max(loHz, LogFrequencyFloorHz) : loHz}
    , m_hi{std::max(hiHz, m_lo + 1.0)}
    , m_log{logarithmic}
{ }

double FrequencyScale::toPosition(double hz) const
{
    if(m_log) {
        return std::log(std::max(hz, LogFrequencyFloorHz) / m_lo) / std::log(m_hi / m_lo);
    }
    return (hz - m_lo) / (m_hi - m_lo);
}

double FrequencyScale::toHz(double position) const
{
    if(m_log) {
        return m_lo * std::pow(m_hi / m_lo, position);
    }
    return m_lo + position * (m_hi - m_lo);
}

std::vector<double> rulerValues(double min, double max, double pixelsPerUnit, double minSpacingPx,
                                std::span<const double> steps)
{
    if(steps.empty() || max <= min || pixelsPerUnit <= 0.0) {
        return {};
    }

    const auto it   = std::ranges::find_if(steps, [&](double step) { return step * pixelsPerUnit >= minSpacingPx; });
    const double step = it != steps.end() ? *it : steps.back();

    std::vector<double> values;
    for(double v = std::ceil(min / step - 1e-9) * step; v <= max + 1e-9; v += step) {
        values.push_back(v);
    }
    return values;
}

std::vector<Tick> frequencyTicks(const FrequencyScale& scale, double axisPixels, double minSpacingPx)
{
    std::vector<Tick> ticks;
    if(scale.isLogarithmic()) {
        double lastPos = -1e9;
        for(const double hz : LogFrequencyTicks) {
            if(hz < scale.loHz() || hz > scale.hiHz()) {
                continue;
            }
            const double pos = scale.toPosition(hz) * axisPixels;
            if(pos - lastPos >= minSpacingPx) {
                ticks.push_back({hz, frequencyTickLabel(hz)});
                lastPos = pos;
            }
        }
        return ticks;
    }

    const double perHz = axisPixels / (scale.hiHz() - scale.loHz());
    for(const double hz : rulerValues(scale.loHz(), scale.hiHz(), perHz, minSpacingPx, FrequencySteps)) {
        ticks.push_back({hz, frequencyTickLabel(hz)});
    }
    return ticks;
}

std::vector<Tick> timeTicks(double startSeconds, double endSeconds, double axisPixels, double minSpacingPx)
{
    std::vector<Tick> ticks;
    if(endSeconds <= startSeconds) {
        return ticks;
    }
    const double perSecond = axisPixels / (endSeconds - startSeconds);
    for(const double t : rulerValues(startSeconds, endSeconds, perSecond, minSpacingPx, TimeSteps)) {
        ticks.push_back({t, formatTime(t)});
    }
    return ticks;
}

std::vector<Tick> decibelTicks(double minDb, double maxDb, double axisPixels, double minSpacingPx)
{
    std::vector<Tick> ticks;
    if(maxDb <= minDb) {
        return ticks;
    }
    const double perDb = axisPixels / (maxDb - minDb);
    for(const double db : rulerValues(minDb, maxDb, perDb, minSpacingPx, DecibelSteps)) {
        ticks.push_back({db, u"%1 dB"_s.arg(static_cast<int>(std::round(db)))});
    }
    return ticks;
}

QString formatFrequency(double hz)
{
    if(hz >= 1000.0) {
        return u"%1 kHz"_s.arg(hz / 1000.0, 0, 'f', 2);
    }
    return u"%1 Hz"_s.arg(static_cast<int>(std::round(hz)));
}

QString formatTime(double seconds)
{
    const double clamped = std::max(0.0, seconds);
    if(clamped < 10.0 && std::abs(clamped - std::round(clamped)) > 1e-6) {
        return u"0:%1"_s.arg(clamped, 4, 'f', 1, u'0');
    }
    const auto total = static_cast<long long>(std::floor(clamped + 1e-6));
    const long long h = total / 3600;
    const long long m = (total % 3600) / 60;
    const long long s = total % 60;
    if(h > 0) {
        return u"%1:%2:%3"_s.arg(h).arg(m, 2, 10, u'0').arg(s, 2, 10, u'0');
    }
    return u"%1:%2"_s.arg(m).arg(s, 2, 10, u'0');
}

} // namespace Fooyin::FakeBitrate
