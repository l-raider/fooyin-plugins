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

#include "fakebitratescanner.h"

#include <QtConcurrent/QtConcurrent>

#include <algorithm>

namespace Fooyin::FakeBitrate {

FakeBitrateScanner::FakeBitrateScanner(std::shared_ptr<AudioLoader> audioLoader, QObject* parent)
    : QObject{parent}
    , m_worker{std::move(audioLoader)}
{
    qRegisterMetaType<TrackResult>();
    QObject::connect(&m_watcher, &QFutureWatcher<TrackResult>::resultReadyAt, this,
                     &FakeBitrateScanner::onResultReadyAt);
    QObject::connect(&m_watcher, &QFutureWatcher<TrackResult>::finished, this, &FakeBitrateScanner::scanFinished);
}

FakeBitrateScanner::~FakeBitrateScanner()
{
    m_token.cancel();
    m_watcher.cancel();
    m_watcher.waitForFinished();
}

void FakeBitrateScanner::scanTracks(const TrackList& tracks, const ScanOptions& options, int threads)
{
    m_token.reset();
    m_options = options;
    m_threadPool.setMaxThreadCount(std::max(1, threads));

    m_watcher.setFuture(QtConcurrent::mapped(&m_threadPool, tracks, [this](const Track& track) -> TrackResult {
        return m_worker.analyse(track, m_options, m_token);
    }));
}

void FakeBitrateScanner::close()
{
    m_token.cancel();
    m_watcher.cancel();
    // Don't wait here: a queued finished() may already be pending on the main
    // thread; the destructor waits safely.
}

bool FakeBitrateScanner::isRunning() const
{
    return m_watcher.isRunning();
}

int FakeBitrateScanner::threadCount() const
{
    return m_threadPool.maxThreadCount();
}

void FakeBitrateScanner::onResultReadyAt(int index)
{
    emit trackScanned(m_watcher.resultAt(index));
}

} // namespace Fooyin::FakeBitrate

#include "moc_fakebitratescanner.cpp"
