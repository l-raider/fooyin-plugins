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

#include "tagwriter.h"

#include <QFuture>
#include <QMetaObject>

#include <algorithm>

namespace Fooyin::FakeBitrate {

TagWriter::TagWriter(MetadataWriter writer, QObject* parent)
    : QObject{parent}
    , m_writer{std::move(writer)}
{
    qRegisterMetaType<TagWriteSummary>();
}

void TagWriter::start(const TrackList& tracks, const QString& field, const QHash<QString, QString>& values)
{
    if(m_running) {
        return;
    }

    m_queue.clear();
    m_index = 0;
    m_processed.clear();
    m_summary = {};

    for(Track track : tracks) {
        const QString key = track.uniqueFilepath();
        const auto value  = values.constFind(key);
        if(value == values.cend()) {
            continue;
        }
        track.replaceExtraTag(field, value.value());
        m_summary.values.insert(key, value.value());
        m_queue.push_back(track);
    }
    m_summary.total = static_cast<int>(m_summary.values.size());

    m_running = true;
    if(m_summary.total == 0) {
        QMetaObject::invokeMethod(this, &TagWriter::finish, Qt::QueuedConnection);
        return;
    }
    writeNext();
}

void TagWriter::cancel()
{
    if(!m_running) {
        return;
    }
    m_summary.cancelled = true;
    if(m_cancelRequest) {
        m_cancelRequest();
    }
}

bool TagWriter::isRunning() const
{
    return m_running;
}

void TagWriter::writeNext()
{
    if(m_summary.cancelled || m_index >= static_cast<qsizetype>(m_queue.size())) {
        finish();
        return;
    }

    const qsizetype end = std::min(m_index + ChunkSize, static_cast<qsizetype>(m_queue.size()));
    m_inFlight.assign(m_queue.begin() + m_index, m_queue.begin() + end);
    m_index = end;

    WriteRequest request = m_writer(m_inFlight);
    m_cancelRequest      = request.cancel;

    // `then` with a context delivers on this object's thread and is dropped
    // if the writer is destroyed first.
    request.finished.then(this, [this](const WriteResult& result) {
        if(result.state == WriteState::Cancelled) {
            m_summary.cancelled = true;
        }
        m_summary.succeeded += result.succeeded;
        m_summary.failed += result.failed;

        const bool chunkSaved = result.failed == 0 && result.state == WriteState::Completed;
        for(const Track& track : m_inFlight) {
            const QString path = track.uniqueFilepath();
            m_processed.insert(path);
            if(chunkSaved) {
                m_summary.savedPaths.insert(path);
            }
        }
        emit progress(static_cast<int>(m_processed.size()), m_summary.total);

        // Queued hop: requests for the active track may finish immediately.
        QMetaObject::invokeMethod(this, &TagWriter::writeNext, Qt::QueuedConnection);
    });
}

void TagWriter::finish()
{
    if(!m_running) {
        return;
    }
    m_running = false;
    m_cancelRequest = nullptr;
    m_queue.clear();
    m_inFlight.clear();
    emit finished(m_summary);
}

} // namespace Fooyin::FakeBitrate

#include "moc_tagwriter.cpp"
