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

#include "genretaggerresultsmodel.h"

#include "genre/genres.h"
#include "tags/genretags.h"
#include "tags/genretagwriter.h"

#include <QFont>
#include <QSet>

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

namespace {

struct FieldColumn
{
    Field field;
    bool stored;
};

//! The field a column belongs to; the columns after File come in pairs.
std::optional<FieldColumn> fieldColumn(int column)
{
    constexpr int First = std::to_underlying(GenreTaggerResultsModel::Column::Genre);
    if(column < First || column >= std::to_underlying(GenreTaggerResultsModel::Column::Count)) {
        return {};
    }
    return FieldColumn{.field = AllFields.at((column - First) / 2), .stored = (column - First) % 2 == 1};
}

QString stateDescription(const GenreResult& result)
{
    switch(stateOf(result)) {
        case TagState::New:
            return GenreTaggerResultsModel::tr("Saving fills in a missing tag.");
        case TagState::Unchanged:
            return GenreTaggerResultsModel::tr("Saving would change nothing.");
        case TagState::Changed:
            return GenreTaggerResultsModel::tr("Saving changes a tag that has a value.");
        case TagState::Unsure:
            return GenreTaggerResultsModel::tr("No result is clear enough. Right-click to pick one of the suggestions, or "
                                               "lower the minimum score in the settings.");
        case TagState::NotSaved:
            return result.saveError;
        case TagState::Skipped:
            return GenreTaggerResultsModel::tr("Not analysed: there is nothing to fill in.");
        case TagState::Error:
            return result.errorString;
        case TagState::Count:
            break;
    }
    std::unreachable();
}

QString stateTooltip(const GenreResult& result)
{
    QStringList lines{stateDescription(result)};
    if(!result.saveNote.isEmpty()) {
        lines.append(result.saveNote);
    }
    if(!result.writable && result.status == GenreResult::Status::Analysed) {
        lines.append(GenreTaggerResultsModel::tr("Read-only: nothing can be saved to this track."));
    }
    return lines.join(u'\n');
}

QString valueTooltip(const GenreResult& result, Field field)
{
    if(result.status != GenreResult::Status::Analysed) {
        return stateTooltip(result);
    }
    if(!result.usable[field]) {
        return canStore(result.track, field) ? QString{}
                                             : GenreTaggerResultsModel::tr("This file type cannot store a style.");
    }
    QStringList lines;
    if(result.existingTags[field] == ExistingTags::Add) {
        lines.append(GenreTaggerResultsModel::tr("After saving: %1").arg(joinValues(result.changes[field].value)));
    }
    if(!result.suggestions[field].isEmpty()) {
        lines.append(GenreTaggerResultsModel::tr("Best suggestions, with the score of the model (not a probability):"));
        for(const ScoredName& suggestion : result.suggestions[field].first(
                std::min<qsizetype>(SuggestionsShown, result.suggestions[field].size()))) {
            lines.append(suggestionText(suggestion));
        }
    }
    return lines.join(u'\n');
}

QString storedTooltip(const GenreResult& result, Field field)
{
    QStringList lines{joinValues(result.stored[field])};
    if(result.saved[field]) {
        lines.append(GenreTaggerResultsModel::tr("Saved in this session. If the track is playing, "
                                                 "fooyin writes the file once it no longer uses it."));
    }
    return lines.join(u'\n');
}

} // namespace

QString suggestionText(const ScoredName& suggestion)
{
    return u"%1 (%2)"_s.arg(suggestion.name, QString::number(suggestion.score, 'f', 2));
}

TagState stateOf(const GenreResult& result)
{
    switch(result.status) {
        case GenreResult::Status::Error:
            return TagState::Error;
        case GenreResult::Status::Skipped:
            return TagState::Skipped;
        case GenreResult::Status::Analysed:
            break;
    }
    if(!result.saveError.isEmpty()) {
        return TagState::NotSaved;
    }
    bool writes{false};
    bool hasResult{false};
    for(const Field field : AllFields) {
        if(result.changes[field].writes) {
            if(!result.stored[field].isEmpty()) {
                return TagState::Changed;
            }
            writes = true;
        }
        hasResult |= result.edits[field].has_value()
                  || std::ranges::any_of(result.suggestions[field], &ScoredName::clear);
    }
    return writes ? TagState::New : hasResult ? TagState::Unchanged : TagState::Unsure;
}

