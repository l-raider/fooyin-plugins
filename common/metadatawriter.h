#pragma once

#include <core/library/musiclibrary.h>

#include <QPromise>

#include <functional>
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
        track.replaceExtraTag(field, value);
        return library.writeTrackMetadata({track});
    };
}

} // namespace Fooyin
