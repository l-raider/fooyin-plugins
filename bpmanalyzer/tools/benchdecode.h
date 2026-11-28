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

#pragma once

// Helpers for bpmanalyzer_bench (development tool, not part of the plugin).

#include "bpmanalyzerdefs.h"

#include <QByteArray>
#include <QString>

#include <cstring>
#include <vector>

namespace Fooyin::BpmAnalyzer::Bench {

//! Splits ffmpeg's f32le pipe output into whole interleaved frames.
class PcmFramer
{
public:
    explicit PcmFramer(int channels)
        : m_frameBytes{static_cast<qsizetype>(sizeof(float)) * channels}
    { }

    //! Appends @p bytes and returns the samples of every complete frame received so far.
    std::vector<float> push(const QByteArray& bytes)
    {
        m_pending += bytes;
        const qsizetype usable = m_pending.size() - m_pending.size() % m_frameBytes;
        std::vector<float> samples(static_cast<std::size_t>(usable) / sizeof(float));
        if(usable > 0) { // memcpy with an empty vector's null data is undefined
            std::memcpy(samples.data(), m_pending.constData(), static_cast<std::size_t>(usable));
            m_pending.remove(0, usable);
        }
        return samples;
    }

    //! Bytes of an incomplete frame held back for the next push().
    [[nodiscard]] qsizetype pendingBytes() const
    {
        return m_pending.size();
    }

private:
    qsizetype m_frameBytes;
    QByteArray m_pending;
};

//! "soundtouch", "queenmary", "beatthis" or "all"; empty for an unknown name.
inline std::vector<BpmAlgorithm> algorithmsFromName(const QString& name)
{
    const auto all = availableAlgorithms();
    if(name == QStringLiteral("all")) {
        return {all.begin(), all.end()};
    }
    for(const BpmAlgorithm algorithm : all) {
        if(algorithmName(algorithm).toLower().remove(u' ').remove(u'!') == name) {
            return {algorithm};
        }
    }
    return {};
}

} // namespace Fooyin::BpmAnalyzer::Bench
