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

#include "genretaggerscanner.h"

#include "genretaggerworker.h"

#include <QtConcurrent/QtConcurrent>

namespace Fooyin::GenreTagger {

GenreTaggerScanner::GenreTaggerScanner(std::shared_ptr<AudioLoader> audioLoader, std::shared_ptr<Classifier> classifier,
                                       std::shared_ptr<void> modelLock, QObject* parent)
    : QObject{parent}
    , m_modelLock{std::move(modelLock)}
    , m_worker{std::make_unique<GenreTaggerWorker>(std::move(audioLoader), std::move(classifier))}
{
    constexpr int Workers = 2;
    m_threadPool.setMaxThreadCount(Workers);

    QObject::connect(&m_watcher, &QFutureWatcher<GenreResult>::resultReadyAt,
                     this, &GenreTaggerScanner::onResultReadyAt);
    QObject::connect(&m_watcher, &QFutureWatcher<GenreResult>::finished,
                     this, &GenreTaggerScanner::onFinished);
}

GenreTaggerScanner::~GenreTaggerScanner()
{
    m_token.cancel();
    m_watcher.cancel();
    m_watcher.waitForFinished();
}

void GenreTaggerScanner::close()
{
    m_token.cancel();
    m_watcher.cancel();
    // Don't waitForFinished() here — the destructor handles it safely.
    // Calling it while the watcher's finished signal is already queued on
    // the main thread causes a re-entrant / stale-callback crash.
}

void GenreTaggerScanner::scanTracks(const TrackList& tracks, const GenreTaggerSettings& settings)
{
    m_token.reset();

    m_watcher.setFuture(QtConcurrent::mapped(
        &m_threadPool,
        tracks,
        [this, settings](const Track& track) -> GenreResult {
            return m_worker->analyse(track, settings, m_token);
        }
    ));
}

void GenreTaggerScanner::onResultReadyAt(int index)
{
    emit trackScanned(m_watcher.resultAt(index));
}

void GenreTaggerScanner::onFinished()
{
    emit scanFinished();
}

} // namespace Fooyin::GenreTagger

#include "moc_genretaggerscanner.cpp"
