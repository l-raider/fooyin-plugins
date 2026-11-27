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

#pragma once

#include "scan/trackresult.h"

#include <QAbstractTableModel>
#include <QList>
#include <QSet>
#include <QSortFilterProxyModel>

namespace Fooyin::FakeBitrate {

class ResultsModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum class Column : uint8_t
    {
        Verdict = 0,
        File,
        Format,
        Cutoff,
        Wall,
        Source,
        Confidence,
        Tag,
        Count,
    };

    //! Numeric/stable sort key for every column.
    static constexpr int SortRole = Qt::UserRole + 1;
    //! Severity (int) for filtering.
    static constexpr int SeverityRole = Qt::UserRole + 2;
    //! Confidence 0–100 for the bar delegate (-1 when none).
    static constexpr int ConfidenceRole = Qt::UserRole + 3;

    explicit ResultsModel(QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] int columnCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

    void clear();
    void appendResult(const TrackResult& result);
    [[nodiscard]] const QList<TrackResult>& results() const;
    [[nodiscard]] const TrackResult& resultAt(int row) const;

    //! Rows whose verdict can be written (analysed, writable, checked).
    [[nodiscard]] QList<TrackResult> resultsToSave() const;
    [[nodiscard]] int nonWritableCount() const;
    //! Marks rows saved and records the written value as the stored tag.
    void markSaved(const QSet<QString>& uniquePaths, const QHash<QString, QString>& values);

    //! Counts per severity for the summary line.
    [[nodiscard]] QString summary() const;

private:
    QList<TrackResult> m_results;
};

//! Proxy with "suspicious only" filtering.
class ResultsFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit ResultsFilterModel(QObject* parent = nullptr);

    void setSuspiciousOnly(bool enabled);
    [[nodiscard]] bool suspiciousOnly() const;

protected:
    [[nodiscard]] bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

private:
    bool m_suspiciousOnly{false};
};

} // namespace Fooyin::FakeBitrate
