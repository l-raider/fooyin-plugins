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

#include "beatthisdetector.h"
#include "queenmarydetector.h"
#include "soundtouchdetector.h"

#include <cmath>
#include <stdexcept>
#include <string>

namespace Fooyin::BpmAnalyzer {

int minimumSampleRate(BpmAlgorithm algorithm)
{
    switch(algorithm) {
        case BpmAlgorithm::SoundTouch:
            return SoundTouchDetector::MinSampleRate;
        case BpmAlgorithm::QueenMary:
            return QueenMaryDetector::MinSampleRate;
        case BpmAlgorithm::BeatThis:
            return BeatThisDetector::MinSampleRate;
    }
    return SoundTouchDetector::MinSampleRate;
}

std::unique_ptr<TempoDetector> makeDetector(BpmAlgorithm algorithm, int sampleRate, int channels)
{
    if(channels < 1) {
        throw std::invalid_argument{"no audio channels"};
    }
    if(sampleRate < minimumSampleRate(algorithm)) {
        throw std::invalid_argument{"sample rate below " + std::to_string(minimumSampleRate(algorithm)) + " Hz"};
    }
    switch(algorithm) {
        case BpmAlgorithm::SoundTouch:
            return std::make_unique<SoundTouchDetector>(sampleRate, channels);
        case BpmAlgorithm::QueenMary:
            return std::make_unique<QueenMaryDetector>(sampleRate, channels);
        case BpmAlgorithm::BeatThis:
            return std::make_unique<BeatThisDetector>(sampleRate, channels);
    }
    throw std::invalid_argument{"unknown tempo detection algorithm"};
}

void appendMonoMix(std::span<const float> interleaved, int channels, std::vector<float>& mono)
{
    if(channels < 1) {
        return;
    }
    const auto width         = static_cast<std::size_t>(channels);
    const std::size_t frames = interleaved.size() / width;
    const float scale        = 1.0F / static_cast<float>(channels);
    mono.reserve(mono.size() + frames);
    for(std::size_t f{0}; f < frames; ++f) {
        float sum{0.0F};
        for(std::size_t c{0}; c < width; ++c) {
            const float sample = interleaved[f * width + c];
            sum += std::isfinite(sample) ? sample : 0.0F;
        }
        // A sum of finite samples can still overflow to infinity.
        const float average = sum * scale;
        mono.push_back(std::isfinite(average) ? average : 0.0F);
    }
}

} // namespace Fooyin::BpmAnalyzer
