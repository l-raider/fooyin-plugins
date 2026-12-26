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

#include "genres.h"

#include "genretable.h"

#include <QHash>
#include <QSet>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <optional>
#include <vector>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

namespace {

//! How many names a ranking holds; the results window offers the first few.
constexpr qsizetype RankingSize = 20;
//! House and techno count as "close" unless one scores this many times the other.
constexpr float ClearLead = 1.25F;
/*!
 * How much the MTG-Jamendo genre model counts next to Discogs-EffNet. On
 * music it was not trained on, 0.5 to 1 gave the best results.
 */
constexpr float JamendoWeight = 0.75F;

//! The rows of the table in the order of the model's output.
const std::vector<const StyleRow*>& effnetRows()
{
    static const auto rows = [] {
        std::vector<const StyleRow*> result(EffnetStyleCount);
        for(const StyleRow& row : styleTable()) {
            if(row.effnetOutput >= 0) {
                result.at(static_cast<std::size_t>(row.effnetOutput)) = &row;
            }
        }
        return result;
    }();
    return rows;
}

std::vector<std::size_t> byScore(std::span<const float> scores)
{
    std::vector<std::size_t> order(std::min(scores.size(), EffnetStyleCount));
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, std::ranges::greater{}, [&scores](std::size_t i) { return scores[i]; });
    return order;
}

float familyScore(std::span<const float> scores, StyleFamily family)
{
    float best{0.0F};
    for(std::size_t i{0}; i < std::min(scores.size(), EffnetStyleCount); ++i) {
        if(effnetRows()[i]->family == family) {
            best = std::max(best, scores[i]);
        }
    }
    return best;
}

float logit(float score)
{
    constexpr float Smallest = 1e-6F;
    const float inside       = std::clamp(score, Smallest, 1.0F - Smallest);
    return std::log(inside / (1.0F - inside));
}

//! Adds @p name unless it is there already: with a higher score, as names are added in order.
void add(ScoredNames& names, const QString& name, float score, float minimum)
{
    if(name.isEmpty() || names.size() >= RankingSize
       || std::ranges::contains(names, name, [](const ScoredName& other) { return other.name; })) {
        return;
    }
    names.append({.name = name, .score = score, .clear = score >= minimum});
}

} // namespace

const QStringList& genreNames()
{
    static const QStringList names = [] {
        QStringList result;
        for(const char* name : genreNameTable()) {
            result.append(QString::fromUtf8(name));
        }
        return result;
    }();
    return names;
}

QString canonicalGenre(const QString& text)
{
    static const auto [exact, similar] = [] {
        std::pair<QHash<QString, QString>, QHash<QString, QString>> result;
        for(const QString& name : genreNames()) {
            result.first.insert(name.toLower(), name);
            // The first of the few names that differ only in spelling, such as Hyper Techno and Hypertechno.
            if(const QString key = compareKey(name); !result.second.contains(key)) {
                result.second.insert(key, name);
            }
        }
        return result;
    }();
    const auto found = exact.constFind(text.simplified().toLower());
    return found != exact.cend() ? *found : similar.value(compareKey(text));
}

QString compareKey(const QString& name)
{
    QString key;
    QString word;
    const auto endWord = [&key, &word] {
        key += word == "n"_L1 ? u"and"_s : word;
        word.clear();
    };
    const QString decomposed = name.toLower().normalized(QString::NormalizationForm_D);
    for(const QChar c : decomposed) {
        if(c.isMark()) {
            continue;
        }
        if(c.isLetterOrNumber()) {
            word += c;
            continue;
        }
        endWord();
        if(c == u'&') {
            key += "and"_L1;
        }
    }
    endWord();
    return key == "rnb"_L1 ? u"randb"_s : key;
}

bool isSameGenre(const QString& genre, const QString& stored)
{
    // Every genre a Discogs name can become: "Hardcore" is Hardcore Techno or Hardcore Punk.
    static const auto targets = [] {
        QHash<QString, QSet<QString>> result;
        for(const StyleRow& row : styleTable()) {
            for(const char* target : {row.genre, row.houseGenre, row.technoGenre}) {
                if(*target != '\0') {
                    result[compareKey(QString::fromUtf8(row.style))].insert(compareKey(QString::fromUtf8(target)));
                }
            }
        }
        return result;
    }();
    const QString key       = compareKey(genre);
    const QString storedKey = compareKey(stored);
    return key == storedKey || targets.value(storedKey).contains(key);
}

std::vector<float> withJamendoTags(std::span<const float> styles, std::span<const float> tags)
{
    std::vector<float> result(styles.begin(), styles.end());
    const auto table = jamendoTagTable();
    if(styles.size() != EffnetStyleCount || tags.size() != JamendoTagCount) {
        return result;
    }

    // How much more than usual the best of its tags speaks for each style.
    std::vector<std::optional<float>> support(styles.size());
    std::vector<float> known;
    for(std::size_t i{0}; i < styles.size(); ++i) {
        for(std::size_t t{0}; t < table.size(); ++t) {
            if((effnetRows()[i]->jamendoTags >> t & 1U) != 0) {
                const float more = logit(tags[static_cast<std::size_t>(table[t].output)]) - table[t].usualScore;
                support[i]       = std::max(support[i].value_or(more), more);
            }
        }
        if(support[i]) {
            known.push_back(*support[i]);
        }
    }
    // Styles without a tag neither gain nor lose.
    const auto middle = known.begin() + static_cast<std::ptrdiff_t>(known.size() / 2);
    std::ranges::nth_element(known, middle);

    std::ranges::transform(styles, support, result.begin(), [neutral = *middle](float score, const auto& more) {
        return logit(score) + JamendoWeight * more.value_or(neutral);
    });
    const float shift = logit(std::ranges::max(styles)) - std::ranges::max(result);
    std::ranges::transform(result, result.begin(),
                           [shift](float score) { return 1.0F / (1.0F + std::exp(-(score + shift))); });
    return result;
}

ScoredNames rankStyles(std::span<const float> scores, float minimum)
{
    ScoredNames names;
    for(const std::size_t i : byScore(scores)) {
        add(names, QString::fromUtf8(effnetRows()[i]->style), scores[i], minimum);
    }
    return names;
}

ScoredNames rankGenres(std::span<const float> scores, float minimum, bool broader)
{
    const float house  = familyScore(scores, StyleFamily::House);
    const float techno = familyScore(scores, StyleFamily::Techno);

    ScoredNames names;
    for(const std::size_t i : byScore(scores)) {
        const StyleRow& row = *effnetRows()[i];
        const char* genre   = broader ? row.broadGenre : row.genre;
        if(*row.houseGenre != '\0' && house >= minimum && house >= techno * ClearLead) {
            genre = broader ? "House" : row.houseGenre;
        }
        else if(*row.technoGenre != '\0' && techno >= minimum && techno >= house * ClearLead) {
            genre = broader ? "Techno" : row.technoGenre;
        }
        add(names, QString::fromUtf8(genre), scores[i], minimum);
    }
    return names;
}

} // namespace Fooyin::GenreTagger
