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

#include "resampler.h"

namespace Fooyin::BpmAnalyzer::BeatThis {

// Stub: the tests in beatthisfrontendtest.cpp fail until it exists.

Resampler::Resampler(int /*inRate*/, int /*outRate*/) { }

void Resampler::process(std::span<const float> /*input*/, std::vector<float>& /*output*/) { }

void Resampler::finish(std::vector<float>& /*output*/) { }

int64_t Resampler::outputLength(int64_t /*inputFrames*/) const
{
    return 0;
}

} // namespace Fooyin::BpmAnalyzer::BeatThis
