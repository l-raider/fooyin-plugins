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

#include <QString>

#include <span>
#include <vector>

namespace Fooyin::FakeBitrate {

//! Lowest frequency shown on a logarithmic axis.
constexpr double LogFrequencyFloorHz = 20.0;

/*!
 * Maps frequencies to a [0, 1] axis position (0 = bottom) and back.
 * Linear covers [loHz, hiHz]; log covers [max(loHz, 20 Hz), hiHz].
 */
class FrequencyScale
{
public:
    FrequencyScale(double loHz, double hiHz, bool logarithmic);

    [[nodiscard]] double toPosition(double hz) const;
    [[nodiscard]] double toHz(double position) const;

    [[nodiscard]] double loHz() const
    {
        return m_lo;
    }
    [[nodiscard]] double hiHz() const
    {
        return m_hi;
    }
    [[nodiscard]] bool isLogarithmic() const
    {
        return m_log;
    }

private:
    double m_lo;
    double m_hi;
    bool m_log;
};

struct Tick
{
    double value;
    QString label;
};

/*!
 * Spek's ruler algorithm: the first step whose spacing on screen is at least
 * @p minSpacingPx is used; ticks are placed at multiples of that step within
 * [min, max]. @p pixelsPerUnit converts values to pixels.
 */
[[nodiscard]] std::vector<double> rulerValues(double min, double max, double pixelsPerUnit, double minSpacingPx,
                                              std::span<const double> steps);

//! Ticks for a linear frequency axis ("0", "2k", ... in kHz).
[[nodiscard]] std::vector<Tick> frequencyTicks(const FrequencyScale& scale, double axisPixels, double minSpacingPx);

//! Ticks for a time axis in m:ss (or h:mm:ss beyond an hour).
[[nodiscard]] std::vector<Tick> timeTicks(double startSeconds, double endSeconds, double axisPixels,
                                          double minSpacingPx);

//! Ticks for the dB legend.
[[nodiscard]] std::vector<Tick> decibelTicks(double minDb, double maxDb, double axisPixels, double minSpacingPx);

//! "19.8 kHz" / "850 Hz".
[[nodiscard]] QString formatFrequency(double hz);
//! "3:07" / "1:02:03".
[[nodiscard]] QString formatTime(double seconds);

} // namespace Fooyin::FakeBitrate
