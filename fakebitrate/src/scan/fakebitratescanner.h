/*
 * Fooyin Fake Bitrate Detector Plugin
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

#include "scan/cancellation.h"
#include "scan/fakebitrateworker.h"
#include "scan/trackresult.h"

#include <core/track.h>

#include <QFutureWatcher>
#include <QObject>
#include <QThreadPool>

#include <memory>

namespace Fooyin {
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::FakeBitrate {

/*!
 * Main-thread facade for parallel scanning.
 *
 * QtConcurrent::mapped over a private QThreadPool sized from the settings
 * (one track per thread). Results arrive on the main thread through
 * QFutureWatcher, in completion order.
 */
class FakeBitrateScanner : public QObject
{
    Q_OBJECT

public:
    explicit FakeBitrateScanner(std::shared_ptr<AudioLoader> audioLoader, QObject* parent = nullptr);
    ~FakeBitrateScanner() override;

    //! Starts scanning; @p threads ≥ 1.
    void scanTracks(const TrackList& tracks, const ScanOptions& options, int threads);

    //! Cancels without blocking; the destructor waits for workers.
    void close();

    [[nodiscard]] bool isRunning() const;
    [[nodiscard]] int threadCount() const;

signals:
    void trackScanned(const Fooyin::FakeBitrate::TrackResult& result);
    void scanFinished();

private:
    void onResultReadyAt(int index);

    FakeBitrateWorker m_worker;
    ScanOptions m_options;
    QFutureWatcher<TrackResult> m_watcher;
    QThreadPool m_threadPool;
    CancellationToken m_token;
};

} // namespace Fooyin::FakeBitrate
