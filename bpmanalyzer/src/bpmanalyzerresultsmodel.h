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

#pragma once

#include "bpmanalyzerresult.h"
#include "bpmanalyzerstyle.h"

#include <QAbstractTableModel>
#include <QHash>
#include <QList>
#include <QSet>
#include <QSortFilterProxyModel>

#include <cstdint>

namespace Fooyin::BpmAnalyzer {

//! What a result means for the user, shown in the status column.
enum class BpmState : uint8_t
{
    New,       ///< Analysed; no BPM tag stored yet
    Unchanged, ///< Analysed; equal to the stored tag
    Changed,   ///< Analysed; differs from the stored tag
    Skipped,   ///< A BPM tag exists and skip-existing is on
    Error,     ///< Decoding or analysis failed
};

[[nodiscard]] BpmState stateOf(const BpmResult& result);
[[nodiscard]] QString bpmTagValue(const BpmResult& result);
[[nodiscard]] QString stateText(BpmState state);
//! New and Unchanged are good, Changed and Error warnings, Skipped not judged.
[[nodiscard]] Severity severityOf(const BpmResult& result);

class BpmAnalyzerResultsModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum class Column : uint8_t
    {
        Status = 0,
        File,
        AnalyzedBpm,
        StoredBpm,
        Count,
    };

    //! Stable sort key for every column (numeric for BPM values).
    static constexpr int SortRole = Qt::UserRole + 1;
    //! Severity (int) for filtering.
    static constexpr int SeverityRole = Qt::UserRole + 2;

    explicit BpmAnalyzerResultsModel(QList<BpmResult> results = {}, QObject* parent = nullptr);

    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] int columnCount(const QModelIndex& parent = {}) const override;

    //! Replaces the entire result set and resets the view.
    void setResults(QList<BpmResult> results);
    //! Appends a single result incrementally during scanning.
    void appendResult(const BpmResult& result);

    /*!
     * Multiplies the analysed BPM of the given source rows by @p factor
     * (2.0 = double, 0.5 = halve), keeping each value's decimal precision.
     * Rows without an analysed BPM are left unchanged.
     */
    void scaleBpm(const QList<int>& sourceRows, float factor);

    //! Results with an analysed BPM that differs from the stored tag, on writable sources.
    [[nodiscard]] QList<BpmResult> resultsToSave() const;
    //! Number of otherwise-savable results skipped because their source is not writable.
    [[nodiscard]] int nonWritableCount() const;
    //! Records the analysed BPM as stored after the tags have been written.
    void markSaved(const QSet<QString>& filepaths, const QHash<QString, QString>& values);

    [[nodiscard]] const QList<BpmResult>& results() const;
    [[nodiscard]] const BpmResult& resultAt(int row) const;

    //! Counts per state for the status line, e.g. "12 track(s) · 10 OK · 2 changed".
    [[nodiscard]] QString summary() const;

private:
    QList<BpmResult> m_results;
};

//! Sorts on SortRole and can hide everything but changed and failed rows.
class BpmAnalyzerFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit BpmAnalyzerFilterModel(QObject* parent = nullptr);

    void setChangedOnly(bool enabled);
    [[nodiscard]] bool changedOnly() const;

protected:
    [[nodiscard]] bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

private:
    bool m_changedOnly{false};
};

} // namespace Fooyin::BpmAnalyzer
