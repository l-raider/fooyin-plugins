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

#include "keyanalyzerdefs.h"

#include <QFont>
#include <QSet>

#include <array>
#include <utility>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer {

namespace {

//! The key in all notations: "8A · Am · 1m".
QString allNames(MusicalKey key)
{
    return keyText(key, KeyNotation::Camelot) + u" · " + keyText(key, KeyNotation::Traditional) + u" · "
         + keyText(key, KeyNotation::OpenKey);
}

QString stateDescription(const KeyResult& result)
{
    switch(stateOf(result)) {
        case KeyState::New:
            return KeyAnalyzerResultsModel::tr("No key is stored for this track yet.");
        case KeyState::Unchanged:
            return KeyAnalyzerResultsModel::tr("The key matches the stored tag.");
        case KeyState::Notation:
            return KeyAnalyzerResultsModel::tr("The stored tag (%1) is the same key in another notation.")
                .arg(storedKeyText(result.stored));
        case KeyState::Changed:
            if(storedKey(result.stored) == result.key) {
                return KeyAnalyzerResultsModel::tr("The key (%1) is not stored in all key fields of this file.")
                    .arg(result.keyText());
            }
            return KeyAnalyzerResultsModel::tr("The key (%1) differs from the stored tag (%2).")
                .arg(result.keyText(), storedKeyText(result.stored));
        case KeyState::NotSaved:
            return result.saveError;
        case KeyState::Skipped:
            return KeyAnalyzerResultsModel::tr("Not analysed: the track already has a key.");
        case KeyState::Error:
            return result.errorString;
        case KeyState::Count:
            break;
    }
    std::unreachable();
}

QString stateTooltip(const KeyResult& result)
{
    QStringList lines{stateDescription(result)};
    if(result.algorithm && result.key) {
        lines.append(KeyAnalyzerResultsModel::tr("Detected by %1.").arg(algorithmName(*result.algorithm)));
    }
    if(!result.writable && result.key) {
        lines.append(KeyAnalyzerResultsModel::tr("Read-only: the key cannot be saved to this track."));
    }
    return lines.join(u'\n');
}

QString storedTooltip(const KeyResult& result)
{
    QStringList lines;
    for(const auto& [field, values] :
        {std::pair{InitialKeyField, result.stored.initialKey}, std::pair{KeyField, result.stored.key}}) {
        if(!values.isEmpty()) {
            lines.append(QLatin1String{field} + u": " + values.join(u"; "_s));
        }
    }
    if(result.savedTag) {
        lines.append(KeyAnalyzerResultsModel::tr("Saved in this session. If the track is playing, "
                                                 "fooyin writes the file once it no longer uses it."));
    }
    return lines.join(u'\n');
}

//! Position on the wheel; no key sorts below every key and text that is no key between them.
int keySortKey(const std::optional<MusicalKey>& key, bool hasText)
{
    if(key) {
        return key->wheelOrder();
    }
    return hasText ? -1 : -2;
}

} // namespace

KeyState stateOf(const KeyResult& result)
{
    switch(result.status) {
        case KeyResult::Status::Error:
            return KeyState::Error;
        case KeyResult::Status::Skipped:
            return KeyState::Skipped;
        case KeyResult::Status::Analysed:
            break;
    }
    if(!result.saveError.isEmpty()) {
        return KeyState::NotSaved;
    }
    switch(result.change) {
        case KeyChange::Add:
            return KeyState::New;
        case KeyChange::None:
            return KeyState::Unchanged;
        case KeyChange::Notation:
            return KeyState::Notation;
        case KeyChange::Replace:
            return KeyState::Changed;
    }
    std::unreachable();
}

QString stateText(KeyState state)
{
    switch(state) {
        case KeyState::New:
            return KeyAnalyzerResultsModel::tr("New");
        case KeyState::Unchanged:
            return KeyAnalyzerResultsModel::tr("Unchanged");
        case KeyState::Notation:
            return KeyAnalyzerResultsModel::tr("Same key, other notation");
        case KeyState::Changed:
            return KeyAnalyzerResultsModel::tr("Changed");
        case KeyState::NotSaved:
            return KeyAnalyzerResultsModel::tr("Not saved");
        case KeyState::Skipped:
            return KeyAnalyzerResultsModel::tr("Skipped");
        case KeyState::Error:
            return KeyAnalyzerResultsModel::tr("Error");
        case KeyState::Count:
            break;
    }
    std::unreachable();
}

