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

#include "resampler.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Fooyin::GenreTagger {

// Essentia passes the ratio to libsamplerate as a 32-bit float. With the same
// rounding the two stay in step over long files.
Resampler::Resampler(int sampleRate)
    : m_resamples{sampleRate != ModelSampleRate}
    , m_step{1.0 / static_cast<double>(static_cast<float>(ModelSampleRate) / static_cast<float>(sampleRate))}
{ }

void Resampler::add(std::span<const float> interleaved, int channels, std::vector<float>& out)
{
    const auto step   = static_cast<std::size_t>(std::max(1, channels));
    const float scale = 1.0F / static_cast<float>(step);
    auto& target      = m_resamples ? m_pending : out;
    for(std::size_t i{0}; i + step <= interleaved.size(); i += step) {
        float sum{0.0F};
        for(std::size_t channel{0}; channel < step; ++channel) {
            sum += interleaved[i + channel];
        }
        if(m_resamples && m_base == 0 && m_pending.empty()) {
            // libsamplerate starts with the first sample as the one before it.
            m_pending.push_back(sum * scale);
        }
        target.push_back(sum * scale);
    }
    if(m_resamples) {
        emitReady(out, false);
    }
}

void Resampler::finish(std::vector<float>& out)
{
    if(m_resamples) {
        emitReady(out, true);
    }
}

void Resampler::emitReady(std::vector<float>& out, bool finishing)
{
    const uint64_t end = m_base + m_pending.size();
    while(true) {
        const double position = static_cast<double>(m_next) * m_step;
        const auto index      = static_cast<uint64_t>(position);
        const bool hasNext    = index + 1 < end;
        if(index >= end || (!hasNext && !finishing)) {
            break;
        }
        const float a = m_pending[index - m_base];
        const float b = hasNext ? m_pending[index + 1 - m_base] : a;
        out.push_back(a + (b - a) * static_cast<float>(position - std::floor(position)));
        ++m_next;
    }
    const auto needed = static_cast<uint64_t>(static_cast<double>(m_next) * m_step);
    const auto unused = std::min<uint64_t>(needed - m_base, m_pending.size());
    m_pending.erase(m_pending.begin(), m_pending.begin() + static_cast<std::ptrdiff_t>(unused));
    m_base += unused;
}

} // namespace Fooyin::GenreTagger
