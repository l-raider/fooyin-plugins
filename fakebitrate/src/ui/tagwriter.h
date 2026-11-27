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

#include <core/library/musiclibrary.h>
#include <core/track.h>

#include <QHash>
#include <QObject>
#include <QSet>

#include <functional>

namespace Fooyin::FakeBitrate {

//! Writes track metadata (MusicLibrary::writeTrackMetadata in production).
using MetadataWriter = std::function<WriteRequest(const TrackList&)>;

struct TagWriteSummary
{
    int total{0};
    int succeeded{0};
    int failed{0};
    bool cancelled{false};
    QSet<QString> savedPaths;      ///< uniqueFilepath of fully saved tracks
    QHash<QString, QString> values; ///< uniqueFilepath → written value
};

/*!
 * Writes one tag field to many tracks in sequential chunks.
 *
 * Mirrors fooyin's PropertiesWriteProgress pattern (and bpmanalyzer): each
 * chunk's WriteRequest result drives the next chunk through a queued hop,
 * keeping progress visible without committing the whole library per track.
 * cancel() cancels the request in flight and stops the chain.
 */
class TagWriter : public QObject
{
    Q_OBJECT

public:
    static constexpr qsizetype ChunkSize = 16;

    explicit TagWriter(MetadataWriter writer, QObject* parent = nullptr);

    //! @p values maps each track (by uniqueFilepath) to the value to write.
    void start(const TrackList& tracks, const QString& field, const QHash<QString, QString>& values);
    void cancel();
    [[nodiscard]] bool isRunning() const;

signals:
    void progress(int done, int total);
    void finished(const Fooyin::FakeBitrate::TagWriteSummary& summary);

private:
    void writeNext();
    void finish();

    MetadataWriter m_writer;
    TrackList m_queue;
    qsizetype m_index{0};
    TrackList m_inFlight;
    QSet<QString> m_processed;
    TagWriteSummary m_summary;
    std::function<void()> m_cancelRequest;
    bool m_running{false};
};

} // namespace Fooyin::FakeBitrate
