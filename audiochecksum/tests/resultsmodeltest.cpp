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

#include <QFont>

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

using Column = AudioChecksumResultsModel::Column;

QVariant cell(const AudioChecksumResultsModel& model, int row, Column column, int role = Qt::DisplayRole)
{
    return model.index(row, std::to_underlying(column)).data(role);
}

TEST(ResultsModel, StatusColumnComesFirstLikeTheOtherPlugins)
{
    const AudioChecksumResultsModel model;
    EXPECT_EQ(model.columnCount(), 5);
    EXPECT_EQ(model.headerData(0, Qt::Horizontal, Qt::DisplayRole).toString(), u"Status"_s);
    EXPECT_EQ(model.headerData(1, Qt::Horizontal, Qt::DisplayRole).toString(), u"File"_s);
    EXPECT_EQ(model.headerData(4, Qt::Horizontal, Qt::DisplayRole).toString(), u"Stored checksum"_s);
    EXPECT_FALSE(model.headerData(0, Qt::Vertical, Qt::DisplayRole).isValid());
}

TEST(ResultsModel, StatusCellCarriesSeverity)
{
    auto error        = makeResult(u"/m/e.mp3"_s, ChecksumResult::Status::Error);
    error.errorString = u"No decoder available"_s;
    const AudioChecksumResultsModel model{{
        makeResult(u"/m/a.mp3"_s, ChecksumResult::Status::Match, u"aa"_s, u"aa"_s),
        makeResult(u"/m/b.mp3"_s, ChecksumResult::Status::Mismatch, u"aa"_s, u"bb"_s),
        makeResult(u"/m/c.mp3"_s, ChecksumResult::Status::New),
        error,
    }};
    EXPECT_EQ(cell(model, 0, Column::Status).toString(), u"Match"_s);
    EXPECT_EQ(cell(model, 1, Column::Status).toString(), u"Mismatch"_s);
    EXPECT_EQ(cell(model, 0, Column::Status, AudioChecksumResultsModel::SeverityRole).toInt(),
              static_cast<int>(Severity::Good));
    EXPECT_EQ(cell(model, 1, Column::Status, AudioChecksumResultsModel::SeverityRole).toInt(),
              static_cast<int>(Severity::Critical));
    EXPECT_EQ(cell(model, 2, Column::Status, AudioChecksumResultsModel::SeverityRole).toInt(),
              static_cast<int>(Severity::Neutral));
    EXPECT_EQ(cell(model, 3, Column::Status, AudioChecksumResultsModel::SeverityRole).toInt(),
              static_cast<int>(Severity::Warning));

    EXPECT_FALSE(cell(model, 0, Column::Status, Qt::DecorationRole).value<QIcon>().isNull());
    EXPECT_TRUE(cell(model, 0, Column::Status, Qt::FontRole).value<QFont>().bold());
    EXPECT_FALSE(cell(model, 0, Column::Status, Qt::ForegroundRole).isValid());  // good: default text colour
    EXPECT_EQ(cell(model, 1, Column::Status, Qt::ForegroundRole).value<QColor>(), severityColour(Severity::Critical));
    EXPECT_EQ(cell(model, 3, Column::Status, Qt::ToolTipRole).toString(), u"No decoder available"_s);
    EXPECT_EQ(cell(model, 3, Column::Algorithm, Qt::ToolTipRole).toString(), u"No decoder available"_s);
}

TEST(ResultsModel, FileColumnShowsTheNameWithItsPathAsTooltip)
{
    const AudioChecksumResultsModel model{{makeResult(u"/music/a/Song.mp3"_s, ChecksumResult::Status::New)}};
    EXPECT_EQ(cell(model, 0, Column::File).toString(), u"Song.mp3"_s);
    EXPECT_TRUE(cell(model, 0, Column::File, Qt::ToolTipRole).toString().endsWith(u"Song.mp3"_s));
    EXPECT_EQ(cell(model, 0, Column::File, AudioChecksumResultsModel::SortRole).toString(), u"song.mp3"_s);
}

