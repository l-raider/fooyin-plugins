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
    model.markSaved({model.results().at(0).track.uniqueFilepath()});
    EXPECT_EQ(model.results().at(0).storedBpm, u"128"_s);
    EXPECT_EQ(model.results().at(0).status, BpmResult::Status::Updated);
    EXPECT_TRUE(model.resultsToSave().isEmpty());
}

} // namespace
} // namespace Fooyin::BpmAnalyzer
