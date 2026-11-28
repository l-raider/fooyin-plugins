/*
 * Fooyin AudioChecksum Plugin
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

#include "audiochecksumresultsmodel.h"

#include "audiochecksumdefs.h"

#include <QFont>
#include <QFontDatabase>

#include <algorithm>
#include <array>

#include <utility>

using namespace Qt::StringLiterals;

namespace Fooyin::AudioChecksum {

namespace {

//! True when the result warrants writing a tag. FLAC files carry an embedded
//! STREAMINFO MD5 as their authoritative checksum, so they are never written.
bool isSavable(const ChecksumResult& result)
{
    return (result.status == ChecksumResult::Status::New || result.status == ChecksumResult::Status::Mismatch)
        && !isFlacTrack(result.track);
}

QString statusTooltip(const ChecksumResult& result)
{
    const bool flac = isFlacTrack(result.track);
    switch(result.status) {
        case ChecksumResult::Status::New:
            return AudioChecksumResultsModel::tr("No checksum is stored for this track yet.");
        case ChecksumResult::Status::Match:
            return flac ? AudioChecksumResultsModel::tr("The decoded audio matches the MD5 in the FLAC header.")
                        : AudioChecksumResultsModel::tr("The decoded audio matches the stored checksum.");
        case ChecksumResult::Status::Mismatch:
            return flac ? AudioChecksumResultsModel::tr(
                              "The decoded audio does not match the MD5 in the FLAC header: the file is damaged.")
                        : AudioChecksumResultsModel::tr(
                              "The decoded audio does not match the stored checksum: the audio changed since it "
                              "was stored, or the file is damaged.");
        case ChecksumResult::Status::Error:
            return result.errorString;
    }
    std::unreachable();
}

QFont fixedFont()
{
    return QFontDatabase::systemFont(QFontDatabase::FixedFont);
}

} // namespace

Severity severityOf(const ChecksumResult& result)
{
    switch(result.status) {
        case ChecksumResult::Status::Match:    return Severity::Good;
        case ChecksumResult::Status::New:      return Severity::Neutral;
        case ChecksumResult::Status::Mismatch: return Severity::Critical;
        case ChecksumResult::Status::Error:    return Severity::Warning;
    }
    std::unreachable();
}

QString statusText(ChecksumResult::Status status)
{
    switch(status) {
        case ChecksumResult::Status::New:      return AudioChecksumResultsModel::tr("New");
        case ChecksumResult::Status::Match:    return AudioChecksumResultsModel::tr("Match");
        case ChecksumResult::Status::Mismatch: return AudioChecksumResultsModel::tr("Mismatch");
        case ChecksumResult::Status::Error:    return AudioChecksumResultsModel::tr("Error");
    }
    std::unreachable();
}

AudioChecksumResultsModel::AudioChecksumResultsModel(QList<ChecksumResult> results, QObject* parent)
    : QAbstractTableModel{parent}
    , m_results{std::move(results)}
{ }

QVariant AudioChecksumResultsModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if(orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch(static_cast<Column>(section)) {
        case Column::Status:       return tr("Status");
        case Column::File:         return tr("File");
        case Column::Algorithm:    return tr("Algorithm");
        case Column::ComputedHash: return tr("Computed checksum");
        case Column::StoredHash:   return tr("Stored checksum");
        case Column::Count:        break;
    }
    return {};
}

QVariant AudioChecksumResultsModel::data(const QModelIndex& index, int role) const
{
    if(!index.isValid() || index.row() >= rowCount()) {
        return {};
    }

    const ChecksumResult& result = m_results.at(index.row());
    const Severity severity      = severityOf(result);

    if(role == SeverityRole) {
        return static_cast<int>(severity);
    }

    switch(static_cast<Column>(index.column())) {
        case Column::Status:
            if(role == Qt::DisplayRole) {
                return statusText(result.status);
            }
            if(role == Qt::DecorationRole) {
                return severityIcon(severity);
            }
            if(role == Qt::ToolTipRole) {
                return statusTooltip(result);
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
        case Column::Algorithm:
            if(role == Qt::DisplayRole || role == SortRole) {
                return result.algorithm;
            }
            break;
        case Column::ComputedHash:
            if(role == Qt::DisplayRole || role == SortRole) {
                return result.computedHash;
            }
            if(role == Qt::FontRole) {
                return fixedFont();
            }
            break;
        case Column::StoredHash:
            if(role == Qt::DisplayRole || role == SortRole) {
                return result.storedHash;
            }
            if(role == Qt::ToolTipRole) {
                if(result.savedTag) {
                    return tr("Saved in this session");
                }
                if(isFlacTrack(result.track) && !result.storedHash.isEmpty()) {
                    return tr("From the FLAC header (STREAMINFO MD5)");
                }
                return {};
            }
            if(role == Qt::FontRole) {
                QFont font = fixedFont();
                font.setItalic(result.savedTag);
                return font;
            }
            break;
        case Column::Count:
            break;
    }

    if(role == Qt::ToolTipRole && static_cast<Column>(index.column()) != Column::File) {
        return statusTooltip(result);
    }
    return {};
}

int AudioChecksumResultsModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_results.size());
}

int AudioChecksumResultsModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : std::to_underlying(Column::Count);
}

void AudioChecksumResultsModel::setResults(QList<ChecksumResult> results)
{
    beginResetModel();
    m_results = std::move(results);
    endResetModel();
}

void AudioChecksumResultsModel::appendResult(const ChecksumResult& result)
{
    const auto row = static_cast<int>(m_results.size());
    beginInsertRows({}, row, row);
    m_results.append(result);
    endInsertRows();
}

QList<ChecksumResult> AudioChecksumResultsModel::resultsToSave() const
{
    QList<ChecksumResult> toSave;
    for(const auto& result : m_results) {
        if(isSavable(result) && result.writable) {
            toSave.append(result);
        }
    }
    return toSave;
}

int AudioChecksumResultsModel::nonWritableCount() const
{
    return static_cast<int>(std::ranges::count_if(
        m_results, [](const ChecksumResult& result) { return isSavable(result) && !result.writable; }));
}

void AudioChecksumResultsModel::markSaved(const QSet<QString>& filepaths)
{
    for(qsizetype row{0}; row < m_results.size(); ++row) {
        auto& result = m_results[row];
        // FLAC files are never written (STREAMINFO MD5 is authoritative):
        // keep their status so a Mismatch stays visible.
        if(!filepaths.contains(result.track.uniqueFilepath()) || !isSavable(result)) {
            continue;
        }
        result.storedHash = result.computedHash;
        result.status     = ChecksumResult::Status::Match;
        result.savedTag   = true;
        emit dataChanged(index(static_cast<int>(row), 0), index(static_cast<int>(row), columnCount() - 1));
    }
}

const QList<ChecksumResult>& AudioChecksumResultsModel::results() const
{
    return m_results;
}

const ChecksumResult& AudioChecksumResultsModel::resultAt(int row) const
{
    return m_results.at(row);
}

QString AudioChecksumResultsModel::summary() const
{
    std::array<int, 5> counts{};
    for(const auto& result : m_results) {
        ++counts[std::to_underlying(severityOf(result))];
    }
    const auto count = [&counts](Severity severity) { return counts[std::to_underlying(severity)]; };

    QStringList parts{tr("%1 track(s)").arg(m_results.size())};
    if(count(Severity::Good) > 0) {
        parts.append(tr("%1 OK").arg(count(Severity::Good)));
    }
    if(count(Severity::Neutral) > 0) {
        parts.append(tr("%1 new").arg(count(Severity::Neutral)));
    }
    if(count(Severity::Critical) > 0) {
        parts.append(tr("%1 mismatched").arg(count(Severity::Critical)));
    }
    if(count(Severity::Warning) > 0) {
        parts.append(tr("%1 failed").arg(count(Severity::Warning)));
    }
    return parts.join(u" · "_s);
}

AudioChecksumFilterModel::AudioChecksumFilterModel(QObject* parent)
    : QSortFilterProxyModel{parent}
{
    setSortRole(AudioChecksumResultsModel::SortRole);
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

void AudioChecksumFilterModel::setProblemsOnly(bool enabled)
{
    if(enabled == m_problemsOnly) {
        return;
    }
    beginFilterChange();
    m_problemsOnly = enabled;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
}

bool AudioChecksumFilterModel::problemsOnly() const
{
    return m_problemsOnly;
}

bool AudioChecksumFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    if(!m_problemsOnly) {
        return true;
    }
    const auto severity = static_cast<Severity>(
        sourceModel()->index(sourceRow, 0, sourceParent).data(AudioChecksumResultsModel::SeverityRole).toInt());
    return severity == Severity::Warning || severity == Severity::Serious || severity == Severity::Critical;
}

} // namespace Fooyin::AudioChecksum

#include "moc_audiochecksumresultsmodel.cpp"
