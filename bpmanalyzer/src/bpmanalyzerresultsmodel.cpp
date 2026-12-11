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

#include "bpmanalyzerdefs.h"

#include <QFont>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

using namespace Qt::StringLiterals;

namespace Fooyin::BpmAnalyzer {

namespace {

// Scale a BPM string value by factor; returns the input unchanged on parse failure.
QString scaleBpmString(const QString& bpmStr, float factor, int precision = 0)
{
    bool ok         = false;
    const float val = bpmStr.toFloat(&ok);
    if(!ok || val <= 0.0F) {
        return bpmStr;
    }
    return formatBpmValue(val * factor, precision);
}

//! True when the result warrants writing a tag.
bool isSavable(const BpmResult& result)
{
    return (result.status == BpmResult::Status::New || result.status == BpmResult::Status::Updated)
        && !result.analyzedBpm.isEmpty() && bpmTagValue(result) != result.storedBpm;
}

QString stateDescription(const BpmResult& result)
{
    switch(stateOf(result)) {
        case BpmState::New:
            return BpmAnalyzerResultsModel::tr("No BPM tag is stored for this track yet.");
        case BpmState::Unchanged:
            if(result.integerTag) {
                return BpmAnalyzerResultsModel::tr("The whole BPM matches the stored tag.");
            }
            return BpmAnalyzerResultsModel::tr("The analysed BPM matches the stored tag.");
        case BpmState::Changed:
            if(result.integerTag) {
                return BpmAnalyzerResultsModel::tr("The whole BPM (%1) differs from the stored tag (%2).")
                    .arg(bpmTagValue(result), result.storedBpm);
            }
            return BpmAnalyzerResultsModel::tr("The analysed BPM (%1) differs from the stored tag (%2).")
                .arg(result.analyzedBpm, result.storedBpm);
        case BpmState::Skipped:
            return BpmAnalyzerResultsModel::tr("Not analysed: the track already has a BPM tag.");
        case BpmState::Error:
            return result.errorString;
    }
    std::unreachable();
}

QString stateTooltip(const BpmResult& result)
{
    QString text = stateDescription(result);
    if(result.algorithm && result.status != BpmResult::Status::Error) {
        text += u'\n' + BpmAnalyzerResultsModel::tr("Detected by %1.").arg(algorithmName(*result.algorithm));
    }
    if(result.integerTag && !result.analyzedBpm.isEmpty() && result.analyzedBpm != bpmTagValue(result)) {
        text += u'\n' + BpmAnalyzerResultsModel::tr("This format stores BPM as a whole number (%1).")
                           .arg(bpmTagValue(result));
    }
    return text;
}

//! Numeric sort key; rows without a value sort below every value.
double bpmSortKey(const QString& bpm)
{
    bool ok            = false;
    const double value = bpm.toDouble(&ok);
    return ok ? value : -1.0;
}

} // namespace

QString bpmTagValue(const BpmResult& result)
{
    if(!result.integerTag || result.analyzedBpm.isEmpty()) {
        return result.analyzedBpm;
    }
    return QString::number(std::round(result.analyzedBpm.toDouble()), 'f', 0);
}

BpmState stateOf(const BpmResult& result)
{
    switch(result.status) {
        case BpmResult::Status::Error:   return BpmState::Error;
        case BpmResult::Status::Skipped: return BpmState::Skipped;
        case BpmResult::Status::New:
        case BpmResult::Status::Updated:
            break;
    }
    if(result.storedBpm.isEmpty()) {
        return BpmState::New;
    }
    return bpmTagValue(result) == result.storedBpm ? BpmState::Unchanged : BpmState::Changed;
}

QString stateText(BpmState state)
{
    switch(state) {
        case BpmState::New:       return BpmAnalyzerResultsModel::tr("New");
        case BpmState::Unchanged: return BpmAnalyzerResultsModel::tr("Unchanged");
        case BpmState::Changed:   return BpmAnalyzerResultsModel::tr("Changed");
        case BpmState::Skipped:   return BpmAnalyzerResultsModel::tr("Skipped");
        case BpmState::Error:     return BpmAnalyzerResultsModel::tr("Error");
    }
    std::unreachable();
}

Severity severityOf(const BpmResult& result)
{
    switch(stateOf(result)) {
        case BpmState::New:
        case BpmState::Unchanged: return Severity::Good;
        case BpmState::Changed:   return Severity::Warning;
        case BpmState::Error:     return Severity::Critical;
        case BpmState::Skipped:   return Severity::Neutral;
    }
    std::unreachable();
}

BpmAnalyzerResultsModel::BpmAnalyzerResultsModel(QList<BpmResult> results, QObject* parent)
    : QAbstractTableModel{parent}
    , m_results{std::move(results)}
{ }

QVariant BpmAnalyzerResultsModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if(orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch(static_cast<Column>(section)) {
        case Column::Status:      return tr("Status");
        case Column::File:        return tr("File");
        case Column::AnalyzedBpm: return tr("BPM");
        case Column::StoredBpm:   return tr("Stored BPM");
        case Column::Count:       break;
    }
    return {};
}

QVariant BpmAnalyzerResultsModel::data(const QModelIndex& index, int role) const
{
    if(!index.isValid() || index.row() >= rowCount()) {
        return {};
    }

    const BpmResult& result = m_results.at(index.row());
    const Severity severity = severityOf(result);

    if(role == SeverityRole) {
        return static_cast<int>(severity);
    }

    switch(static_cast<Column>(index.column())) {
        case Column::Status:
            if(role == Qt::DisplayRole) {
                return stateText(stateOf(result));
            }
            if(role == Qt::DecorationRole) {
                return severityIcon(severity);
            }
            if(role == Qt::ToolTipRole) {
                return stateTooltip(result);
            }
            if(role == Qt::ForegroundRole && severity != Severity::Good && severity != Severity::Neutral) {
                return severityColour(severity);
            }
            if(role == Qt::FontRole) {
                QFont font;
                font.setBold(true);
                return font;
            }
            if(role == SortRole) {
                return severityRank(severity);
            }
            break;
        case Column::File:
            if(role == Qt::DisplayRole) {
                return displayFileName(result.track);
            }
            if(role == Qt::ToolTipRole) {
                return result.track.prettyFilepath();
            }
            if(role == SortRole) {
                return displayFileName(result.track).toLower();
            }
            break;
        case Column::AnalyzedBpm:
            if(role == Qt::DisplayRole) {
                return result.analyzedBpm;
            }
            if(role == SortRole) {
                return bpmSortKey(result.analyzedBpm);
            }
            break;
        case Column::StoredBpm:
            if(role == Qt::DisplayRole) {
                return result.storedBpm;
            }
            if(role == SortRole) {
                return bpmSortKey(result.storedBpm);
            }
            if(role == Qt::ToolTipRole && result.savedTag) {
                return tr("Saved in this session");
            }
            if(role == Qt::FontRole && result.savedTag) {
                QFont font;
                font.setItalic(true);
                return font;
            }
            break;
        case Column::Count:
            break;
    }

    if(role == Qt::ToolTipRole && static_cast<Column>(index.column()) != Column::File) {
        return stateTooltip(result);
    }
    return {};
}

int BpmAnalyzerResultsModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_results.size());
}

int BpmAnalyzerResultsModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : std::to_underlying(Column::Count);
}

void BpmAnalyzerResultsModel::setResults(QList<BpmResult> results)
{
    beginResetModel();
    m_results = std::move(results);
    endResetModel();
}

void BpmAnalyzerResultsModel::appendResult(const BpmResult& result)
{
    const auto row = static_cast<int>(m_results.size());
    beginInsertRows({}, row, row);
    m_results.append(result);
    endInsertRows();
}

void BpmAnalyzerResultsModel::scaleBpm(const QList<int>& sourceRows, float factor)
{
    for(const int row : sourceRows) {
        if(row < 0 || row >= rowCount()) {
            continue;
        }
        auto& result = m_results[row];
        if(result.analyzedBpm.isEmpty()) {
            continue;
        }
        // Keep the precision of the current value.
        const qsizetype dot = result.analyzedBpm.lastIndexOf(u'.');
        const int precision = dot < 0 ? 0 : static_cast<int>(result.analyzedBpm.size() - dot - 1);
        result.analyzedBpm  = scaleBpmString(result.analyzedBpm, factor, precision);
        emit dataChanged(index(row, 0), index(row, columnCount() - 1));
    }
}

QList<BpmResult> BpmAnalyzerResultsModel::resultsToSave() const
{
    QList<BpmResult> toSave;
    for(const auto& result : m_results) {
        if(isSavable(result) && result.writable) {
            toSave.append(result);
        }
    }
    return toSave;
}

