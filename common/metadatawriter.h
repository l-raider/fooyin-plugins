#pragma once

#include <core/library/musiclibrary.h>

#include <QCoreApplication>
#include <QPromise>

#include <functional>
#include <optional>
#include <utility>

namespace Fooyin {

//! Writes one analysis tag to one track through the host library.
using MetadataWriter = std::function<WriteRequest(const Track&, const QString&, const QString&)>;

inline WriteRequest failedTagWrite()
{
    QPromise<WriteResult> promise;
    promise.start();
    promise.addResult(WriteResult{.failed = 1});
    promise.finish();
    return {.cancel = {}, .finished = promise.future()};
}

//! Advice for the status line when tag writes failed; fooyin reports no reasons.
inline QString failedTagWriteHint()
{
    return QCoreApplication::translate(
        "MetadataWriter",
        "If you removed this tag earlier, use \"Reload tags from files\" on the track and save again.");
}

/*!
 * @p track with @p field set to @p value, or nullopt when fooyin would not
 * store it.
 *
 * Removing a tag leaves a marker in Track::removedTags() that outlives the
 * write and that setting the tag again does not clear. Fooyin's tag writer
 * applies removals after new values, so it would erase the value and still
 * report success. Only reloading the track from its file drops the marker.
 */
inline std::optional<Track> withAnalysisTag(Track track, const QString& field, const QString& value)
{
    if(track.removedTags().contains(field, Qt::CaseInsensitive)) {
        return {};
    }
    track.replaceExtraTag(field, value);
    return track;
}

inline MetadataWriter makeMetadataWriter(MusicLibrary& library)
{
    return [&library](const Track& scanned, const QString& field, const QString& value) {
        // Built-in metadata fields are not written from extraTags(). An empty
        // analysis value would make replaceExtraTag() remove an existing tag.
        if(field.trimmed().isEmpty() || !Track::isExtraTag(field) || value.isEmpty()) {
            return failedTagWrite();
        }
        Track track = scanned;
        if(scanned.isInDatabase()) {
            Track current = library.trackForId(scanned.id());
            if(current.isValid()) {
                // Fooyin writes a full metadata snapshot. Apply the tag to the
                // current record so edits made after scanning are preserved.
                if(current.filepath() != scanned.filepath() || current.subsong() != scanned.subsong()
                   || current.isBoundedSegment()) {
                    return failedTagWrite();
                }
                track = std::move(current);
            }
            else if(scanned.isInLibrary()) {
                return failedTagWrite();
            }
        }
        const auto tagged = withAnalysisTag(std::move(track), field, value);
        if(!tagged) {
            return failedTagWrite();
        }
        return library.writeTrackMetadata({*tagged});
    };
}

} // namespace Fooyin