Severity severityOf(const KeyResult& result)
{
    switch(stateOf(result)) {
        case KeyState::New:
        case KeyState::Unchanged:
        case KeyState::Notation:
            return Severity::Good;
        case KeyState::Changed:
            return Severity::Warning;
        case KeyState::NotSaved:
        case KeyState::Error:
            return Severity::Critical;
        case KeyState::Skipped:
            return Severity::Neutral;
        case KeyState::Count:
            break;
    }
    std::unreachable();
}

void updateChange(KeyResult& result)
{
    if(result.key) {
        result.change = keyChange(result.stored, result.withKeyField, *result.key, result.keyText());
    }
}

KeyAnalyzerResultsModel::KeyAnalyzerResultsModel(QList<KeyResult> results, QObject* parent)
    : QAbstractTableModel{parent}
{
    setResults(std::move(results));
}

QVariant KeyAnalyzerResultsModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if(orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch(static_cast<Column>(section)) {
        case Column::Status:
            return tr("Status");
        case Column::File:
            return tr("File");
        case Column::Key:
            return tr("Key");
        case Column::StoredKey:
            return tr("Stored key");
        case Column::Count:
            break;
    }
    return {};
}

QVariant KeyAnalyzerResultsModel::data(const QModelIndex& index, int role) const
{
    if(!index.isValid() || index.row() >= rowCount()) {
        return {};
    }

    const KeyResult& result = m_results.at(index.row());
    const Severity severity = severityOf(result);
    if(role == SeverityRole) {
        return static_cast<int>(severity);
    }

    switch(static_cast<Column>(index.column())) {
        case Column::Status:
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
        case Column::File:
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
        case Column::Key:
            switch(role) {
                case Qt::DisplayRole:
                    return result.keyText();
                case Qt::ToolTipRole:
                    return result.key ? allNames(*result.key) : stateTooltip(result);
                case SortRole:
                    return keySortKey(result.key, false);
                default:
                    return {};
            }
        case Column::StoredKey:
            switch(role) {
                case Qt::DisplayRole:
                    return storedKeyText(result.stored);
                case Qt::ToolTipRole:
                    return storedTooltip(result);
                case Qt::FontRole: {
                    if(!result.savedTag) {
                        return {};
                    }
                    QFont font;
                    font.setItalic(true);
                    return font;
                }
                case SortRole:
                    return keySortKey(storedKey(result.stored), !result.stored.isEmpty());
                default:
                    return {};
            }
        case Column::Count:
            break;
    }
    return {};
}

int KeyAnalyzerResultsModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_results.size());
}

int KeyAnalyzerResultsModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : std::to_underlying(Column::Count);
}

void KeyAnalyzerResultsModel::setResults(QList<KeyResult> results)
{
    beginResetModel();
    m_results = std::move(results);
    m_rowsByTrack.clear();
    for(int row{0}; row < rowCount(); ++row) {
        updateChange(m_results[row]);
        m_rowsByTrack.insert(trackIdentity(m_results.at(row).track), row);
    }
    endResetModel();
}

void KeyAnalyzerResultsModel::appendResult(KeyResult result)
{
    const int row = rowCount();
    updateChange(result);
    beginInsertRows({}, row, row);
    m_rowsByTrack.insert(trackIdentity(result.track), row);
    m_results.append(std::move(result));
    endInsertRows();
}

void KeyAnalyzerResultsModel::editKeys(const QList<int>& sourceRows, const std::function<MusicalKey(MusicalKey)>& edit)
{
    // A file can be listed twice but holds one key, so all its rows change together, and only once.
    QSet<QString> edited;
    for(const int row : sourceRows) {
        if(row < 0 || row >= rowCount() || !m_results.at(row).key) {
            continue;
        }
        const Track track = m_results.at(row).track;
        const QString identity = trackIdentity(track);
        if(edited.contains(identity)) {
            continue;
        }
        edited.insert(identity);
        const MusicalKey key = edit(*m_results.at(row).key);
        updateRows(track, [key](KeyResult& result) {
            if(result.key) {
                result.key = key;
                result.saveError.clear();
            }
        });
    }
}

