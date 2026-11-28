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

#pragma once

#include "audiochecksumresult.h"
#include "audiochecksumstyle.h"

#include <QAbstractTableModel>
#include <QList>
#include <QSet>
#include <QSortFilterProxyModel>

#include <cstdint>

namespace Fooyin::AudioChecksum {

//! Severity of a result: Match is good, Mismatch critical, Error a warning, New not judged.
[[nodiscard]] Severity severityOf(const ChecksumResult& result);
[[nodiscard]] QString statusText(ChecksumResult::Status status);

class AudioChecksumResultsModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum class Column : uint8_t
    {
        Status = 0,
        File,
        Algorithm,
        ComputedHash,
        StoredHash,
        Count,
    };

    //! Stable sort key for every column.
    static constexpr int SortRole = Qt::UserRole + 1;
    //! Severity (int) for filtering.
    static constexpr int SeverityRole = Qt::UserRole + 2;

    explicit AudioChecksumResultsModel(QList<ChecksumResult> results = {}, QObject* parent = nullptr);

    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] int columnCount(const QModelIndex& parent = {}) const override;

    //! Replaces the entire result set and resets the view.
    void setResults(QList<ChecksumResult> results);
    //! Appends a single result incrementally during scanning.
    void appendResult(const ChecksumResult& result);

    /*!
     * Results whose status warrants writing a tag:
     *   - New      → write computed hash for the first time
     *   - Mismatch → update the stored hash to the newly computed value
     *
     * Results with Status::Match or Status::Error, FLAC results and results
     * whose source cannot store metadata are excluded.
     */
    [[nodiscard]] QList<ChecksumResult> resultsToSave() const;
    //! Number of otherwise-savable results skipped because their source is not writable.
    [[nodiscard]] int nonWritableCount() const;
    //! Marks the saved New/Mismatch results as Match after tags have been written.
    void markSaved(const QSet<QString>& filepaths);

    [[nodiscard]] const QList<ChecksumResult>& results() const;
    [[nodiscard]] const ChecksumResult& resultAt(int row) const;

    //! Counts per status for the status line, e.g. "12 track(s) · 10 OK · 2 mismatched".
    [[nodiscard]] QString summary() const;

private:
    QList<ChecksumResult> m_results;
};

//! Sorts on SortRole and can hide everything but mismatches and errors.
class AudioChecksumFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit AudioChecksumFilterModel(QObject* parent = nullptr);

    void setProblemsOnly(bool enabled);
    [[nodiscard]] bool problemsOnly() const;

protected:
    [[nodiscard]] bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

private:
    bool m_problemsOnly{false};
};

} // namespace Fooyin::AudioChecksum
