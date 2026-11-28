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

#include "tempodetector.h"

namespace Fooyin::BpmAnalyzer {

// Stubs: the tests in detectortest.cpp fail until the detectors exist.

int minimumSampleRate(BpmAlgorithm /*algorithm*/)
{
    return 8000;
}

std::unique_ptr<TempoDetector> makeDetector(BpmAlgorithm /*algorithm*/, int /*sampleRate*/, int /*channels*/)
{
    return {};
}

void appendMonoMix(std::span<const float> /*interleaved*/, int /*channels*/, std::vector<float>& /*mono*/) { }

} // namespace Fooyin::BpmAnalyzer