SavePlan KeyAnalyzerResultsModel::savePlan(bool includeConversions) const
{
    SavePlan plan;
    QSet<QString> seen;
    for(int row{0}; row < rowCount(); ++row) {
        const KeyResult& result = m_results.at(row);
        if(!result.key || result.change == KeyChange::None
           || (result.change == KeyChange::Notation && !includeConversions)) {
            continue;
        }
        const QString identity = trackIdentity(result.track);
        if(seen.contains(identity)) {
            continue;
        }
        seen.insert(identity);
        if(!result.writable) {
            ++plan.readOnly;
            continue;
        }
        plan.rows.append(row);
        if(result.change == KeyChange::Notation) {
            ++plan.conversions;
        }
    }
    return plan;
}

void KeyAnalyzerResultsModel::refreshTrack(const Track& track)
{
    updateRows(track, [&track](KeyResult& result) {
        const KeyTags stored = keyTagsOf(track);
        if(stored != result.stored) {
            result.savedTag = false;
        }
        result.track  = track;
        result.stored = stored;
        result.saveError.clear();
    });
}

void KeyAnalyzerResultsModel::markSaved(const Track& track)
{
    updateRows(track, [&track](KeyResult& result) {
        result.track    = track;
        result.stored   = keyTagsOf(track);
        result.savedTag = true;
        result.saveError.clear();
    });
}

void KeyAnalyzerResultsModel::markNotSaved(const Track& track, const QString& error)
{
    updateRows(track, [&error](KeyResult& result) { result.saveError = error; });
}

const QList<KeyResult>& KeyAnalyzerResultsModel::results() const
{
    return m_results;
}

const KeyResult& KeyAnalyzerResultsModel::resultAt(int row) const
{
    return m_results.at(row);
}

QString KeyAnalyzerResultsModel::summary() const
{
    std::array<int, std::to_underlying(KeyState::Count)> counts{};
    for(const auto& result : m_results) {
        ++counts[std::to_underlying(stateOf(result))];
    }
    const auto count = [&counts](KeyState state) { return counts[std::to_underlying(state)]; };

    QStringList parts{tr("%1 track(s)").arg(m_results.size())};
    const auto add = [&parts](const QString& text, int number) {
        if(number > 0) {
            parts.append(text.arg(number));
        }
    };
    add(tr("%1 OK"), count(KeyState::New) + count(KeyState::Unchanged));
    add(tr("%1 in other notation"), count(KeyState::Notation));
    add(tr("%1 changed"), count(KeyState::Changed));
    add(tr("%1 not saved"), count(KeyState::NotSaved));
    add(tr("%1 skipped"), count(KeyState::Skipped));
    add(tr("%1 failed"), count(KeyState::Error));
    return parts.join(u" · "_s);
}

void KeyAnalyzerResultsModel::updateRows(const Track& track, const std::function<void(KeyResult&)>& change)
{
    const QList<int> rows = m_rowsByTrack.values(trackIdentity(track));
    for(const int row : rows) {
        KeyResult& result = m_results[row];
        change(result);
        updateChange(result);
        emitRowChanged(row);
    }
}

void KeyAnalyzerResultsModel::emitRowChanged(int row)
{
    emit dataChanged(index(row, 0), index(row, columnCount() - 1));
}

KeyAnalyzerFilterModel::KeyAnalyzerFilterModel(QObject* parent)
    : QSortFilterProxyModel{parent}
{
    setSortRole(KeyAnalyzerResultsModel::SortRole);
    setFilterRole(KeyAnalyzerResultsModel::SeverityRole);
}

void KeyAnalyzerFilterModel::setChangedOnly(bool enabled)
{
    if(enabled == m_changedOnly) {
        return;
    }
    beginFilterChange();
    m_changedOnly = enabled;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
}

bool KeyAnalyzerFilterModel::changedOnly() const
{
    return m_changedOnly;
}

bool KeyAnalyzerFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    if(!m_changedOnly) {
        return true;
    }
    const auto severity = static_cast<Severity>(
        sourceModel()->index(sourceRow, 0, sourceParent).data(KeyAnalyzerResultsModel::SeverityRole).toInt());
    return severity == Severity::Warning || severity == Severity::Serious || severity == Severity::Critical;
}

} // namespace Fooyin::KeyAnalyzer

#include "moc_keyanalyzerresultsmodel.cpp"