QString stateText(TagState state)
{
    switch(state) {
        case TagState::New:
            return GenreTaggerResultsModel::tr("New");
        case TagState::Unchanged:
            return GenreTaggerResultsModel::tr("Unchanged");
        case TagState::Changed:
            return GenreTaggerResultsModel::tr("Changed");
        case TagState::Unsure:
            return GenreTaggerResultsModel::tr("Unsure");
        case TagState::NotSaved:
            return GenreTaggerResultsModel::tr("Not saved");
        case TagState::Skipped:
            return GenreTaggerResultsModel::tr("Skipped");
        case TagState::Error:
            return GenreTaggerResultsModel::tr("Error");
        case TagState::Count:
            break;
    }
    std::unreachable();
}

Severity severityOf(const GenreResult& result)
{
    switch(stateOf(result)) {
        case TagState::New:
        case TagState::Unchanged:
            return Severity::Good;
        case TagState::Changed:
            return Severity::Warning;
        case TagState::NotSaved:
        case TagState::Error:
            return Severity::Critical;
        case TagState::Unsure:
        case TagState::Skipped:
            return Severity::Neutral;
        case TagState::Count:
            break;
    }
    std::unreachable();
}

void updateChanges(GenreResult& result)
{
    for(const Field field : AllFields) {
        FieldChange change = changeOf(result, field, result.stored[field]);
        // Keep showing what was just saved. "Fill in" would show nothing for a field that has a value now.
        if(change.shown.isEmpty() && result.saved[field] && !result.edits[field]
           && result.existingTags[field] != ExistingTags::Add) {
            change.shown = result.stored[field];
        }
        result.changes[field] = std::move(change);
    }
}

int GenreTaggerResultsModel::valueColumn(Field field)
{
    return std::to_underlying(Column::Genre) + 2 * std::to_underlying(field);
}

int GenreTaggerResultsModel::storedColumn(Field field)
{
    return valueColumn(field) + 1;
}

GenreTaggerResultsModel::GenreTaggerResultsModel(QList<GenreResult> results, QObject* parent)
    : QAbstractTableModel{parent}
{
    setResults(std::move(results));
}

QVariant GenreTaggerResultsModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if(orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch(static_cast<Column>(section)) {
        case Column::Status:
            return tr("Status");
        case Column::File:
            return tr("File");
        case Column::Genre:
            return tr("Genre");
        case Column::StoredGenre:
            return tr("Stored genre");
        case Column::Style:
            return tr("Style");
        case Column::StoredStyle:
            return tr("Stored style");
        case Column::Mood:
            return tr("Mood");
        case Column::StoredMood:
            return tr("Stored mood");
        case Column::Count:
            break;
    }
    return {};
}

QVariant GenreTaggerResultsModel::data(const QModelIndex& index, int role) const
{
    if(!index.isValid() || index.row() >= rowCount()) {
        return {};
    }

    const GenreResult& result = m_results.at(index.row());
    const Severity severity   = severityOf(result);
    if(role == SeverityRole) {
        return static_cast<int>(severity);
    }

    if(const auto column = fieldColumn(index.column())) {
        const QString text
            = joinValues(column->stored ? result.stored[column->field] : result.changes[column->field].shown);
        switch(role) {
            case Qt::DisplayRole:
            case Qt::EditRole:
                return text;
            case Qt::ToolTipRole:
                return column->stored ? storedTooltip(result, column->field) : valueTooltip(result, column->field);
            case Qt::FontRole: {
                if(!column->stored || !result.saved[column->field]) {
                    return {};
                }
                QFont font;
                font.setItalic(true);
                return font;
            }
            case SortRole:
                return text.toLower();
            default:
                return {};
        }
    }

    if(static_cast<Column>(index.column()) == Column::Status) {
        switch(role) {
            case Qt::DisplayRole:
                return stateText(stateOf(result));
            case Qt::DecorationRole:
                return severityIcon(severity);
            case Qt::ToolTipRole:
                return stateTooltip(result);
            case Qt::ForegroundRole:
                if(severity == Severity::Good || severity == Severity::Neutral) {
                    return {};
                }
                return severityColour(severity);
            case Qt::FontRole: {
                QFont font;
                font.setBold(true);
                return font;
            }
            case SortRole:
                return severityRank(severity);
            default:
                return {};
        }
    }

    switch(role) {
        case Qt::DisplayRole:
            return displayFileName(result.track);
        case Qt::ToolTipRole:
            return result.track.prettyFilepath();
        case SortRole:
            return displayFileName(result.track).toLower();
        default:
            return {};
    }
}