TEST(ResultsModel, FlacChecksumsAreExplained)
{
    const AudioChecksumResultsModel model{
        {makeResult(u"/m/a.flac"_s, ChecksumResult::Status::Match, u"aa"_s, u"aa"_s)}};
    EXPECT_TRUE(cell(model, 0, Column::StoredHash, Qt::ToolTipRole).toString().contains(u"FLAC header"_s));
    EXPECT_TRUE(cell(model, 0, Column::Status, Qt::ToolTipRole).toString().contains(u"FLAC header"_s));
}

TEST(ResultsModel, SavedChecksumsAreItalic)
{
    AudioChecksumResultsModel model{{makeResult(u"/m/new.mp3"_s, ChecksumResult::Status::New)}};
    EXPECT_FALSE(cell(model, 0, Column::StoredHash, Qt::FontRole).value<QFont>().italic());
    model.markSaved({model.resultAt(0).track.uniqueFilepath()});
    EXPECT_TRUE(cell(model, 0, Column::StoredHash, Qt::FontRole).value<QFont>().italic());
    EXPECT_EQ(cell(model, 0, Column::StoredHash, Qt::ToolTipRole).toString(), u"Saved in this session"_s);
    EXPECT_EQ(cell(model, 0, Column::StoredHash).toString(), u"aa"_s);
}

TEST(ResultsModel, Summary)
{
    AudioChecksumResultsModel model;
    EXPECT_EQ(model.summary(), u"0 track(s)"_s);
    model.appendResult(makeResult(u"/m/a.mp3"_s, ChecksumResult::Status::Match, u"aa"_s, u"aa"_s));
    model.appendResult(makeResult(u"/m/b.mp3"_s, ChecksumResult::Status::Match, u"aa"_s, u"aa"_s));
    model.appendResult(makeResult(u"/m/c.mp3"_s, ChecksumResult::Status::New));
    model.appendResult(makeResult(u"/m/d.mp3"_s, ChecksumResult::Status::Mismatch, u"aa"_s, u"bb"_s));
    model.appendResult(makeResult(u"/m/e.mp3"_s, ChecksumResult::Status::Error));
    EXPECT_EQ(model.summary(), u"5 track(s) · 2 OK · 1 new · 1 mismatched · 1 failed"_s);
}

TEST(FilterModel, SortsProblemsFirstAndFiltersThem)
{
    AudioChecksumResultsModel model{{
        makeResult(u"/m/a.mp3"_s, ChecksumResult::Status::Match, u"aa"_s, u"aa"_s),
        makeResult(u"/m/b.mp3"_s, ChecksumResult::Status::New),
        makeResult(u"/m/c.mp3"_s, ChecksumResult::Status::Mismatch, u"aa"_s, u"bb"_s),
        makeResult(u"/m/d.mp3"_s, ChecksumResult::Status::Error),
    }};
    AudioChecksumFilterModel proxy;
    proxy.setSourceModel(&model);
    proxy.sort(std::to_underlying(Column::Status), Qt::DescendingOrder);
    const auto fileAt = [&proxy](int row) {
        return proxy.index(row, std::to_underlying(Column::File)).data().toString();
    };
    EXPECT_EQ(fileAt(0), u"c.mp3"_s);  // mismatch
    EXPECT_EQ(fileAt(1), u"d.mp3"_s);  // error
    EXPECT_EQ(fileAt(2), u"b.mp3"_s);  // new
    EXPECT_EQ(fileAt(3), u"a.mp3"_s);  // match

    proxy.setProblemsOnly(true);
    EXPECT_TRUE(proxy.problemsOnly());
    EXPECT_EQ(proxy.rowCount(), 2);
    proxy.setProblemsOnly(false);
    EXPECT_EQ(proxy.rowCount(), 4);
}

} // namespace
} // namespace Fooyin::AudioChecksum
