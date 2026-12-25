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

#include "keyanalyzerscanner.h"

#include "keyanalyzerworker.h"

#include <QtConcurrent/QtConcurrent>

namespace Fooyin::KeyAnalyzer {

KeyAnalyzerScanner::KeyAnalyzerScanner(std::shared_ptr<AudioLoader> audioLoader,
                                       QObject* parent)
    : QObject{parent}
    , m_worker{std::make_unique<KeyAnalyzerWorker>(std::move(audioLoader))}
{
    QObject::connect(&m_watcher, &QFutureWatcher<KeyResult>::resultReadyAt,
                     this, &KeyAnalyzerScanner::onResultReadyAt);
    QObject::connect(&m_watcher, &QFutureWatcher<KeyResult>::finished,
                     this, &KeyAnalyzerScanner::onFinished);
}

KeyAnalyzerScanner::~KeyAnalyzerScanner()
{
    m_token.cancel();
    m_watcher.cancel();
    m_watcher.waitForFinished();
}

void KeyAnalyzerScanner::close()
{
    m_token.cancel();
    m_watcher.cancel();
    // Don't waitForFinished() here — the destructor handles it safely.
    // Calling it while the watcher's finished signal is already queued on
    // the main thread causes a re-entrant / stale-callback crash.
}

void KeyAnalyzerScanner::scanTracks(const TrackList& tracks, const KeyAnalyzerSettings& settings)
{
    m_token.reset();

    m_threadPool.setMaxThreadCount(settings.threadCount());

    m_watcher.setFuture(QtConcurrent::mapped(
        &m_threadPool,
        tracks,
        [this, settings](const Track& track) -> KeyResult {
            return m_worker->detectKey(track, settings, m_token);
        }
    ));
}

void KeyAnalyzerScanner::onResultReadyAt(int index)
{
    emit trackScanned(m_watcher.resultAt(index));
}

void KeyAnalyzerScanner::onFinished()
{
    emit scanFinished();
}

} // namespace Fooyin::KeyAnalyzer

#include "moc_keyanalyzerscanner.cpp"