Qt::ItemFlags GenreTaggerResultsModel::flags(const QModelIndex& index) const
{
    Qt::ItemFlags flags = QAbstractTableModel::flags(index);
    if(const auto column = fieldColumn(index.column()); column && !column->stored && index.isValid()) {
        const GenreResult& result = m_results.at(index.row());
        if(result.status == GenreResult::Status::Analysed && result.usable[column->field]) {
            flags |= Qt::ItemIsEditable;
        }
    }
    return flags;
}

bool GenreTaggerResultsModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if(role != Qt::EditRole || !flags(index).testFlag(Qt::ItemIsEditable)) {
        return false;
    }
    const Field field  = fieldColumn(index.column())->field;
    QStringList values = splitValues(value.toString());
    if(field == Field::Genre) {
        for(QString& name : values) {
            const QString genre = canonicalGenre(name);
            if(genre.isEmpty()) {
                emit editRejected(tr("MusicBrainz does not list the genre “%1”. Use the style for other names.").arg(name));
                return false;
            }
            name = genre;
        }
        values.removeDuplicates();
    }
    // Opening and closing the editor is no edit.
    if(values != m_results.at(index.row()).changes[field].shown) {
        editField(index.row(), field, values);
    }
    return true;
}

int GenreTaggerResultsModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_results.size());
}

int GenreTaggerResultsModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : std::to_underlying(Column::Count);
}

void GenreTaggerResultsModel::setResults(QList<GenreResult> results)
{
    beginResetModel();
    m_results = std::move(results);
    m_rowsByTrack.clear();
    for(int row{0}; row < rowCount(); ++row) {
        updateChanges(m_results[row]);
        m_rowsByTrack.insert(trackIdentity(m_results.at(row).track), row);
    }
    endResetModel();
}

void GenreTaggerResultsModel::appendResult(GenreResult result)
{
    const int row = rowCount();
    updateChanges(result);
    beginInsertRows({}, row, row);
    m_rowsByTrack.insert(trackIdentity(result.track), row);
    m_results.append(std::move(result));
    endInsertRows();
}

void GenreTaggerResultsModel::editField(int sourceRow, Field field, const QStringList& values)
{
    editRows({sourceRow}, field, values);
}

void GenreTaggerResultsModel::editRows(const QList<int>& sourceRows, Field field, const QStringList& values)
{
    for(const int row : sourceRows) {
        // A copy: the row is updated below.
        const Track track = m_results.at(row).track;
        updateRows(track, [field, &values](GenreResult& result) {
            if(result.status == GenreResult::Status::Analysed && result.usable[field]) {
                result.edits[field] = values;
                result.added[field] = false;
                result.saveError.clear();
            }
        });
    }
    emit edited();
}

void GenreTaggerResultsModel::toggleValue(int sourceRow, Field field, const QString& name)
{
    QStringList values = m_results.at(sourceRow).changes[field].shown;
    if(!values.removeOne(name)) {
        values.append(name);
    }
    editField(sourceRow, field, values);
}

void GenreTaggerResultsModel::setExistingTags(const PerField<ExistingTags>& existing)
{
    if(m_results.isEmpty()) {
        return;
    }
    for(GenreResult& result : m_results) {
        result.existingTags = existing;
        for(const Field field : AllFields) {
            if(result.added[field] && existing[field] == ExistingTags::Replace) {
                result.edits[field].reset();
                result.added[field] = false;
            }
        }
        updateChanges(result);
    }
    emit dataChanged(index(0, 0), index(rowCount() - 1, columnCount() - 1));
}

SavePlan GenreTaggerResultsModel::savePlan() const
{
    SavePlan plan;
    QSet<QString> seen;
    for(int row{0}; row < rowCount(); ++row) {
        const GenreResult& result = m_results.at(row);
        if(std::ranges::none_of(AllFields, [&result](Field field) { return result.changes[field].writes; })) {
            continue;
        }
        const QString identity = trackIdentity(result.track);
        if(seen.contains(identity)) {
            continue;
        }
        seen.insert(identity);
        if(result.writable) {
            plan.rows.append(row);
        }
        else {
            ++plan.readOnly;
        }
    }
    return plan;
}

