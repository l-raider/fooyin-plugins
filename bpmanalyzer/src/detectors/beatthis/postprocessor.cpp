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

#include "postprocessor.h"

namespace Fooyin::BpmAnalyzer::BeatThis {

// Stubs: the tests in beatthisdetectortest.cpp fail until they exist.

std::vector<double> deduplicatePeaks(std::span<const std::size_t> /*peaks*/)
{
    return {};
}

BeatTimes postprocess(std::span<const float> /*logits*/, std::size_t /*frames*/)
{
    return {};
}

std::optional<double> tempoFromBeats(std::span<const double> /*beats*/)
{
    return {};
}

} // namespace Fooyin::BpmAnalyzer::BeatThis
