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

// The use of GetKeyMode and the choice of the overall key follow Mixxx
// (GPL-2.0-or-later): src/analyzer/plugins/analyzerqueenmarykey.cpp and
// KeyUtils::calculateGlobalKey() in src/track/keyutils.cpp.

#include "queenmarykeydetector.h"

#include <dsp/keydetection/GetKeyMode.h>

#include <algorithm>

namespace Fooyin::KeyAnalyzer {

namespace {

//! Concert pitch, the default of the VAMP plugin and Mixxx.
constexpr float TuningFrequency = 440.0F;

} // namespace

QueenMaryKeyDetector::QueenMaryKeyDetector(int sampleRate, int channels)
    : m_channels{channels}
    , m_audible{sampleRate}
    , m_keyMode{std::make_unique<GetKeyMode>(GetKeyMode::Config{static_cast<double>(sampleRate), TuningFrequency})}
    , m_blockSize{static_cast<std::size_t>(m_keyMode->getBlockSize())}
    , m_hopSize{static_cast<std::size_t>(m_keyMode->getHopSize())}
    , m_block(m_blockSize)
{ }

QueenMaryKeyDetector::~QueenMaryKeyDetector() = default;

void QueenMaryKeyDetector::addSamples(std::span<const float> interleaved)
{
    const std::size_t known = m_mono.size();
    appendMonoMix(interleaved, m_channels, m_mono);
    m_audible.add(std::span{m_mono}.subspan(known));

    std::size_t start{0};
    for(; m_mono.size() - start >= m_blockSize; start += m_hopSize) {
        std::ranges::copy(std::span{m_mono}.subspan(start, m_blockSize), m_block.begin());
        analyseBlock(m_blockSize);
    }
    m_mono.erase(m_mono.begin(), m_mono.begin() + static_cast<std::ptrdiff_t>(start));
}

std::optional<MusicalKey> QueenMaryKeyDetector::finish(const CancelCheck& cancelled)
{
    m_audible.finish();
    if(!m_audible.isEnough() || (cancelled && cancelled())) {
        return {};
    }
    if(!m_mono.empty()) {
        const auto padding = std::ranges::copy(m_mono, m_block.begin()).out;
        std::fill(padding, m_block.end(), 0.0);
        analyseBlock(m_mono.size());
        m_mono.clear();
    }

    const auto longest = std::ranges::max_element(m_framesPerKey);
    if(*longest == 0) {
        return {};
    }
    // The 12 major keys from C, then the 12 minor keys from C.
    const auto index = static_cast<int>(longest - m_framesPerKey.begin());
    return MusicalKey{index % 12, index < 12};
}

void QueenMaryKeyDetector::analyseBlock(std::size_t frames)
{
    // Silence must not reach process() at all: it averages over about 10 s, so
    // a silent intro would still shift the keys after it. Mixxx does feed it.
    if(!isAudible(std::span{m_block}.first(frames))) {
        return;
    }
    const int key = m_keyMode->process(m_block.data()); // 1 to 24, 0 for none
    if(key >= 1 && key <= 24) {
        m_framesPerKey[static_cast<std::size_t>(key - 1)] += frames;
    }
}

} // namespace Fooyin::KeyAnalyzer
