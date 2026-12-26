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

#include <keyfinder.h>

namespace Fooyin::KeyAnalyzer {

//! libkeyfinder, as used by Mixxx and foobar2000's foo_musical_key.
class KeyFinderDetector : public KeyDetector
{
public:
    /*!
     * Below about 4.6 kHz libkeyfinder divides by zero, which would end
     * fooyin and cannot be caught as an exception.
     */
    static constexpr int MinSampleRate = 8000;

    KeyFinderDetector(int sampleRate, int channels);

    void addSamples(std::span<const float> interleaved) override;
    [[nodiscard]] std::optional<MusicalKey> finish(const CancelCheck& cancelled = {}) override;

private:
    //! Hands the first @p frames of m_mono to libkeyfinder.
    void analyse(std::size_t frames);

    int m_sampleRate;
    int m_channels;
    AudibleTime m_audible;
    std::vector<double> m_mono;
    KeyFinder::KeyFinder m_keyFinder;
    KeyFinder::Workspace m_workspace;
};

} // namespace Fooyin::KeyAnalyzer
