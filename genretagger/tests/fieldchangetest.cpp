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

// What is written for every choice of "Existing tags".

#include "rules/fieldchange.h"
#include "rules/moods.h"

#include <gtest/gtest.h>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {
namespace {

ScoredNames clear(const QStringList& names)
{
    ScoredNames result;
    for(const QString& name : names) {
        result.append({.name = name, .score = 0.9F, .clear = true});
    }
    return result;
}

const ScoredNames Suggested = clear({u"Deep House"_s, u"House"_s, u"Techno"_s});

TEST(FieldChange, FillInOnlyWritesEmptyFields)
{
    for(const auto existing : {ExistingTags::FillIn, ExistingTags::SkipWithGenre}) {
        const auto filled = fieldChange(Field::Genre, Suggested, {}, {}, existing, 2);
        EXPECT_TRUE(filled.writes);
        EXPECT_EQ(filled.value, (QStringList{u"Deep House"_s, u"House"_s}));
        EXPECT_EQ(filled.shown, filled.value);

        const auto kept = fieldChange(Field::Genre, Suggested, {}, {u"Rock"_s}, existing, 2);
        EXPECT_FALSE(kept.writes);
        EXPECT_TRUE(kept.shown.isEmpty());
        EXPECT_EQ(kept.value, QStringList{u"Rock"_s});
    }
}

TEST(FieldChange, ReplaceShowsAndWritesNewValues)
{
    const auto replaced = fieldChange(Field::Genre, Suggested, {}, {u"Rock"_s}, ExistingTags::Replace, 1);
    EXPECT_TRUE(replaced.writes);
    EXPECT_EQ(replaced.value, QStringList{u"Deep House"_s});

    const auto same
        = fieldChange(Field::Genre, Suggested, {}, {u"House"_s, u"Deep House"_s}, ExistingTags::Replace, 2);
    EXPECT_FALSE(same.writes) << "the order does not matter";
    EXPECT_EQ(same.shown, (QStringList{u"Deep House"_s, u"House"_s}));

    EXPECT_FALSE(fieldChange(Field::Genre, {}, {}, {u"Rock"_s}, ExistingTags::Replace, 2).writes)
        << "nothing found never erases a tag";
}

TEST(FieldChange, AddCountsExistingValues)
{
    const auto add = [](const QStringList& stored, int limit) {
        return fieldChange(Field::Genre, Suggested, {}, stored, ExistingTags::Add, limit);
    };
    EXPECT_EQ(add({}, 2).value, (QStringList{u"Deep House"_s, u"House"_s}));

    const auto one = add({u"My Favourites"_s}, 2);
    EXPECT_TRUE(one.writes);
    EXPECT_EQ(one.shown, QStringList{u"Deep House"_s});
    EXPECT_EQ(one.value, (QStringList{u"My Favourites"_s, u"Deep House"_s})) << "unknown genres stay";
    EXPECT_FALSE(add(one.value, 2).writes) << "adding twice changes nothing";

    const auto many = add({u"A"_s, u"B"_s, u"C"_s}, 2);
    EXPECT_FALSE(many.writes);
    EXPECT_EQ(many.value.size(), 3) << "existing values are never removed";
}

TEST(FieldChange, AddSkipsDuplicates)
{
    const auto genre = fieldChange(Field::Genre, clear({u"Drum and Bass"_s, u"Jungle"_s}), {}, {u"drum & bass"_s},
                                   ExistingTags::Add, 2);
    EXPECT_EQ(genre.shown, QStringList{u"Jungle"_s});
    const auto style
        = fieldChange(Field::Style, clear({u"Synth-pop"_s, u"House"_s}), {}, {u"synth pop"_s}, ExistingTags::Add, 4);
    EXPECT_EQ(style.shown, QStringList{u"House"_s});
}

TEST(FieldChange, EditsWinOverTheChoice)
{
    const QStringList edit{u"Trance"_s};
    const auto filled = fieldChange(Field::Genre, Suggested, edit, {u"Rock"_s}, ExistingTags::FillIn, 2);
    EXPECT_TRUE(filled.writes);
    EXPECT_EQ(filled.value, edit);

    const QStringList more{u"Trance"_s, u"rock"_s, u"House"_s, u"Techno"_s};
    const auto added = fieldChange(Field::Genre, Suggested, more, {u"Rock"_s}, ExistingTags::Add, 2);
    EXPECT_EQ(added.shown, (QStringList{u"Trance"_s, u"House"_s, u"Techno"_s})) << "edits may exceed the limit";
    EXPECT_EQ(added.value.first(), u"Rock"_s) << "stored values stay";
}

TEST(FieldChange, ClearingNeverRemovesATag)
{
    for(const auto existing :
        {ExistingTags::FillIn, ExistingTags::SkipWithGenre, ExistingTags::Replace, ExistingTags::Add}) {
        const auto cleared = fieldChange(Field::Mood, clear({u"Happy"_s}), QStringList{}, {u"Dark"_s}, existing, 2);
        EXPECT_FALSE(cleared.writes);
        EXPECT_EQ(cleared.value, QStringList{u"Dark"_s});
    }
}

TEST(FieldChange, UnclearSuggestionsAreNotUsed)
{
    const ScoredNames unclear{{.name = u"Happy"_s, .score = 0.3F, .clear = false}};
    EXPECT_FALSE(fieldChange(Field::Mood, unclear, {}, {}, ExistingTags::FillIn, 2).writes);
}

TEST(FieldChange, MoodsDoNotContradictEachOther)
{
    const auto moods = [](const QStringList& ranked, const QStringList& stored, ExistingTags existing) {
        return fieldChange(Field::Mood, clear(ranked), {}, stored, existing, 2).shown;
    };
    EXPECT_EQ(moods({u"Happy"_s, u"Sad"_s, u"Party"_s}, {}, ExistingTags::FillIn),
              (QStringList{u"Happy"_s, u"Party"_s}));
    EXPECT_EQ(moods({u"Aggressive"_s, u"Relaxed"_s}, {}, ExistingTags::Replace), QStringList{u"Aggressive"_s});
    EXPECT_TRUE(moods({u"Sad"_s}, {u"happy"_s}, ExistingTags::Add).isEmpty());
    EXPECT_TRUE(moods({u"Sad"_s}, {u"Melancholic"_s}, ExistingTags::Add).isEmpty());
    EXPECT_EQ(moods({u"Sad"_s}, {u"My mood"_s}, ExistingTags::Add), QStringList{u"Sad"_s});
}

TEST(NeedsNoAnalysis, DependsOnTheMissingFields)
{
    const auto every = [](ExistingTags existing) { return PerField<ExistingTags>{existing, existing, existing}; };
    const PerField<bool> all{true, true, true};
    const PerField<QStringList> none;
    const PerField<QStringList> genreOnly{{u"House"_s}, {}, {}};
    const PerField<QStringList> full{{u"House"_s}, {u"House"_s}, {u"Happy"_s}};

    EXPECT_FALSE(needsNoAnalysis(none, all, every(ExistingTags::FillIn)));
    EXPECT_FALSE(needsNoAnalysis(genreOnly, all, every(ExistingTags::FillIn)));
    EXPECT_TRUE(needsNoAnalysis(full, all, every(ExistingTags::FillIn)));
    EXPECT_TRUE(needsNoAnalysis(genreOnly, {true, false, false}, every(ExistingTags::FillIn))) << "others are switched off";

    EXPECT_TRUE(needsNoAnalysis(genreOnly, all, every(ExistingTags::SkipWithGenre)));
    EXPECT_FALSE(needsNoAnalysis(none, all, every(ExistingTags::SkipWithGenre)));
    EXPECT_FALSE(needsNoAnalysis(genreOnly, {false, true, true}, every(ExistingTags::SkipWithGenre)))
        << "without genre it acts as FillIn";

    EXPECT_FALSE(needsNoAnalysis(full, all, every(ExistingTags::Replace)));
    EXPECT_FALSE(needsNoAnalysis(full, all, every(ExistingTags::Add)));

    const PerField<ExistingTags> replacesStyle{ExistingTags::SkipWithGenre, ExistingTags::Replace,
                                               ExistingTags::SkipWithGenre};
    EXPECT_FALSE(needsNoAnalysis(full, all, replacesStyle)) << "one of the tags is enough";
    EXPECT_TRUE(needsNoAnalysis(full, {true, false, true}, replacesStyle));
}

TEST(Values, AreSplitAndJoined)
{
    EXPECT_EQ(splitValues(u" Deep House;; Techno ; techno;"_s), (QStringList{u"Deep House"_s, u"Techno"_s}));
    EXPECT_TRUE(splitValues(u" ; "_s).isEmpty());
    EXPECT_EQ(joinValues({u"Deep House"_s, u"Techno"_s}), u"Deep House; Techno"_s);
}

TEST(Moods, AreRankedByTheirOwnMinimum)
{
    // Happy 0.7 is just above its minimum, Party 0.6 far above.
    const std::array scores{0.7F, 0.1F, 0.1F, 0.1F, 0.6F};
    const std::array minimums{0.65F, 0.5F, 0.5F, 0.5F, 0.2F};
    const auto ranked = rankMoods(scores, minimums);
    ASSERT_EQ(ranked.size(), 5);
    EXPECT_EQ(ranked.at(0).name, u"Party"_s);
    EXPECT_EQ(ranked.at(1).name, u"Happy"_s);
    EXPECT_TRUE(ranked.at(1).clear);
    EXPECT_FALSE(ranked.at(2).clear);
}

// From the metadata files next to the models on Essentia's server: the order of the two answers differs.
TEST(Moods, UseTheRightAnswerOfEachModel)
{
    const std::array<std::pair<const char*, size_t>, 5> expected{
        {{"Happy", 0}, {"Sad", 1}, {"Aggressive", 0}, {"Relaxed", 1}, {"Party", 1}}};
    for(size_t i{0}; i < BasicMoods.size(); ++i) {
        EXPECT_STREQ(BasicMoods.at(i).name, expected.at(i).first);
        EXPECT_EQ(BasicMoods.at(i).positiveOutput, expected.at(i).second) << expected.at(i).first;
        EXPECT_TRUE(QString::fromLatin1(BasicMoods.at(i).file)
                        .contains(QString::fromLatin1(expected.at(i).first).toLower()));
        EXPECT_LT(BasicMoods.at(i).minimum, 1.0F);
    }
}

TEST(Moods, OppositesAndNearDuplicatesExcludeEachOther)
{
    EXPECT_TRUE(moodsExclude(u"happy"_s, u"SAD"_s));
    EXPECT_TRUE(moodsExclude(u"Relaxed"_s, u"Aggressive"_s));
    EXPECT_TRUE(moodsExclude(u"Relaxed"_s, u"Calm"_s));
    EXPECT_TRUE(moodsExclude(u"Party"_s, u"party"_s));
    EXPECT_FALSE(moodsExclude(u"Happy"_s, u"Party"_s));
    EXPECT_FALSE(moodsExclude(u"Aggressive"_s, u"Party"_s));
}

} // namespace
} // namespace Fooyin::GenreTagger
