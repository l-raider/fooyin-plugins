/*
 * Fooyin Genre Tagger Plugin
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

#include "patchextractor.h"

#include <utility>

namespace Fooyin::GenreTagger {

PatchExtractor::PatchExtractor(int sampleRate, Sink sink)
    : m_sink{std::move(sink)}
    , m_resampler{sampleRate}
{
    m_patch.reserve(PatchSize);
}

void PatchExtractor::addSamples(std::span<const float> interleaved, int channels)
{
    m_mono.clear();
    m_resampler.add(interleaved, channels, m_mono);
    m_spectrogram.add(m_mono, [this](const MelSpectrogram::Frame& frame) { addFrame(frame); });
}

void PatchExtractor::finish()
{
    const auto sink = [this](const MelSpectrogram::Frame& frame) { addFrame(frame); };
    m_mono.clear();
    m_resampler.finish(m_mono);
    m_spectrogram.add(m_mono, sink);
    m_spectrogram.finish(sink);
}

void PatchExtractor::addFrame(const MelSpectrogram::Frame& frame)
{
    m_patch.insert(m_patch.end(), frame.begin(), frame.end());
    if(m_patch.size() == PatchSize) {
        m_sink(m_patch);
        m_patch.erase(m_patch.begin(), m_patch.begin() + static_cast<std::ptrdiff_t>(PatchHop * MelBands));
    }
}

} // namespace Fooyin::GenreTagger
