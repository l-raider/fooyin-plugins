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

#include "fieldchange.h"

#include "genre/genres.h"
#include "moods.h"

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

namespace {

bool isDuplicate(Field field, const QString& value, const QStringList& others)
{
    return std::ranges::any_of(others, [field, &value](const QString& other) {
        return field == Field::Genre ? isSameGenre(value, other) : compareKey(value) == compareKey(other);
    });
}

//! The first @p count clear suggestions that go with @p existing and with each other.
QStringList pick(Field field, const ScoredNames& suggestions, const QStringList& existing, qsizetype count)
{
    QStringList picked;
    for(const ScoredName& suggestion : suggestions) {
        if(picked.size() >= count) {
            break;
        }
        const QStringList others = existing + picked;
        if(!suggestion.clear || isDuplicate(field, suggestion.name, others)
           || (field == Field::Mood && std::ranges::any_of(others, [&suggestion](const QString& other) {
                   return moodsExclude(suggestion.name, other);
               }))) {
            continue;
        }
        picked.append(suggestion.name);
    }
    return picked;
}

} // namespace

FieldChange fieldChange(Field field, const ScoredNames& suggestions, const std::optional<QStringList>& edit,
                        const QStringList& stored, ExistingTags existing, int limit)
{
    const bool adds = existing == ExistingTags::Add;

    FieldChange change;
    if(edit) {
        for(const QString& value : *edit) {
            if(!adds || !isDuplicate(field, value, stored)) {
                change.shown.append(value);
            }
        }
    }
    else if(adds) {
        change.shown = pick(field, suggestions, stored, std::max<qsizetype>(0, limit - stored.size()));
    }
    else if(existing == ExistingTags::Replace || stored.isEmpty()) {
        change.shown = pick(field, suggestions, {}, limit);
    }

    change.value  = adds ? stored + change.shown : change.shown;
    change.writes = !change.shown.isEmpty() && !sameValues(change.value, stored);
    if(!change.writes) {
        change.value = stored;
    }
    return change;
}

bool needsNoAnalysis(const PerField<QStringList>& stored, const PerField<bool>& wanted,
                     const PerField<ExistingTags>& existing)
{
    if(std::ranges::any_of(AllFields, [&](Field field) {
           return wanted[field] && (existing[field] == ExistingTags::Replace || existing[field] == ExistingTags::Add);
       })) {
        return false;
    }
    if(existing[Field::Genre] == ExistingTags::SkipWithGenre && wanted[Field::Genre] && !stored[Field::Genre].isEmpty()) {
        return true;
    }
    return std::ranges::none_of(AllFields,
                                [&](Field field) { return wanted[field] && stored[field].isEmpty(); });
}

bool sameValues(QStringList a, QStringList b)
{
    a.sort();
    b.sort();
    return a == b;
}

QString joinValues(const QStringList& values)
{
    return values.join(u"; "_s);
}

QStringList splitValues(const QString& text)
{
    QStringList values;
    const QStringList parts = text.split(u';');
    for(const QString& part : parts) {
        const QString value = part.simplified();
        if(!value.isEmpty() && !values.contains(value, Qt::CaseInsensitive)) {
            values.append(value);
        }
    }
    return values;
}

} // namespace Fooyin::GenreTagger
