/*
 * Fooyin Key Analyzer Plugin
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

#include "keyfinderdetector.h"

#include "keyfindersetup.h"

#include <algorithm>

namespace Fooyin::KeyAnalyzer {

namespace {

/*!
 * Frames per call of libkeyfinder, 10 s at 44.1 kHz as in foo_musical_key.
 * Fixed, so that the result does not depend on the decoder's buffer sizes.
 */
constexpr std::size_t ChunkFrames = 441000;

} // namespace

KeyFinderDetector::KeyFinderDetector(int sampleRate, int channels)
    : m_sampleRate{sampleRate}
    , m_channels{channels}
    , m_audible{sampleRate}
{
    prepareKeyFinder();
}

void KeyFinderDetector::addSamples(std::span<const float> interleaved)
{
    const std::size_t known = m_mono.size();
    appendMonoMix(interleaved, m_channels, m_mono);
    m_audible.add(std::span{m_mono}.subspan(known));

    while(m_mono.size() >= ChunkFrames) {
        analyse(ChunkFrames);
    }
}

std::optional<MusicalKey> KeyFinderDetector::finish(const CancelCheck& cancelled)
{
    m_audible.finish();
    if(!m_audible.isEnough() || (cancelled && cancelled())) {
        return {};
    }
    if(!m_mono.empty()) {
        analyse(m_mono.size());
    }
    if(cancelled && cancelled()) {
        return {};
    }
    m_keyFinder.finalChromagram(m_workspace);

    const KeyFinder::key_t key = m_keyFinder.keyOfChromagram(m_workspace);
    if(key < KeyFinder::A_MAJOR || key >= KeyFinder::SILENCE) {
        return {};
    }
    // Major and minor alternate, in semitones from A.
    const int index = key;
    return MusicalKey{9 + index / 2, index % 2 == 0};
}

void KeyFinderDetector::analyse(std::size_t frames)
{
    KeyFinder::AudioData audio;
    audio.setChannels(1);
    audio.setFrameRate(static_cast<unsigned int>(m_sampleRate));
    audio.addToSampleCount(static_cast<unsigned int>(frames));
    for(std::size_t i{0}; i < frames; ++i) {
        audio.setSample(static_cast<unsigned int>(i), m_mono[i]);
    }
    m_mono.erase(m_mono.begin(), m_mono.begin() + static_cast<std::ptrdiff_t>(frames));
    m_keyFinder.progressiveChromagram(std::move(audio), m_workspace);
}

} // namespace Fooyin::KeyAnalyzer
