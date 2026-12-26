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

#include "genretaggercancellation.h"
#include "genretaggerdefs.h"
#include "genretaggerresult.h"

#include <core/track.h>

#include <QFutureWatcher>
#include <QObject>
#include <QThreadPool>

#include <memory>

namespace Fooyin {
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::GenreTagger {

class Classifier;
class GenreTaggerWorker;

/*!
 * Main-thread facade for analysing tracks.
 *
 * Uses QtConcurrent::mapped with a private QThreadPool of two threads: while
 * the model, which has threads of its own, works on one track, the next one is
 * decoded. Signals are emitted from the main thread via QFutureWatcher.
 */
class GenreTaggerScanner : public QObject
{
    Q_OBJECT

public:
    //! @p modelLock is held as long as the scanner exists; see ModelStore::lockModels().
    GenreTaggerScanner(std::shared_ptr<AudioLoader> audioLoader, std::shared_ptr<Classifier> classifier,
                       std::shared_ptr<void> modelLock, QObject* parent = nullptr);
    ~GenreTaggerScanner() override;

    void close();

    //! Analyses @p tracks with @p settings, which apply to the whole scan.
    void scanTracks(const TrackList& tracks, const GenreTaggerSettings& settings);

signals:
    void trackScanned(const Fooyin::GenreTagger::GenreResult& result);
    void scanFinished();

private:
    void onResultReadyAt(int index);
    void onFinished();

    std::shared_ptr<void> m_modelLock;
    std::unique_ptr<GenreTaggerWorker> m_worker;
    QFutureWatcher<GenreResult> m_watcher;
    QThreadPool m_threadPool;
    CancellationToken m_token;
};

} // namespace Fooyin::GenreTagger
