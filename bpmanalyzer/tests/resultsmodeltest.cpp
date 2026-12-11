/*
 * Fooyin BPM Analyzer Plugin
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

#include "bpmanalyzerresultsmodel.h"

#include <gtest/gtest.h>

#include <QFont>

#include <array>

using namespace Qt::StringLiterals;

namespace Fooyin::BpmAnalyzer {
namespace {

BpmResult makeResult(const QString& path, BpmResult::Status status, const QString& analyzed = u"128"_s,
                     const QString& stored = {}, bool writable = true)
{
    BpmResult result;
    result.track       = Track{path};
    result.analyzedBpm = analyzed;
    result.storedBpm   = stored;
    result.status      = status;
    result.writable    = writable;
    return result;
}

TEST(ResultsModel, SavesAnalysedValuesThatDifferFromTheTag)
{
    BpmAnalyzerResultsModel model{{
        makeResult(u"/m/new.mp3"_s, BpmResult::Status::New),
        makeResult(u"/m/same.mp3"_s, BpmResult::Status::New, u"128"_s, u"128"_s),
        makeResult(u"/m/other.mp3"_s, BpmResult::Status::New, u"128"_s, u"64"_s),
        makeResult(u"/m/skipped.mp3"_s, BpmResult::Status::Skipped, {}, u"90"_s),
        makeResult(u"/m/error.mp3"_s, BpmResult::Status::Error, {}),
        makeResult(u"/m/readonly.mp3"_s, BpmResult::Status::New, u"128"_s, {}, false),
    }};
    const auto toSave = model.resultsToSave();
    ASSERT_EQ(toSave.size(), 2);
    EXPECT_EQ(toSave.at(0).track.filepath(), u"/m/new.mp3"_s);
    EXPECT_EQ(toSave.at(1).track.filepath(), u"/m/other.mp3"_s);
    EXPECT_EQ(model.nonWritableCount(), 1);
}

TEST(ResultsModel, ScaleBpmKeepsThePrecision)
{
    BpmAnalyzerResultsModel model{{
        makeResult(u"/m/a.mp3"_s, BpmResult::Status::New, u"64"_s),
        makeResult(u"/m/b.mp3"_s, BpmResult::Status::New, u"87.25"_s),
        makeResult(u"/m/c.mp3"_s, BpmResult::Status::Error, {}),
    }};
    model.scaleBpm({0, 1, 2, 7}, 2.0F);
    EXPECT_EQ(model.results().at(0).analyzedBpm, u"128"_s);
    EXPECT_EQ(model.results().at(1).analyzedBpm, u"174.50"_s);
    EXPECT_TRUE(model.results().at(2).analyzedBpm.isEmpty());
    model.scaleBpm({0}, 0.5F);
    EXPECT_EQ(model.results().at(0).analyzedBpm, u"64"_s);
}

TEST(ResultsModel, MarkSavedStoresTheValue)
{
    BpmAnalyzerResultsModel model{{makeResult(u"/m/new.mp3"_s, BpmResult::Status::New)}};
    const auto path = model.resultAt(0).track.uniqueFilepath();
    model.markSaved({path}, {{path, u"128"_s}});
    EXPECT_EQ(model.results().at(0).storedBpm, u"128"_s);
    EXPECT_EQ(model.results().at(0).status, BpmResult::Status::Updated);
    EXPECT_TRUE(model.resultsToSave().isEmpty());
}

TEST(ResultsModel, IntegerBpmTagsKeepTheAnalysedPrecision)
{
    auto result = makeResult(u"/m/tempo.m4a"_s, BpmResult::Status::New, u"127.50"_s);
    result.integerTag = true;
    BpmAnalyzerResultsModel model{{result}};
    const auto path = result.track.uniqueFilepath();
    ASSERT_EQ(model.resultsToSave().size(), 1);
    const auto value = bpmTagValue(model.resultsToSave().front());
    EXPECT_EQ(value, u"128"_s);
    model.markSaved({path}, {{path, value}});
    EXPECT_EQ(model.resultAt(0).analyzedBpm, u"127.50"_s);
    EXPECT_EQ(model.resultAt(0).storedBpm, u"128"_s);
    EXPECT_EQ(stateOf(model.resultAt(0)), BpmState::Unchanged);
    EXPECT_TRUE(model.resultsToSave().isEmpty());
}

using Column = BpmAnalyzerResultsModel::Column;

QVariant cell(const BpmAnalyzerResultsModel& model, int row, Column column, int role = Qt::DisplayRole)
{
    return model.index(row, std::to_underlying(column)).data(role);
}

TEST(ResultsModel, StatusColumnComesFirstLikeTheOtherPlugins)
{
    const BpmAnalyzerResultsModel model;
    EXPECT_EQ(model.columnCount(), 4);
    EXPECT_EQ(model.headerData(0, Qt::Horizontal, Qt::DisplayRole).toString(), u"Status"_s);
    EXPECT_EQ(model.headerData(1, Qt::Horizontal, Qt::DisplayRole).toString(), u"File"_s);
    EXPECT_EQ(model.headerData(2, Qt::Horizontal, Qt::DisplayRole).toString(), u"BPM"_s);
    EXPECT_EQ(model.headerData(3, Qt::Horizontal, Qt::DisplayRole).toString(), u"Stored BPM"_s);
}

TEST(ResultsModel, StatesAndSeverities)
{
    auto error        = makeResult(u"/m/e.mp3"_s, BpmResult::Status::Error, {});
    error.errorString = u"No decoder available"_s;
    const BpmAnalyzerResultsModel model{{
        makeResult(u"/m/a.mp3"_s, BpmResult::Status::New),
        makeResult(u"/m/b.mp3"_s, BpmResult::Status::New, u"128"_s, u"128"_s),
        makeResult(u"/m/c.mp3"_s, BpmResult::Status::New, u"128"_s, u"64"_s),
        makeResult(u"/m/d.mp3"_s, BpmResult::Status::Skipped, {}, u"90"_s),
        error,
    }};
    const QStringList texts{u"New"_s, u"Unchanged"_s, u"Changed"_s, u"Skipped"_s, u"Error"_s};
    const std::array severities{Severity::Good, Severity::Good, Severity::Warning, Severity::Neutral, Severity::Critical};
    for(int row{0}; row < 5; ++row) {
        EXPECT_EQ(cell(model, row, Column::Status).toString(), texts.at(row)) << row;
        EXPECT_EQ(cell(model, row, Column::Status, BpmAnalyzerResultsModel::SeverityRole).toInt(),
                  static_cast<int>(severities.at(row)))
            << row;
        EXPECT_FALSE(cell(model, row, Column::Status, Qt::DecorationRole).value<QIcon>().isNull());
        EXPECT_TRUE(cell(model, row, Column::Status, Qt::FontRole).value<QFont>().bold());
    }
    EXPECT_FALSE(cell(model, 0, Column::Status, Qt::ForegroundRole).isValid());
    EXPECT_EQ(cell(model, 2, Column::Status, Qt::ForegroundRole).value<QColor>(), severityColour(Severity::Warning));
    // Errors are red, not the yellow of a changed BPM.
    EXPECT_EQ(cell(model, 4, Column::Status, Qt::ForegroundRole).value<QColor>(), severityColour(Severity::Critical));
    EXPECT_EQ(cell(model, 2, Column::Status, Qt::ToolTipRole).toString(),
              u"The analysed BPM (128) differs from the stored tag (64)."_s);
    EXPECT_EQ(cell(model, 4, Column::Status, Qt::ToolTipRole).toString(), u"No decoder available"_s);
    EXPECT_EQ(cell(model, 4, Column::AnalyzedBpm, Qt::ToolTipRole).toString(), u"No decoder available"_s);
}

TEST(ResultsModel, BpmColumnsSortAsNumbers)
{
    const BpmAnalyzerResultsModel model{{makeResult(u"/m/a.mp3"_s, BpmResult::Status::New, u"95.5"_s),
                                         makeResult(u"/m/b.mp3"_s, BpmResult::Status::Error, {})}};
    EXPECT_DOUBLE_EQ(cell(model, 0, Column::AnalyzedBpm, BpmAnalyzerResultsModel::SortRole).toDouble(), 95.5);
    EXPECT_DOUBLE_EQ(cell(model, 1, Column::AnalyzedBpm, BpmAnalyzerResultsModel::SortRole).toDouble(), -1.0);
    EXPECT_DOUBLE_EQ(cell(model, 0, Column::StoredBpm, BpmAnalyzerResultsModel::SortRole).toDouble(), -1.0);
    // Left-aligned like fakebitrate's Tag column (the last column stretches).
    EXPECT_FALSE(cell(model, 0, Column::AnalyzedBpm, Qt::TextAlignmentRole).isValid());
    EXPECT_FALSE(cell(model, 0, Column::StoredBpm, Qt::TextAlignmentRole).isValid());
    EXPECT_EQ(cell(model, 0, Column::File).toString(), u"a.mp3"_s);
}

TEST(ResultsModel, ScalingUpdatesTheState)
{
    BpmAnalyzerResultsModel model{{makeResult(u"/m/a.mp3"_s, BpmResult::Status::New, u"64"_s, u"128"_s)}};
    EXPECT_EQ(cell(model, 0, Column::Status).toString(), u"Changed"_s);
    model.scaleBpm({0}, 2.0F);
    EXPECT_EQ(cell(model, 0, Column::Status).toString(), u"Unchanged"_s);
    EXPECT_TRUE(model.resultsToSave().isEmpty());
}

TEST(ResultsModel, SavedBpmIsItalic)
{
    BpmAnalyzerResultsModel model{{makeResult(u"/m/a.mp3"_s, BpmResult::Status::New)}};
    const auto path = model.resultAt(0).track.uniqueFilepath();
    model.markSaved({path}, {{path, u"128"_s}});
    EXPECT_TRUE(cell(model, 0, Column::StoredBpm, Qt::FontRole).value<QFont>().italic());
    EXPECT_EQ(cell(model, 0, Column::StoredBpm, Qt::ToolTipRole).toString(), u"Saved in this session"_s);
    EXPECT_EQ(cell(model, 0, Column::Status).toString(), u"Unchanged"_s);
}

TEST(ResultsModel, Summary)
{
    BpmAnalyzerResultsModel model;
    EXPECT_EQ(model.summary(), u"0 track(s)"_s);
    model.setResults({
        makeResult(u"/m/a.mp3"_s, BpmResult::Status::New),
        makeResult(u"/m/b.mp3"_s, BpmResult::Status::New, u"128"_s, u"128"_s),
        makeResult(u"/m/c.mp3"_s, BpmResult::Status::New, u"128"_s, u"64"_s),
        makeResult(u"/m/d.mp3"_s, BpmResult::Status::Skipped, {}, u"90"_s),
        makeResult(u"/m/e.mp3"_s, BpmResult::Status::Error, {}),
    });
    EXPECT_EQ(model.summary(), u"5 track(s) · 2 OK · 1 changed · 1 skipped · 1 failed"_s);
}

TEST(FilterModel, SortsChangesFirstAndFiltersThem)
{
    BpmAnalyzerResultsModel model{{
        makeResult(u"/m/a.mp3"_s, BpmResult::Status::New, u"120"_s),
        makeResult(u"/m/b.mp3"_s, BpmResult::Status::Skipped, {}, u"90"_s),
        makeResult(u"/m/c.mp3"_s, BpmResult::Status::New, u"128"_s, u"64"_s),
        makeResult(u"/m/d.mp3"_s, BpmResult::Status::New, u"80"_s),
    }};
    BpmAnalyzerFilterModel proxy;
    proxy.setSourceModel(&model);
    const auto fileAt = [&proxy](int row) {
        return proxy.index(row, std::to_underlying(Column::File)).data().toString();
    };
    proxy.sort(std::to_underlying(Column::Status), Qt::DescendingOrder);
    EXPECT_EQ(fileAt(0), u"c.mp3"_s);  // changed
    EXPECT_EQ(fileAt(1), u"b.mp3"_s);  // skipped
    proxy.sort(std::to_underlying(Column::AnalyzedBpm), Qt::AscendingOrder);
    EXPECT_EQ(fileAt(0), u"b.mp3"_s);  // no value
    EXPECT_EQ(fileAt(1), u"d.mp3"_s);  // 80 before 120: numeric, not text
    EXPECT_EQ(fileAt(2), u"a.mp3"_s);

    proxy.setChangedOnly(true);
    EXPECT_TRUE(proxy.changedOnly());
    EXPECT_EQ(proxy.rowCount(), 1);
}

} // namespace
} // namespace Fooyin::BpmAnalyzer
