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

#pragma once

#include "keydetector.h"

#include <array>

class GetKeyMode;

namespace Fooyin::KeyAnalyzer {

/*!
 * The key detector of Queen Mary University of London's qm-dsp, set up as in
 * Mixxx: the key that holds for the longest total time wins.
 */
class QueenMaryKeyDetector : public KeyDetector
{
public:
    //! It gave wrong keys for the test cadences at 8 and 16 kHz.
    static constexpr int MinSampleRate = 22050;

    QueenMaryKeyDetector(int sampleRate, int channels);
    ~QueenMaryKeyDetector() override;

    void addSamples(std::span<const float> interleaved) override;
    [[nodiscard]] std::optional<MusicalKey> finish(const CancelCheck& cancelled = {}) override;

private:
    //! Analyses m_block, of which the first @p frames are audio and the rest is padding.
    void analyseBlock(std::size_t frames);

    int m_channels;
    AudibleTime m_audible;
    std::unique_ptr<GetKeyMode> m_keyMode;
    std::size_t m_blockSize;
    std::size_t m_hopSize;
    std::vector<double> m_mono;
    std::vector<double> m_block;
    std::array<uint64_t, 24> m_framesPerKey{};
};

} // namespace Fooyin::KeyAnalyzer