void GenreTaggerResultsModel::refreshTrack(const Track& track)
{
    updateRows(track, [&track](GenreResult& result) {
        const auto stored = storedTags(track);
        for(const Field field : AllFields) {
            if(stored[field] != result.stored[field]) {
                // What was saved here is no edit any more once it has been replaced elsewhere.
                if(result.saved[field] && result.edits[field] == result.stored[field]) {
                    result.edits[field].reset();
                }
                result.saved[field] = false;
            }
        }
        result.track  = track;
        result.stored = stored;
        result.saveError.clear();
    });
}

void GenreTaggerResultsModel::markSaved(const PreparedWrite& written)
{
    const Track& track = *written.track;
    updateRows(track, [&](GenreResult& result) {
        for(const Field field : AllFields) {
            if(!result.usable[field]) {
                continue;
            }
            const auto& values = written.values[field];
            if(values && result.existingTags[field] != ExistingTags::Add) {
                result.edits[field] = values; // Stays, also when overwriting is switched on later.
            }
            else if(result.changes[field].writes) {
                result.added[field] = values && !result.edits[field];
                result.edits[field] = QStringList{}; // Do not offer more, nor what could not be stored.
            }
            result.saved[field] = result.saved[field] || values.has_value();
        }
        result.track    = track;
        result.stored   = storedTags(track);
        result.saveNote = written.note;
        result.saveError.clear();
    });
}

void GenreTaggerResultsModel::markNotSaved(const Track& track, const QString& error)
{
    updateRows(track, [&error](GenreResult& result) { result.saveError = error; });
}

const QList<GenreResult>& GenreTaggerResultsModel::results() const
{
    return m_results;
}

const GenreResult& GenreTaggerResultsModel::resultAt(int row) const
{
    return m_results.at(row);
}

QString GenreTaggerResultsModel::summary() const
{
    std::array<int, std::to_underlying(TagState::Count)> counts{};
    for(const auto& result : m_results) {
        ++counts.at(std::to_underlying(stateOf(result)));
    }
    QStringList parts{tr("%1 track(s)").arg(m_results.size())};
    const auto add = [&parts, &counts](const QString& text, TagState state) {
        if(const int count = counts.at(std::to_underlying(state)); count > 0) {
            parts.append(text.arg(count));
        }
    };
    add(tr("%1 new"), TagState::New);
    add(tr("%1 unchanged"), TagState::Unchanged);
    add(tr("%1 changed"), TagState::Changed);
    add(tr("%1 unsure"), TagState::Unsure);
    add(tr("%1 not saved"), TagState::NotSaved);
    add(tr("%1 skipped"), TagState::Skipped);
    add(tr("%1 failed"), TagState::Error);
    return parts.join(u" · "_s);
}

void GenreTaggerResultsModel::updateRows(const Track& track, const std::function<void(GenreResult&)>& change)
{
    const QList<int> rows = m_rowsByTrack.values(trackIdentity(track));
    for(const int row : rows) {
        GenreResult& result = m_results[row];
        change(result);
        updateChanges(result);
        emit dataChanged(index(row, 0), index(row, columnCount() - 1));
    }
}

GenreTaggerFilterModel::GenreTaggerFilterModel(QObject* parent)
    : QSortFilterProxyModel{parent}
{
    setSortRole(GenreTaggerResultsModel::SortRole);
    setFilterRole(GenreTaggerResultsModel::SeverityRole);
}

void GenreTaggerFilterModel::setChangedOnly(bool enabled)
{
    if(enabled == m_changedOnly) {
        return;
    }
    beginFilterChange();
    m_changedOnly = enabled;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
}

bool GenreTaggerFilterModel::changedOnly() const
{
    return m_changedOnly;
}

bool GenreTaggerFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    if(!m_changedOnly) {
        return true;
    }
    const auto severity = static_cast<Severity>(
        sourceModel()->index(sourceRow, 0, sourceParent).data(GenreTaggerResultsModel::SeverityRole).toInt());
    return severity == Severity::Warning || severity == Severity::Serious || severity == Severity::Critical;
}

} // namespace Fooyin::GenreTagger

#include "moc_genretaggerresultsmodel.cpp"
