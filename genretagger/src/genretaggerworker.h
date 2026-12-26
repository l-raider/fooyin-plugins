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

#pragma once

#include "genretaggerresult.h"

#include <core/track.h>

#include <memory>

namespace Fooyin {
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::GenreTagger {

class CancellationToken;
class Classifier;
struct GenreTaggerSettings;

/*!
 * Pure computation helper that decodes a track, runs the models on it and
 * returns the genres, styles and moods they suggest.
 *
 * analyse() is safe to call from multiple threads concurrently because each
 * invocation creates its own decoder; what they share, the AudioLoader and the
 * Classifier, is thread-safe. The cancellation token is polled between reads
 * and also aborts registered decoders so an in-progress scan can be stopped
 * promptly.
 */
class GenreTaggerWorker
{
public:
    GenreTaggerWorker(std::shared_ptr<AudioLoader> audioLoader, std::shared_ptr<Classifier> classifier);

    [[nodiscard]] GenreResult analyse(const Track& track, const GenreTaggerSettings& settings,
                                      CancellationToken& token) const;

private:
    std::shared_ptr<AudioLoader> m_audioLoader;
    std::shared_ptr<Classifier> m_classifier;
};

} // namespace Fooyin::GenreTagger