int BpmAnalyzerResultsModel::nonWritableCount() const
{
    return static_cast<int>(
        std::ranges::count_if(m_results, [](const BpmResult& result) { return isSavable(result) && !result.writable; }));
}

void BpmAnalyzerResultsModel::markSaved(const QSet<QString>& filepaths, const QHash<QString, QString>& values)
{
    for(qsizetype row{0}; row < m_results.size(); ++row) {
        auto& result = m_results[row];
        const QString path = result.track.uniqueFilepath();
        if(!filepaths.contains(path) || !isSavable(result)) {
            continue;
        }
        result.storedBpm = values.value(path);
        result.status    = BpmResult::Status::Updated;
        result.savedTag  = true;
        emit dataChanged(index(static_cast<int>(row), 0), index(static_cast<int>(row), columnCount() - 1));
    }
}

const QList<BpmResult>& BpmAnalyzerResultsModel::results() const
{
    return m_results;
}

const BpmResult& BpmAnalyzerResultsModel::resultAt(int row) const
{
    return m_results.at(row);
}

QString BpmAnalyzerResultsModel::summary() const
{
    std::array<int, 5> counts{};
    for(const auto& result : m_results) {
        ++counts[std::to_underlying(stateOf(result))];
    }
    const auto count = [&counts](BpmState state) { return counts[std::to_underlying(state)]; };

    QStringList parts{tr("%1 track(s)").arg(m_results.size())};
    if(const int ok = count(BpmState::New) + count(BpmState::Unchanged); ok > 0) {
        parts.append(tr("%1 OK").arg(ok));
    }
    if(count(BpmState::Changed) > 0) {
        parts.append(tr("%1 changed").arg(count(BpmState::Changed)));
    }
    if(count(BpmState::Skipped) > 0) {
        parts.append(tr("%1 skipped").arg(count(BpmState::Skipped)));
    }
    if(count(BpmState::Error) > 0) {
        parts.append(tr("%1 failed").arg(count(BpmState::Error)));
    }
    return parts.join(u" · "_s);
}

BpmAnalyzerFilterModel::BpmAnalyzerFilterModel(QObject* parent)
    : QSortFilterProxyModel{parent}
{
    setSortRole(BpmAnalyzerResultsModel::SortRole);
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

void BpmAnalyzerFilterModel::setChangedOnly(bool enabled)
{
    if(enabled == m_changedOnly) {
        return;
    }
    beginFilterChange();
    m_changedOnly = enabled;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
}

bool BpmAnalyzerFilterModel::changedOnly() const
{
    return m_changedOnly;
}

bool BpmAnalyzerFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    if(!m_changedOnly) {
        return true;
    }
    const auto severity = static_cast<Severity>(
        sourceModel()->index(sourceRow, 0, sourceParent).data(BpmAnalyzerResultsModel::SeverityRole).toInt());
    return severity == Severity::Warning || severity == Severity::Serious || severity == Severity::Critical;
}

} // namespace Fooyin::BpmAnalyzer

#include "moc_bpmanalyzerresultsmodel.cpp"
