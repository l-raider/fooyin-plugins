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

#include "queenmarydetector.h"

#include <stdexcept>

namespace Fooyin::BpmAnalyzer {

// Stub: the tests in queenmarytest.cpp fail until the detector exists.

QueenMaryDetector::QueenMaryDetector(int /*sampleRate*/, int /*channels*/)
{
    throw std::runtime_error{"not implemented"};
}

QueenMaryDetector::~QueenMaryDetector() = default;

void QueenMaryDetector::addSamples(std::span<const float> /*interleaved*/) { }

std::optional<double> QueenMaryDetector::finish(const CancelCheck& /*cancelled*/)
{
    return {};
}

std::vector<double> QueenMaryDetector::beats() const
{
    return {};
}

std::optional<double> QueenMaryDetector::bpmFromBeats(const std::vector<double>& /*beats*/)
{
    return {};
}

} // namespace Fooyin::BpmAnalyzer
