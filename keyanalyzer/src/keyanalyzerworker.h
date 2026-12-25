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

#include "keyanalyzerresult.h"

#include <core/track.h>

#include <memory>

namespace Fooyin {
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::KeyAnalyzer {

class CancellationToken;
struct KeyAnalyzerSettings;

/*!
 * Pure computation helper that decodes a track to PCM, feeds the samples to
 * a KeyDetector and returns its key.
 *
 * detectKey() is safe to call from multiple threads concurrently because
 * each invocation creates its own decoder and detector; there is
 * no shared mutable state other than the thread-safe AudioLoader. The
 * cancellation token is polled between reads and also aborts registered
 * decoders so an in-progress scan can be stopped promptly.
 */
class KeyAnalyzerWorker
{
public:
    explicit KeyAnalyzerWorker(std::shared_ptr<AudioLoader> audioLoader);

    [[nodiscard]] KeyResult detectKey(const Track& track, const KeyAnalyzerSettings& settings,
                                      CancellationToken& token) const;

private:
    std::shared_ptr<AudioLoader> m_audioLoader;
};

} // namespace Fooyin::KeyAnalyzer
