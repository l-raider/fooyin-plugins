/*
 * Fooyin AudioChecksum Plugin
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

#include "audiochecksumresultsmodel.h"

#include <gtest/gtest.h>

using namespace Qt::StringLiterals;

namespace Fooyin::AudioChecksum {
namespace {

ChecksumResult makeResult(const QString& path, ChecksumResult::Status status, const QString& computed = u"aa"_s,
                          const QString& stored = {}, bool writable = true)
{
    ChecksumResult result;
    result.track        = Track{path};
    result.algorithm    = u"MD5"_s;
    result.computedHash = computed;
    result.storedHash   = stored;
    result.status       = status;
    result.writable     = writable;
    return result;
}

TEST(ResultsModel, SavesNewAndMismatchedNonFlacTracks)
{
    AudioChecksumResultsModel model{{
        makeResult(u"/m/new.mp3"_s, ChecksumResult::Status::New),
        makeResult(u"/m/match.mp3"_s, ChecksumResult::Status::Match, u"aa"_s, u"aa"_s),
        makeResult(u"/m/bad.mp3"_s, ChecksumResult::Status::Mismatch, u"aa"_s, u"bb"_s),
        makeResult(u"/m/error.mp3"_s, ChecksumResult::Status::Error),
        makeResult(u"/m/bad.flac"_s, ChecksumResult::Status::Mismatch, u"aa"_s, u"bb"_s),
        makeResult(u"/m/readonly.mp3"_s, ChecksumResult::Status::New, u"aa"_s, {}, false),
    }};
    const auto toSave = model.resultsToSave();
    ASSERT_EQ(toSave.size(), 2);
    EXPECT_EQ(toSave.at(0).track.filepath(), u"/m/new.mp3"_s);
    EXPECT_EQ(toSave.at(1).track.filepath(), u"/m/bad.mp3"_s);
    EXPECT_EQ(model.nonWritableCount(), 1);
}

TEST(ResultsModel, MarkSavedTurnsSavedRowsIntoMatches)
{
    AudioChecksumResultsModel model{{
        makeResult(u"/m/new.mp3"_s, ChecksumResult::Status::New),
        makeResult(u"/m/bad.flac"_s, ChecksumResult::Status::Mismatch, u"aa"_s, u"bb"_s),
    }};
    model.markSaved({model.results().at(0).track.uniqueFilepath(), model.results().at(1).track.uniqueFilepath()});
    EXPECT_EQ(model.results().at(0).status, ChecksumResult::Status::Match);
    EXPECT_EQ(model.results().at(0).storedHash, u"aa"_s);
    EXPECT_EQ(model.results().at(1).status, ChecksumResult::Status::Mismatch);  // FLAC is never written
}

} // namespace
} // namespace Fooyin::AudioChecksum
