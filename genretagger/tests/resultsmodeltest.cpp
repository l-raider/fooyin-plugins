/*
 * Fooyin Genre Tagger Plugin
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

#include "genredelegate.h"
#include "genretaggercsv.h"
#include "genretaggerresultsmodel.h"
#include "tags/genretagwriter.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {
namespace {

using Column = GenreTaggerResultsModel::Column;

ScoredNames clear(const QStringList& names)
{
    ScoredNames result;
    for(const QString& name : names) {
        result.append({.name = name, .score = 0.62F, .clear = true});
    }
    return result;
}

//! A result with the suggestions Deep House and House, Deep House, Happy.
GenreResult result(const QString& path, const PerField<QStringList>& stored = {},
                   ExistingTags existing = ExistingTags::FillIn)
{
    GenreResult result;
    result.track        = Track{path};
    result.stored       = stored;
    result.existingTags = {existing, existing, existing};
    result.usable       = {true, true, true};
    result.limits       = {2, 4, 2};
    result.suggestions  = {clear({u"Deep House"_s, u"House"_s}), clear({u"Deep House"_s}), clear({u"Happy"_s})};
    return result;
}

TagState stateAfter(GenreResult value)
{
    updateChanges(value);
    return stateOf(value);
}

QString text(const GenreTaggerResultsModel& model, int row, Column column, int role = Qt::DisplayRole)
{
    return model.index(row, std::to_underlying(column)).data(role).toString();
}

const PerField<QStringList> All{{u"Rock"_s}, {u"Rock"_s}, {u"Dark"_s}};

TEST(State, FollowsWhatSavingWouldDo)
{
    EXPECT_EQ(stateAfter(result(u"/a"_s)), TagState::New);
    EXPECT_EQ(stateAfter(result(u"/a"_s, {{u"Rock"_s}, {}, {}})), TagState::New);
    EXPECT_EQ(stateAfter(result(u"/a"_s, All)), TagState::Unchanged);
    EXPECT_EQ(stateAfter(result(u"/a"_s, All, ExistingTags::Replace)), TagState::Changed);
    EXPECT_EQ(stateAfter(result(u"/a"_s, All, ExistingTags::Add)), TagState::Changed);
    EXPECT_EQ(stateAfter(result(u"/a"_s, {{u"House"_s, u"Deep House"_s}, {u"Deep House"_s}, {u"Happy"_s}},
                                ExistingTags::Replace)),
              TagState::Unchanged);

    auto unsure        = result(u"/a"_s);
    unsure.suggestions = {{{.name = u"Pop"_s, .score = 0.01F, .clear = false}}, {}, {}};
    EXPECT_EQ(stateAfter(unsure), TagState::Unsure);
    unsure.suggestions[Field::Style] = clear({u"Soundtrack"_s});
    EXPECT_EQ(stateAfter(unsure), TagState::New) << "a style alone is a result";

    auto other   = result(u"/a"_s);
    other.status = GenreResult::Status::Skipped;
    EXPECT_EQ(stateAfter(other), TagState::Skipped);
    other.status = GenreResult::Status::Error;
    EXPECT_EQ(stateAfter(other), TagState::Error);
    other.status    = GenreResult::Status::Analysed;
    other.saveError = u"No"_s;
    EXPECT_EQ(stateAfter(other), TagState::NotSaved);
}

TEST(ResultsModel, ShowsNewAndStoredValuesSideBySide)
{
    const GenreTaggerResultsModel model{{result(u"/music/a.flac"_s, All, ExistingTags::Replace)}};
    EXPECT_EQ(text(model, 0, Column::Status), u"Changed"_s);
    EXPECT_EQ(text(model, 0, Column::File), u"a.flac"_s);
    EXPECT_EQ(text(model, 0, Column::Genre), u"Deep House; House"_s);
    EXPECT_EQ(text(model, 0, Column::StoredGenre), u"Rock"_s);
    EXPECT_EQ(text(model, 0, Column::Style), u"Deep House"_s);
    EXPECT_EQ(text(model, 0, Column::StoredStyle), u"Rock"_s);
    EXPECT_EQ(text(model, 0, Column::Mood), u"Happy"_s);
    EXPECT_EQ(text(model, 0, Column::StoredMood), u"Dark"_s);
    EXPECT_TRUE(text(model, 0, Column::Genre, Qt::ToolTipRole).contains(u"Deep House (0.62)"_s));
}

TEST(ResultsModel, AddShowsOnlyTheAdditions)
{
    const GenreTaggerResultsModel model{{result(u"/a.flac"_s, {{u"My Favourites"_s}, {}, {}}, ExistingTags::Add)}};
    EXPECT_EQ(text(model, 0, Column::Genre), u"Deep House"_s);
    EXPECT_TRUE(text(model, 0, Column::Genre, Qt::ToolTipRole).contains(u"My Favourites; Deep House"_s));
}

TEST(ResultsModel, EveryTagHasItsOwnChoiceForExistingValues)
{
    GenreTaggerResultsModel model{{result(u"/a.flac"_s, All)}};
    model.setExistingTags({ExistingTags::FillIn, ExistingTags::Replace, ExistingTags::Add});
    EXPECT_TRUE(text(model, 0, Column::Genre).isEmpty());
    const auto& changes = model.resultAt(0).changes;
    EXPECT_FALSE(changes[Field::Genre].writes);
    EXPECT_EQ(changes[Field::Style].value, QStringList{u"Deep House"_s});
    EXPECT_EQ(changes[Field::Mood].value, (QStringList{u"Dark"_s, u"Happy"_s}));
}

TEST(ResultsModel, TypedGenresHaveToBeInMusicBrainz)
{
    GenreTaggerResultsModel model{{result(u"/a.flac"_s)}};
    const QModelIndex genre = model.index(0, std::to_underlying(Column::Genre));
    const QModelIndex style = model.index(0, std::to_underlying(Column::Style));
    QSignalSpy edited{&model, &GenreTaggerResultsModel::edited};
    QSignalSpy rejected{&model, &GenreTaggerResultsModel::editRejected};

    EXPECT_TRUE(genre.flags().testFlag(Qt::ItemIsEditable));
    EXPECT_FALSE(model.index(0, std::to_underlying(Column::StoredGenre)).flags().testFlag(Qt::ItemIsEditable));

    EXPECT_TRUE(model.setData(genre, u"Deep House; House"_s, Qt::EditRole));
    EXPECT_TRUE(edited.isEmpty()) << "nothing was changed";
    EXPECT_TRUE(model.setData(genre, u"drum & bass; UK GARAGE;"_s, Qt::EditRole));
    EXPECT_EQ(text(model, 0, Column::Genre), u"Drum and Bass; UK Garage"_s);
    EXPECT_FALSE(model.setData(genre, u"House; My Favourites"_s, Qt::EditRole));
    EXPECT_EQ(rejected.size(), 1);
    EXPECT_EQ(text(model, 0, Column::Genre), u"Drum and Bass; UK Garage"_s);

    EXPECT_TRUE(model.setData(style, u"Anything goes"_s, Qt::EditRole));
    EXPECT_EQ(text(model, 0, Column::Style), u"Anything goes"_s);
    EXPECT_TRUE(model.setData(style, QString{}, Qt::EditRole));
    EXPECT_FALSE(model.resultAt(0).changes[Field::Style].writes);
    EXPECT_EQ(edited.size(), 3);
}

TEST(ResultsModel, EditsOverrideFillIn)
{
    GenreTaggerResultsModel model{{result(u"/a.flac"_s, All)}};
    EXPECT_TRUE(text(model, 0, Column::Genre).isEmpty());
    EXPECT_TRUE(model.savePlan().rows.isEmpty());
    model.toggleValue(0, Field::Genre, u"Trance"_s);
    EXPECT_EQ(text(model, 0, Column::Status), u"Changed"_s);
    EXPECT_EQ(model.savePlan().rows, QList<int>{0});
    model.toggleValue(0, Field::Genre, u"Trance"_s);
    EXPECT_EQ(text(model, 0, Column::Status), u"Unchanged"_s);
}

TEST(ResultsModel, AFileListedTwiceIsEditedAndSavedOnce)
{
    GenreTaggerResultsModel model{{result(u"/a.flac"_s), result(u"/b.flac"_s), result(u"/a.flac"_s)}};
    model.editField(0, Field::Genre, {u"Trance"_s});
    EXPECT_EQ(text(model, 2, Column::Genre), u"Trance"_s);
    EXPECT_EQ(text(model, 1, Column::Genre), u"Deep House; House"_s);
    EXPECT_EQ(model.savePlan().rows, (QList<int>{0, 1}));
}

TEST(ResultsModel, ReadOnlyTracksAreCountedSeparately)
{
    auto readOnly     = result(u"/a.cue"_s);
    readOnly.writable = false;
    const GenreTaggerResultsModel model{{readOnly, result(u"/b.flac"_s)}};
    EXPECT_EQ(model.savePlan().rows, QList<int>{1});
    EXPECT_EQ(model.savePlan().readOnly, 1);
}

//! A write of the changes of row 0, cut down to @p genres when set.
PreparedWrite written(const GenreTaggerResultsModel& model, const std::optional<QStringList>& genres = {})
{
    const GenreResult& row = model.resultAt(0);
    PreparedWrite write;
    write.track = row.track;
    for(const Field field : AllFields) {
        if(row.changes[field].writes) {
            write.values[field] = row.changes[field].value;
        }
    }
    if(genres) {
        write.values[Field::Genre] = genres;
        write.values[Field::Mood].reset();
        write.note = u"Left out"_s;
    }
    write.track->setGenres(write.values[Field::Genre].value_or(row.stored[Field::Genre]));
    for(const auto& [field, tag] : {std::pair{Field::Style, u"STYLE"_s}, std::pair{Field::Mood, u"MOOD"_s}}) {
        if(const auto& values = write.values[field]) {
            write.track->replaceExtraTag(tag, *values);
        }
    }
    return write;
}

TEST(ResultsModel, NothingIsLeftToSaveAfterSaving)
{
    for(const auto existing : {ExistingTags::FillIn, ExistingTags::Replace, ExistingTags::Add}) {
        for(const bool cut : {false, true}) {
            GenreTaggerResultsModel model{{result(u"/a.mp3"_s, {}, existing)}};
            model.editField(0, Field::Style, {u"My style"_s});
            model.markSaved(cut ? written(model, QStringList{u"Deep House"_s}) : written(model));
            EXPECT_TRUE(model.savePlan().rows.isEmpty()) << static_cast<int>(existing) << cut;
            EXPECT_EQ(text(model, 0, Column::Status), u"Unchanged"_s);
            EXPECT_EQ(text(model, 0, Column::StoredStyle), u"My style"_s);
            EXPECT_EQ(text(model, 0, Column::Status, Qt::ToolTipRole).contains(u"Left out"_s), cut);
            if(existing != ExistingTags::Add) {
                EXPECT_EQ(text(model, 0, Column::Style), u"My style"_s) << "still shown";
            }
        }
    }
}

TEST(ResultsModel, AGenreTypedAfterSavingIsLeftAlone)
{
    GenreTaggerResultsModel model{{result(u"/a.mp3"_s)}};
    model.editField(0, Field::Genre, {u"Trance"_s});
    model.markSaved(written(model));
    Track changed = model.resultAt(0).track;
    changed.setGenres({u"Rock"_s});
    model.refreshTrack(changed);
    EXPECT_EQ(text(model, 0, Column::StoredGenre), u"Rock"_s);
    EXPECT_TRUE(text(model, 0, Column::Genre).isEmpty());
    EXPECT_TRUE(model.savePlan().rows.isEmpty());
}

TEST(ResultsModel, AGenreChangedElsewhereAfterOverwritingIsLeftAlone)
{
    GenreTaggerResultsModel model{{result(u"/a.mp3"_s, All, ExistingTags::Replace)}};
    model.markSaved(written(model));
    model.setExistingTags({ExistingTags::FillIn, ExistingTags::FillIn, ExistingTags::FillIn});
    Track changed = model.resultAt(0).track;
    changed.setGenres({u"Trance"_s});
    model.refreshTrack(changed);
    EXPECT_TRUE(text(model, 0, Column::Genre).isEmpty());
    EXPECT_TRUE(model.savePlan().rows.isEmpty());
}

TEST(ResultsModel, OverwritingLeavesSavedValuesAlone)
{
    for(const bool cut : {false, true}) {
        GenreTaggerResultsModel model{{result(u"/a.mp3"_s)}};
        model.editField(0, Field::Genre, {u"Trance"_s});
        model.markSaved(cut ? written(model, QStringList{u"Deep House"_s}) : written(model));
        model.setExistingTags({ExistingTags::Replace, ExistingTags::Replace, ExistingTags::Replace});
        EXPECT_EQ(text(model, 0, Column::Genre), cut ? u"Deep House"_s : u"Trance"_s);
        EXPECT_TRUE(model.savePlan().rows.isEmpty());
    }
}

TEST(ResultsModel, OverwritingReplacesWhatSuggestionsWereAddedTo)
{
    constexpr PerField<ExistingTags> Replace{ExistingTags::Replace, ExistingTags::Replace, ExistingTags::Replace};
    for(const bool typed : {false, true}) {
        GenreTaggerResultsModel model{{result(u"/a.mp3"_s, {{u"Rock"_s}, {}, {}}, ExistingTags::Add)}};
        if(typed) {
            model.editField(0, Field::Genre, {u"Trance"_s});
        }
        model.markSaved(written(model));
        EXPECT_TRUE(model.savePlan().rows.isEmpty());
        model.setExistingTags(Replace);
        EXPECT_EQ(text(model, 0, Column::Genre), typed ? QString{} : u"Deep House; House"_s);
    }

    GenreTaggerResultsModel cleared{{result(u"/a.mp3"_s, {{u"Rock"_s}, {}, {}}, ExistingTags::Add)}};
    cleared.markSaved(written(cleared));
    cleared.editField(0, Field::Genre, {});
    cleared.setExistingTags(Replace);
    EXPECT_TRUE(text(cleared, 0, Column::Genre).isEmpty()) << "cleared by hand";
}

TEST(ResultsModel, EditingManyRowsIsReportedOnce)
{
    GenreTaggerResultsModel model{{result(u"/a.flac"_s), result(u"/b.flac"_s), result(u"/c.flac"_s)}};
    int reported{0};
    QObject::connect(&model, &GenreTaggerResultsModel::edited, &model, [&reported]() { ++reported; });
    model.editRows({0, 2}, Field::Mood, {});
    EXPECT_EQ(reported, 1);
    EXPECT_TRUE(text(model, 0, Column::Mood).isEmpty());
    EXPECT_EQ(text(model, 1, Column::Mood), u"Happy"_s);
    EXPECT_TRUE(text(model, 2, Column::Mood).isEmpty());
}

TEST(ResultsModel, FilterHidesWhatNeedsNoAttention)
{
    auto failed   = result(u"/c.flac"_s);
    failed.status = GenreResult::Status::Error;
    GenreTaggerResultsModel model{
        {result(u"/a.flac"_s), result(u"/b.flac"_s, All, ExistingTags::Replace), failed}};
    EXPECT_EQ(model.summary(), u"3 track(s) · 1 new · 1 changed · 1 failed"_s);
    GenreTaggerFilterModel filter;
    filter.setSourceModel(&model);
    EXPECT_EQ(filter.rowCount(), 3);
    filter.setChangedOnly(true);
    EXPECT_EQ(filter.rowCount(), 2);
}

TEST(Csv, HasTheColumnsOfTheEnabledFields)
{
    auto row = result(u"/music/a, b.flac"_s, All, ExistingTags::Replace);
    updateChanges(row);
    EXPECT_EQ(resultsToCsv({row}, {true, false, true}),
              u"Status,Path,Genre,Stored genre,Mood,Stored mood,Error\r\n"
              "Changed,\"/music/a, b.flac\",Deep House; House,Rock,Happy,Dark,\r\n"_s);
    const QTemporaryDir dir;
    EXPECT_TRUE(writeCsvFile(dir.filePath(u"a.csv"_s), {row}, {true, true, true}).isEmpty());
    EXPECT_FALSE(writeCsvFile(dir.filePath(u"missing/a.csv"_s), {row}, {true, true, true}).isEmpty());
}

TEST(GenreCompleter, CompletesTheLastGenre)
{
    GenreCompleter completer;
    const auto completions = [&completer](const QString& text) {
        completer.setCompletionPrefix(text); // as QLineEdit does
        QStringList result;
        for(int row{0}; completer.setCurrentRow(row); ++row) {
            result.append(completer.currentCompletion());
        }
        return result;
    };
    EXPECT_TRUE(completions(u"drum and b"_s).contains(u"Drum and Bass"_s));
    EXPECT_TRUE(completions(u"House; drum and b"_s).contains(u"House; Drum and Bass"_s));
    EXPECT_TRUE(completions(u"House; no such"_s).isEmpty());
}

} // namespace
} // namespace Fooyin::GenreTagger
