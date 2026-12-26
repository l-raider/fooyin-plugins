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

// The MusicBrainz names, the mapping from the Discogs styles, and the ranking.

#include "genre/genres.h"
#include "genre/genretable.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QSet>

#include <cmath>
#include <map>
#include <optional>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {
namespace {

QStringList linesOf(const char* path)
{
    QFile file{QString::fromUtf8(path)};
    EXPECT_TRUE(file.open(QIODevice::ReadOnly)) << path;
    return QString::fromUtf8(file.readAll()).split(u'\n', Qt::SkipEmptyParts);
}

//! Scores of Discogs-EffNet that are 0 except for the named "Parent---Style" labels.
std::vector<float> scoresFor(const std::map<QString, float>& byLabel)
{
    static const QStringList labels = linesOf(GENRETAGGER_TEST_SOURCE_DIR "/../tools/genretable/effnet-labels.txt");
    std::vector<float> scores(EffnetStyleCount);
    for(const auto& [label, score] : byLabel) {
        const auto index = labels.indexOf(label);
        EXPECT_GE(index, 0) << label.toStdString();
        scores[static_cast<size_t>(index)] = score;
    }
    return scores;
}

QStringList clearNames(const ScoredNames& ranked)
{
    QStringList names;
    for(const auto& entry : ranked) {
        if(entry.clear) {
            names.append(entry.name);
        }
    }
    return names;
}

QStringList genresFor(const std::map<QString, float>& byLabel)
{
    return clearNames(rankGenres(scoresFor(byLabel), 0.1F));
}

// A later MusicBrainz plugin can lowercase the names to get the exact ones back.
TEST(GenreTable, HoldsAllMusicBrainzNames)
{
    QStringList lowercase;
    for(const QString& name : genreNames()) {
        lowercase.append(name.toLower());
    }
    EXPECT_EQ(lowercase, linesOf(GENRETAGGER_TEST_SOURCE_DIR "/data/musicbrainz-genres-2026-12-26.txt"));
}

TEST(GenreTable, CoversEveryStyle)
{
    const QStringList effnet = linesOf(GENRETAGGER_TEST_SOURCE_DIR "/../tools/genretable/effnet-labels.txt");
    ASSERT_EQ(effnet.size(), static_cast<qsizetype>(EffnetStyleCount));
    const QSet<QString> names{genreNames().cbegin(), genreNames().cend()};

    QStringList styles(effnet.size());
    int withoutGenre{0};
    for(const StyleRow& row : styleTable()) {
        if(row.effnetOutput >= 0) {
            styles[row.effnetOutput] = QString::fromUtf8(row.style);
        }
        withoutGenre += *row.genre == '\0' ? 1 : 0;
        for(const char* genre : {row.genre, row.houseGenre, row.technoGenre, row.broadGenre}) {
            EXPECT_TRUE(*genre == '\0' || names.contains(QString::fromUtf8(genre))) << genre;
        }
    }
    EXPECT_EQ(styleTable().size(), 519);
    EXPECT_EQ(withoutGenre, 17);
    for(qsizetype i{0}; i < effnet.size(); ++i) {
        EXPECT_EQ(effnet.at(i).section(u"---"_s, 1), styles.at(i));
    }
}

TEST(Genres, AreWrittenWithTheUsualCapitals)
{
    for(const QString& name : {u"Deep House"_s, u"UK Garage"_s, u"EDM"_s, u"R&B"_s, u"K-Pop"_s, u"Drum and Bass"_s,
                               u"Hi-NRG"_s, u"Rock and Roll"_s, u"Black 'n' Roll"_s, u"2 Tone"_s, u"Yé-Yé"_s}) {
        EXPECT_TRUE(genreNames().contains(name)) << name.toStdString();
        EXPECT_EQ(canonicalGenre(name.toUpper()), name) << name.toStdString();
    }
}

TEST(Genres, TypedNamesAreRecognised)
{
    EXPECT_EQ(canonicalGenre(u" deep  house "_s), u"Deep House"_s);
    EXPECT_EQ(canonicalGenre(u"drum & bass"_s), u"Drum and Bass"_s);
    EXPECT_EQ(canonicalGenre(u"RnB"_s), u"R&B"_s);
    EXPECT_EQ(canonicalGenre(u"psy-trance"_s), u"Psytrance"_s);
    EXPECT_EQ(canonicalGenre(u"hypertechno"_s), u"Hypertechno"_s) << "not Hyper Techno, another genre";
    EXPECT_EQ(canonicalGenre(u"hyper techno"_s), u"Hyper Techno"_s);
    EXPECT_TRUE(canonicalGenre(u"My Favourites"_s).isEmpty());
    EXPECT_TRUE(canonicalGenre({}).isEmpty());
}

TEST(Genres, DuplicatesAreFoundInOtherSpellings)
{
    for(const QString& stored : {u"drum & bass"_s, u"Drum n Bass"_s, u"Drum'n'Bass"_s, u"DRUM AND BASS"_s}) {
        EXPECT_TRUE(isSameGenre(u"Drum and Bass"_s, stored)) << stored.toStdString();
    }
    EXPECT_TRUE(isSameGenre(u"Progressive Rock"_s, u"Prog Rock"_s));
    EXPECT_TRUE(isSameGenre(u"R&B"_s, u"Rhythm & Blues"_s));
    EXPECT_TRUE(isSameGenre(u"Hardcore Techno"_s, u"Hardcore"_s));
    EXPECT_TRUE(isSameGenre(u"Hardcore Punk"_s, u"Hardcore"_s));
    EXPECT_TRUE(isSameGenre(u"Acid House"_s, u"Acid"_s));
    EXPECT_FALSE(isSameGenre(u"House"_s, u"Deep House"_s));
    EXPECT_FALSE(isSameGenre(u"House"_s, {}));
}

TEST(Ranking, MapsStylesToGenres)
{
    EXPECT_EQ(genresFor({{u"Electronic---Drum n Bass"_s, 0.5F}, {u"Electronic---Jungle"_s, 0.3F}}),
              (QStringList{u"Drum and Bass"_s, u"Jungle"_s}));
    EXPECT_EQ(genresFor({{u"Electronic---Hardcore"_s, 0.5F}}), QStringList{u"Hardcore Techno"_s});
    EXPECT_EQ(genresFor({{u"Rock---Hardcore"_s, 0.5F}}), QStringList{u"Hardcore Punk"_s});
}

TEST(Ranking, SkipsWhatIsNoGenre)
{
    EXPECT_EQ(genresFor({{u"Stage & Screen---Soundtrack"_s, 0.6F}, {u"Electronic---Ambient"_s, 0.2F}}),
              QStringList{u"Ambient"_s});
    EXPECT_TRUE(genresFor({{u"Stage & Screen---Soundtrack"_s, 0.6F}, {u"Electronic---Ambient"_s, 0.05F}}).isEmpty());
}

TEST(Ranking, KeepsTheHigherScoreOfDuplicates)
{
    const auto scores = scoresFor({{u"Electronic---Electro"_s, 0.2F}, {u"Hip Hop---Electro"_s, 0.4F}});
    for(const auto& ranked : {rankGenres(scores, 0.1F), rankStyles(scores, 0.1F)}) {
        EXPECT_EQ(clearNames(ranked), QStringList{u"Electro"_s});
        EXPECT_FLOAT_EQ(ranked.first().score, 0.4F);
    }
}

TEST(Ranking, HouseAndTechnoDecideAmbiguousStyles)
{
    const auto acid = [](float house, float techno) {
        return genresFor({{u"Electronic---Acid"_s, 0.9F},
                          {u"Electronic---Deep House"_s, house},
                          {u"Electronic---Dub Techno"_s, techno}})
            .first();
    };
    EXPECT_EQ(acid(0.4F, 0.2F), u"Acid House"_s);
    EXPECT_EQ(acid(0.2F, 0.4F), u"Acid Techno"_s);
    EXPECT_EQ(acid(0.4F, 0.38F), u"Electronic"_s) << "too close";
    EXPECT_EQ(acid(0.05F, 0.01F), u"Electronic"_s) << "both below the minimum";
}

TEST(Ranking, BroaderGenresNameTheKindOfMusic)
{
    const auto broad = [](const std::map<QString, float>& byLabel) {
        return clearNames(rankGenres(scoresFor(byLabel), 0.1F, true));
    };
    EXPECT_EQ(broad({{u"Electronic---Deep House"_s, 0.6F},
                     {u"Electronic---Tech House"_s, 0.5F},
                     {u"Rock---Black Metal"_s, 0.3F},
                     {u"Rock---Prog Rock"_s, 0.2F}}),
              (QStringList{u"House"_s, u"Metal"_s, u"Rock"_s}));
    EXPECT_EQ(broad({{u"Stage & Screen---Soundtrack"_s, 0.6F}, {u"Jazz---Hard Bop"_s, 0.2F}}), QStringList{u"Jazz"_s});
    EXPECT_EQ(broad({{u"Electronic---Acid"_s, 0.6F}}), QStringList{u"Electronic"_s});
    EXPECT_EQ(broad({{u"Electronic---Acid"_s, 0.6F}, {u"Electronic---Deep House"_s, 0.2F}}), QStringList{u"House"_s});
}

//! Scores of the MTG-Jamendo genre model: all as usual, but @p tag of jamendoTagTable() much higher.
std::vector<float> tagsWith(std::optional<size_t> tag)
{
    std::vector<float> tags(JamendoTagCount, 0.01F);
    const auto table = jamendoTagTable();
    for(size_t i{0}; i < table.size(); ++i) {
        const float logit                          = table[i].usualScore + (tag == i ? 4.0F : 0.0F);
        tags.at(static_cast<size_t>(table[i].output)) = 1.0F / (1.0F + std::exp(-logit));
    }
    return tags;
}

TEST(JamendoTags, FavourTheKindOfMusicTheyHear)
{
    constexpr size_t Metal = 11; // in tools/genretable/jamendo.tsv
    const auto styles      = scoresFor({{u"Rock---Indie Rock"_s, 0.3F}, {u"Rock---Heavy Metal"_s, 0.2F}});

    const auto usual = rankStyles(withJamendoTags(styles, tagsWith({})), 0.1F);
    EXPECT_EQ(clearNames(usual), (QStringList{u"Indie Rock"_s, u"Heavy Metal"_s}));
    EXPECT_NEAR(usual.at(0).score, 0.3F, 1e-4F);
    EXPECT_NEAR(usual.at(1).score, 0.2F, 1e-4F);

    const auto metal = rankStyles(withJamendoTags(styles, tagsWith(Metal)), 0.1F);
    EXPECT_EQ(metal.at(0).name, u"Heavy Metal"_s);
    EXPECT_NEAR(metal.at(0).score, 0.3F, 1e-4F) << "the best score stays the same";
    EXPECT_LT(metal.at(1).score, 0.1F);

    EXPECT_EQ(withJamendoTags(styles, {}), styles) << "without the model";
}

TEST(Ranking, StylesKeepTheirDiscogsNames)
{
    const auto ranked = rankStyles(scoresFor({{u"Rock---Prog Rock"_s, 0.5F},
                                              {u"Stage & Screen---Soundtrack"_s, 0.4F},
                                              {u"Rock---Art Rock"_s, 0.05F}}),
                                   0.1F);
    EXPECT_EQ(clearNames(ranked), (QStringList{u"Prog Rock"_s, u"Soundtrack"_s}));
    EXPECT_EQ(ranked.at(2).name, u"Art Rock"_s) << "still offered";
}

} // namespace
} // namespace Fooyin::GenreTagger
