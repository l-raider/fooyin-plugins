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

#include "keyanalyzercancellation.h"
#include "keyanalyzerdefs.h"
#include "keyanalyzerresult.h"

#include <core/track.h>

#include <QFutureWatcher>
#include <QObject>
#include <QThreadPool>

#include <memory>

namespace Fooyin {
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::KeyAnalyzer {

class KeyAnalyzerWorker;

/*!
 * Main-thread facade for parallel key detection.
 *
 * Uses QtConcurrent::mapped with a private QThreadPool so that the thread
 * count is configurable at runtime.  Signals are emitted
 * from the main thread via QFutureWatcher.
 */
class KeyAnalyzerScanner : public QObject
{
    Q_OBJECT

public:
    explicit KeyAnalyzerScanner(std::shared_ptr<AudioLoader> audioLoader,
                                QObject* parent = nullptr);
    ~KeyAnalyzerScanner() override;

    void close();

    //! Analyses @p tracks with @p settings, which apply to the whole scan.
    void scanTracks(const TrackList& tracks, const KeyAnalyzerSettings& settings);

signals:
    void trackScanned(const Fooyin::KeyAnalyzer::KeyResult& result);
    void scanFinished();

private:
    void onResultReadyAt(int index);
    void onFinished();

    std::unique_ptr<KeyAnalyzerWorker> m_worker;
    QFutureWatcher<KeyResult>          m_watcher;
    QThreadPool                        m_threadPool;
    CancellationToken                  m_token;
};

} // namespace Fooyin::KeyAnalyzer
