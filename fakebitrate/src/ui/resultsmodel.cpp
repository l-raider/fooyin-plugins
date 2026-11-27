/*
 * Fooyin Fake Bitrate Detector Plugin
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

#include "resultsmodel.h"

#include "spectrogram/axes.h"
#include "ui/verdicttext.h"

#include <QFont>

#include <array>
#include <cmath>
#include <utility>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {

namespace {

Severity severityOf(const TrackResult& result)
{
    if(result.status != TrackResult::Status::Analysed) {
        return result.status == TrackResult::Status::Error ? Severity::Warning : Severity::Neutral;
    }
    return verdictSeverity(result.analysis.verdict, result.analysis.hires);
}

// Sort verdicts by severity (most suspicious first in descending order).
int severityRank(Severity severity)
{
    switch(severity) {
        case Severity::Critical: return 4;
        case Severity::Serious:  return 3;
        case Severity::Warning:  return 2;
        case Severity::Good:     return 0;
        case Severity::Neutral:  return 1;
    }
    std::unreachable();
}

} // namespace

ResultsModel::ResultsModel(QObject* parent)
    : QAbstractTableModel{parent}
{ }

int ResultsModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_results.size());
}

int ResultsModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : std::to_underlying(Column::Count);
}

QVariant ResultsModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if(orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch(static_cast<Column>(section)) {
        case Column::Verdict:    return tr("Verdict");
        case Column::File:       return tr("File");
        case Column::Format:     return tr("Format");
        case Column::Cutoff:     return tr("Cutoff");
        case Column::Wall:       return tr("Wall");
        case Column::Source:     return tr("Est. source");
        case Column::Confidence: return tr("Confidence");
        case Column::Tag:        return tr("Tag");
        case Column::Count:      break;
    }
    return {};
}

QVariant ResultsModel::data(const QModelIndex& index, int role) const
{
    if(!index.isValid() || index.row() >= rowCount()) {
        return {};
    }

    const TrackResult& result = m_results.at(index.row());
    const auto& analysis      = result.analysis;
    const auto column         = static_cast<Column>(index.column());
    const bool analysed       = result.status == TrackResult::Status::Analysed;
    const Severity severity   = severityOf(result);

    if(role == SeverityRole) {
        return static_cast<int>(severity);
    }
    if(role == ConfidenceRole) {
        return analysed && analysis.confidence > 0 ? analysis.confidence : -1;
    }

    switch(column) {
        case Column::Verdict:
            if(role == Qt::DisplayRole) {
                return combinedVerdictText(result);
            }
            if(role == Qt::DecorationRole) {
                return severityIcon(severity);
            }
            if(role == Qt::ToolTipRole) {
                return verdictTooltip(result);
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
                return severityRank(severity) * 1000 + (analysed ? analysis.confidence : 0);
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
        case Column::Format:
            if(role == Qt::DisplayRole || role == SortRole) {
                return result.formatDescription;
            }
            break;
        case Column::Cutoff:
            if(role == Qt::DisplayRole) {
                if(!analysed || analysis.verdict == LosslessVerdict::NotChecked
                   || analysis.verdict == LosslessVerdict::Inconclusive) {
                    return QString{};
                }
                return analysis.cutoffHz ? formatFrequency(*analysis.cutoffHz) : tr("full band");
            }
            if(role == SortRole) {
                return analysis.cutoffHz.value_or(analysed ? 1e6 : -1.0);
            }
            if(role == Qt::TextAlignmentRole) {
                return QVariant{Qt::AlignRight | Qt::AlignVCenter};
            }
            break;
        case Column::Wall:
            if(role == Qt::DisplayRole) {
                return analysis.wall && analysis.cutoffHz ? u"%1 dB"_s.arg(analysis.wall->contrastDb, 0, 'f', 1) : QString{};
            }
            if(role == SortRole) {
                return analysis.wall && analysis.cutoffHz ? analysis.wall->contrastDb : 0.0;
            }
            if(role == Qt::TextAlignmentRole) {
                return QVariant{Qt::AlignRight | Qt::AlignVCenter};
            }
            break;
        case Column::Source:
            if(role == Qt::DisplayRole || role == SortRole) {
                if(analysis.verdict == LosslessVerdict::FakeBitrate && analysis.estimatedKbps) {
                    return tr("≈ %1 kbps").arg(*analysis.estimatedKbps);
                }
                if(analysis.upsampledFrom && analysis.sourceEstimate.empty()) {
                    return tr("%1 kHz master").arg(QString::number(*analysis.upsampledFrom / 1000.0, 'g', 4));
                }
                return QString::fromStdString(analysis.sourceEstimate);
            }
            break;
        case Column::Confidence:
            if(role == Qt::DisplayRole) {
                return analysed && analysis.confidence > 0 ? u"%1%"_s.arg(analysis.confidence) : QString{};
            }
            if(role == SortRole) {
                return analysed ? analysis.confidence : -1;
            }
            break;
        case Column::Tag:
            if(role == Qt::DisplayRole || role == SortRole) {
                return result.storedTag;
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

    if(role == Qt::ToolTipRole && column != Column::File) {
        return verdictTooltip(result);
    }
    return {};
}

void ResultsModel::clear()
{
    beginResetModel();
    m_results.clear();
    endResetModel();
}

void ResultsModel::appendResult(const TrackResult& result)
{
    const auto row = static_cast<int>(m_results.size());
    beginInsertRows({}, row, row);
    m_results.append(result);
    endInsertRows();
}

const QList<TrackResult>& ResultsModel::results() const
{
    return m_results;
}

const TrackResult& ResultsModel::resultAt(int row) const
{
    return m_results.at(row);
}

QList<TrackResult> ResultsModel::resultsToSave() const
{
    QList<TrackResult> toSave;
    for(const auto& result : m_results) {
        if(result.status == TrackResult::Status::Analysed && result.writable
           && result.analysis.verdict != LosslessVerdict::NotChecked) {
            toSave.append(result);
        }
    }
    return toSave;
}

int ResultsModel::nonWritableCount() const
{
    return static_cast<int>(std::ranges::count_if(m_results, [](const TrackResult& result) {
        return result.status == TrackResult::Status::Analysed && !result.writable;
    }));
}

void ResultsModel::markSaved(const QSet<QString>& uniquePaths, const QHash<QString, QString>& values)
{
    for(qsizetype row{0}; row < m_results.size(); ++row) {
        auto& result       = m_results[row];
        const QString path = result.track.uniqueFilepath();
        if(uniquePaths.contains(path)) {
            result.savedTag  = true;
            result.storedTag = values.value(path, result.storedTag);
            const auto tag   = index(static_cast<int>(row), std::to_underlying(Column::Tag));
            emit dataChanged(tag, tag);
        }
    }
}

QString ResultsModel::summary() const
{
    std::array<int, 5> counts{};
    for(const auto& result : m_results) {
        ++counts[std::to_underlying(severityOf(result))];
    }
    QStringList parts{tr("%1 track(s)").arg(m_results.size())};
    if(counts[std::to_underlying(Severity::Good)] > 0) {
        parts.append(tr("%1 OK").arg(counts[std::to_underlying(Severity::Good)]));
    }
    if(counts[std::to_underlying(Severity::Warning)] > 0) {
        parts.append(tr("%1 uncertain").arg(counts[std::to_underlying(Severity::Warning)]));
    }
    const int suspicious = counts[std::to_underlying(Severity::Critical)] + counts[std::to_underlying(Severity::Serious)];
    if(suspicious > 0) {
        parts.append(tr("%1 suspicious").arg(suspicious));
    }
    if(counts[std::to_underlying(Severity::Neutral)] > 0) {
        parts.append(tr("%1 not judged").arg(counts[std::to_underlying(Severity::Neutral)]));
    }
    return parts.join(u" · "_s);
}

ResultsFilterModel::ResultsFilterModel(QObject* parent)
    : QSortFilterProxyModel{parent}
{
    setSortRole(ResultsModel::SortRole);
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

void ResultsFilterModel::setSuspiciousOnly(bool enabled)
{
    if(enabled == m_suspiciousOnly) {
        return;
    }
    beginFilterChange();
    m_suspiciousOnly = enabled;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
}

bool ResultsFilterModel::suspiciousOnly() const
{
    return m_suspiciousOnly;
}

bool ResultsFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    if(!m_suspiciousOnly) {
        return true;
    }
    const auto severity = static_cast<Severity>(
        sourceModel()->index(sourceRow, 0, sourceParent).data(ResultsModel::SeverityRole).toInt());
    return severity == Severity::Warning || severity == Severity::Serious || severity == Severity::Critical;
}

} // namespace Fooyin::FakeBitrate

#include "moc_resultsmodel.cpp"
