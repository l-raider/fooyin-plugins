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

#include "soundtouchdetector.h"

#include <BPMDetect.h>

#include <algorithm>
#include <cmath>
#include <type_traits>

namespace Fooyin::BpmAnalyzer {

// The bundled SoundTouch is built with float samples (STTypes.h default).
static_assert(std::is_same_v<soundtouch::SAMPLETYPE, float>, "SoundTouch must be built with float samples");

SoundTouchDetector::SoundTouchDetector(int sampleRate, int channels)
    : m_channels{channels}
    , m_detect{std::make_unique<soundtouch::BPMDetect>(channels, sampleRate)}
{ }

SoundTouchDetector::~SoundTouchDetector() = default;

void SoundTouchDetector::addSamples(std::span<const float> interleaved)
{
    // BPMDetect does its own mono mix-down; it only needs whole frames
    // without NaN or Inf, which would poison its envelope for good.
    // Blocks keep the frame count well inside inputSamples()' int.
    constexpr std::size_t BlockFrames = 65536;
    const auto channels               = static_cast<std::size_t>(m_channels);
    const std::size_t frames          = interleaved.size() / channels;
    for(std::size_t first{0}; first < frames; first += BlockFrames) {
        const std::size_t count = std::min(BlockFrames, frames - first);
        m_scratch.resize(count * channels);
        const auto block = interleaved.subspan(first * channels, count * channels);
        for(std::size_t i{0}; i < block.size(); ++i) {
            m_scratch[i] = std::isfinite(block[i]) ? block[i] : 0.0F;
        }
        m_detect->inputSamples(m_scratch.data(), static_cast<int>(count));
    }
}

std::optional<double> SoundTouchDetector::finish(const CancelCheck& cancelled)
{
    if(cancelled && cancelled()) {
        return {};
    }
    // 0 when BPMDetect found no tempo.
    const float bpm = m_detect->getBpm();
    if(!std::isfinite(bpm) || bpm <= 0.0F) {
        return {};
    }
    return static_cast<double>(bpm);
}

} // namespace Fooyin::BpmAnalyzer
