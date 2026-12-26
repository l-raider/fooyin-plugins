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

#include "keyanalyzerresultsmodel.h"

#include <gtest/gtest.h>

#include <QFont>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer {
namespace {

using Column = KeyAnalyzerResultsModel::Column;

KeyResult analysed(const QString& path, const QString& key, const QStringList& initialKey = {}, const QStringList& keyField = {})
{
    KeyResult result;
    result.track = Track{path};
    if(!initialKey.isEmpty()) {
        result.track.replaceExtraTag(QLatin1String{InitialKeyField}, initialKey);
    }
    if(!keyField.isEmpty()) {
        result.track.replaceExtraTag(QLatin1String{KeyField}, keyField);
    }
    result.stored       = keyTagsOf(result.track);
    result.key          = parseKey(key);
    result.withKeyField = path.endsWith(u".flac"_s);
    return result;
}

KeyResult skipped(const QString& path, const QString& stored)
{
    KeyResult result = analysed(path, {}, {stored});
    result.status    = KeyResult::Status::Skipped;
    return result;
}

KeyResult failed(const QString& path)
{
    KeyResult result   = analysed(path, {});
    result.status      = KeyResult::Status::Error;
    result.errorString = u"No decoder available"_s;
    return result;
}

QVariant cell(const QAbstractItemModel& model, int row, Column column, int role = Qt::DisplayRole)
{
    return model.index(row, std::to_underlying(column)).data(role);
}

QList<KeyResult> oneOfEach()
{
    KeyResult notSaved = analysed(u"/m/f.mp3"_s, u"8A"_s);
    notSaved.saveError = u"Disk full"_s;
    return {analysed(u"/m/a.mp3"_s, u"8A"_s),          analysed(u"/m/b.mp3"_s, u"8A"_s, {u"8A"_s}),
            analysed(u"/m/c.mp3"_s, u"8A"_s, {u"Am"_s}), analysed(u"/m/d.mp3"_s, u"8A"_s, {u"9A"_s}),
            skipped(u"/m/e.mp3"_s, u"9A"_s),           notSaved,
            failed(u"/m/g.mp3"_s)};
}

TEST(ResultsModel, StatesAndSeverities)
{
    const KeyAnalyzerResultsModel model{oneOfEach()};
    const QStringList texts{u"New"_s,     u"Unchanged"_s, u"Same key, other notation"_s, u"Changed"_s,
                            u"Skipped"_s, u"Not saved"_s, u"Error"_s};
    const QList<Severity> severities{Severity::Good,    Severity::Good,     Severity::Good,    Severity::Warning,
                                     Severity::Neutral, Severity::Critical, Severity::Critical};
    ASSERT_EQ(model.rowCount(), texts.size());
    for(int row{0}; row < model.rowCount(); ++row) {
        EXPECT_EQ(cell(model, row, Column::Status).toString(), texts.at(row));
        EXPECT_EQ(cell(model, row, Column::Status, KeyAnalyzerResultsModel::SeverityRole).toInt(),
                  static_cast<int>(severities.at(row)))
            << row;
        EXPECT_FALSE(cell(model, row, Column::Status, Qt::DecorationRole).value<QIcon>().isNull());
    }
    EXPECT_EQ(model.summary(), u"7 track(s) · 2 OK · 1 in other notation · 1 changed · 1 not saved · 1 skipped · 1 failed"_s);
    EXPECT_EQ(cell(model, 5, Column::Status, Qt::ToolTipRole).toString(), u"Disk full"_s);
    EXPECT_EQ(cell(model, 6, Column::Status, Qt::ToolTipRole).toString(), u"No decoder available"_s);
    EXPECT_EQ(cell(model, 3, Column::Status, Qt::ToolTipRole).toString(),
              u"The key (8A) differs from the stored tag (9A)."_s);
}

TEST(ResultsModel, ColumnsMatchTheBpmAnalyzer)
{
    const KeyAnalyzerResultsModel model;
    QStringList headers;
    for(int column{0}; column < model.columnCount(); ++column) {
        headers.append(model.headerData(column, Qt::Horizontal, Qt::DisplayRole).toString());
    }
    EXPECT_EQ(headers, (QStringList{u"Status"_s, u"File"_s, u"Key"_s, u"Stored key"_s}));
    EXPECT_EQ(model.summary(), u"0 track(s)"_s);
}

TEST(ResultsModel, TooltipsShowOtherNamesAndConflictingFields)
{
    auto detected      = analysed(u"/m/a.flac"_s, u"8A"_s, {u"8A"_s}, {u"9A"_s, u"x"_s});
    detected.algorithm = KeyAlgorithm::QueenMary;
    auto readOnly      = analysed(u"/m/b.flac"_s, u"8A"_s);
    readOnly.writable  = false;
    const KeyAnalyzerResultsModel model{{detected, readOnly}};
    EXPECT_EQ(cell(model, 0, Column::Key).toString(), u"8A"_s);
    EXPECT_EQ(cell(model, 0, Column::Key, Qt::ToolTipRole).toString(), u"8A · Am · 1m"_s);
    EXPECT_EQ(cell(model, 0, Column::StoredKey).toString(), u"8A"_s);
    EXPECT_EQ(cell(model, 0, Column::StoredKey, Qt::ToolTipRole).toString(), u"INITIALKEY: 8A\nKEY: 9A; x"_s);
    EXPECT_EQ(cell(model, 0, Column::Status, Qt::ToolTipRole).toString(),
              u"The key (8A) is not stored in all key fields of this file.\nDetected by Queen Mary."_s);
    EXPECT_TRUE(cell(model, 1, Column::Status, Qt::ToolTipRole).toString().contains(u"Read-only"_s));
}

TEST(ResultsModel, KeysSortInWheelOrder)
{
    KeyAnalyzerResultsModel model{{
        analysed(u"/m/a.mp3"_s, u"10A"_s, {u"12B"_s}),
        analysed(u"/m/b.mp3"_s, u"2B"_s, {u"unknown"_s}),
        failed(u"/m/c.mp3"_s),
        analysed(u"/m/d.mp3"_s, u"2A"_s, {u"Am"_s}),
    }};
    KeyAnalyzerFilterModel proxy;
    proxy.setSourceModel(&model);
    const auto files = [&proxy] {
        QString names;
        for(int row{0}; row < proxy.rowCount(); ++row) {
            names += cell(proxy, row, Column::File).toString().front();
        }
        return names;
    };
    proxy.sort(std::to_underlying(Column::Key), Qt::AscendingOrder);
    EXPECT_EQ(files(), u"cdba"_s);
    proxy.sort(std::to_underlying(Column::StoredKey), Qt::AscendingOrder);
    EXPECT_EQ(files(), u"cbda"_s);
}

TEST(ResultsModel, SavePlanFollowsTheKeyFields)
{
    const auto saves = [](const QString& path, const QStringList& initialKey, const QStringList& key, bool conversions) {
        const KeyAnalyzerResultsModel model{{analysed(path, u"8A"_s, initialKey, key)}};
        return !model.savePlan(conversions).rows.isEmpty();
    };
    EXPECT_TRUE(saves(u"/m/a.mp3"_s, {}, {}, false));
    EXPECT_FALSE(saves(u"/m/a.mp3"_s, {u"8A"_s}, {u"9A"_s}, true));
    EXPECT_TRUE(saves(u"/m/a.flac"_s, {u"8A"_s}, {u"9A"_s}, false));
    EXPECT_TRUE(saves(u"/m/a.flac"_s, {}, {u"8A"_s}, false));
    EXPECT_FALSE(saves(u"/m/a.flac"_s, {u"8A"_s}, {u"8A"_s}, true));
    EXPECT_TRUE(saves(u"/m/a.mp3"_s, {u"Am"_s}, {}, true));
    EXPECT_FALSE(saves(u"/m/a.mp3"_s, {u"Am"_s}, {}, false));
}

TEST(ResultsModel, SavePlanCountsFilesOnce)
{
    auto readOnly     = analysed(u"/m/r.mp3"_s, u"8A"_s);
    readOnly.writable = false;
    QList<KeyResult> results = oneOfEach();
    results.append({analysed(u"/m/a.mp3"_s, u"8A"_s), readOnly});
    const KeyAnalyzerResultsModel model{results};
    const SavePlan all = model.savePlan(true);
    EXPECT_EQ(all.rows, (QList<int>{0, 2, 3, 5})) << "new, notation, changed and not saved; the second a.mp3 is the same file";
    EXPECT_EQ(all.conversions, 1);
    EXPECT_EQ(all.readOnly, 1);
    EXPECT_EQ(model.savePlan(false).rows, (QList<int>{0, 3, 5}));
}

TEST(ResultsModel, EditingUpdatesTheState)
{
    KeyAnalyzerResultsModel model{{analysed(u"/m/a.mp3"_s, u"8A"_s, {u"8B"_s}), skipped(u"/m/b.mp3"_s, u"8A"_s)}};
    EXPECT_EQ(stateOf(model.resultAt(0)), KeyState::Changed);
    model.markNotSaved(model.resultAt(0).track, u"Disk full"_s);
    EXPECT_EQ(stateOf(model.resultAt(0)), KeyState::NotSaved);
    model.editKeys({0, 1, 9, -1}, [](MusicalKey key) { return key.relative(); });
    EXPECT_EQ(model.resultAt(0).keyText(), u"8B"_s);
    EXPECT_EQ(stateOf(model.resultAt(0)), KeyState::Unchanged);
    EXPECT_EQ(stateOf(model.resultAt(1)), KeyState::Skipped);
    EXPECT_FALSE(model.resultAt(1).key);
}

TEST(ResultsModel, EditingChangesAllRowsOfAFileOnce)
{
    const auto relative = [](MusicalKey key) { return key.relative(); };
    KeyAnalyzerResultsModel model{{analysed(u"/m/a.mp3"_s, u"8A"_s), analysed(u"/m/a.mp3"_s, u"8A"_s),
                                   analysed(u"/m/b.mp3"_s, u"8A"_s)}};
    const auto keys = [&model] {
        QStringList texts;
        for(const KeyResult& result : model.results()) {
            texts.append(result.keyText());
        }
        return texts;
    };
    model.editKeys({1}, relative);
    EXPECT_EQ(keys(), (QStringList{u"8B"_s, u"8B"_s, u"8A"_s}));
    model.editKeys({0, 1, 2}, relative);
    EXPECT_EQ(keys(), (QStringList{u"8A"_s, u"8A"_s, u"8B"_s}));
}

TEST(ResultsModel, SavedKeysAreMarkedUntilTheyChangeElsewhere)
{
    KeyAnalyzerResultsModel model{{analysed(u"/m/a.mp3"_s, u"8A"_s), analysed(u"/m/a.mp3"_s, u"9A"_s)}};
    const Track saved = *withKeyTags(model.resultAt(0).track, false, u"8A"_s);
    model.markSaved(saved);
    EXPECT_EQ(stateOf(model.resultAt(0)), KeyState::Unchanged);
    EXPECT_EQ(stateOf(model.resultAt(1)), KeyState::Changed) << "another row of the same file";
    EXPECT_TRUE(cell(model, 0, Column::StoredKey, Qt::FontRole).value<QFont>().italic());
    EXPECT_TRUE(cell(model, 0, Column::StoredKey, Qt::ToolTipRole).toString().contains(u"playing"_s));

    model.refreshTrack(saved); // the library's own notification about the save
    EXPECT_TRUE(model.resultAt(0).savedTag);
    model.refreshTrack(*withKeyTags(saved, false, u"1A"_s));
    EXPECT_FALSE(model.resultAt(0).savedTag);
    EXPECT_EQ(stateOf(model.resultAt(0)), KeyState::Changed);
}

TEST(ResultsModel, SubsongsAreDifferentTracks)
{
    auto first  = analysed(u"/m/a.sid"_s, u"8A"_s);
    auto second = analysed(u"/m/a.sid"_s, u"8A"_s);
    second.track.setSubsong(1);
    KeyAnalyzerResultsModel model{{first, second}};
    model.refreshTrack(*withKeyTags(second.track, false, u"8A"_s));
    EXPECT_EQ(stateOf(model.resultAt(0)), KeyState::New);
    EXPECT_EQ(stateOf(model.resultAt(1)), KeyState::Unchanged);
}

TEST(FilterModel, ShowsChangedAndFailedRows)
{
    KeyAnalyzerResultsModel model{oneOfEach()};
    KeyAnalyzerFilterModel proxy;
    proxy.setSourceModel(&model);
    EXPECT_EQ(proxy.rowCount(), 7);
    proxy.setChangedOnly(true);
    ASSERT_EQ(proxy.rowCount(), 3);
    proxy.sort(std::to_underlying(Column::File), Qt::AscendingOrder);
    EXPECT_EQ(cell(proxy, 0, Column::Status).toString(), u"Changed"_s);
    EXPECT_EQ(cell(proxy, 1, Column::Status).toString(), u"Not saved"_s);
    EXPECT_EQ(cell(proxy, 2, Column::Status).toString(), u"Error"_s);
}

} // namespace
} // namespace Fooyin::KeyAnalyzer
