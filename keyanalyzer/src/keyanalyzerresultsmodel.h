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

#pragma once

#include "keyanalyzerresult.h"
#include "keyanalyzerstyle.h"

#include <QAbstractTableModel>
#include <QList>
#include <QMultiHash>
#include <QSortFilterProxyModel>

#include <cstdint>
#include <functional>

namespace Fooyin::KeyAnalyzer {

//! What a result means for the user, shown in the status column.
enum class KeyState : uint8_t
{
    New,       ///< Analysed; the file has no key field
    Unchanged, ///< Analysed; exactly what is stored
    Notation,  ///< Analysed; the stored key in another notation
    Changed,   ///< Analysed; differs from what is stored
    NotSaved,  ///< The last attempt to save failed; can be tried again
    Skipped,   ///< A key is stored and skip-existing is on
    Error,     ///< Decoding or analysis failed
    Count,
};

[[nodiscard]] KeyState stateOf(const KeyResult& result);
[[nodiscard]] QString stateText(KeyState state);
[[nodiscard]] Severity severityOf(const KeyResult& result);
//! Recomputes KeyResult::change from the key and the stored tags.
void updateChange(KeyResult& result);

//! What pressing Save would write.
struct SavePlan
{
    QList<int> rows;    ///< One source row per file
    int conversions{0}; ///< How many of them only change the notation
    int readOnly{0};    ///< Files left out because they cannot store tags
};

class KeyAnalyzerResultsModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum class Column : uint8_t
    {
        Status = 0,
        File,
        Key,
        StoredKey,
        Count,
    };

    //! Stable sort key for every column (wheel order for keys).
    static constexpr int SortRole = Qt::UserRole + 1;
    //! Severity (int) for filtering.
    static constexpr int SeverityRole = Qt::UserRole + 2;

    explicit KeyAnalyzerResultsModel(QList<KeyResult> results = {}, QObject* parent = nullptr);

    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] int columnCount(const QModelIndex& parent = {}) const override;

    //! Replaces the entire result set and resets the view.
    void setResults(QList<KeyResult> results);
    //! Appends a single result incrementally during scanning.
    void appendResult(KeyResult result);

    //! Replaces the keys of @p sourceRows by @p edit of them, also in other rows of the same files.
    //! Rows without a key are left unchanged.
    void editKeys(const QList<int>& sourceRows, const std::function<MusicalKey(MusicalKey)>& edit);

    /*!
     * The files Save would write: those whose key differs from what is stored
     * and, with @p includeConversions, those where only the notation differs.
     */
    [[nodiscard]] SavePlan savePlan(bool includeConversions) const;

    //! Takes over the stored tags of @p track, which was changed elsewhere. Keeps keys and skip decisions.
    void refreshTrack(const Track& track);
    //! Records that @p track has been written with its present tags.
    void markSaved(const Track& track);
    //! Records why the file of @p track was not saved.
    void markNotSaved(const Track& track, const QString& error);

    [[nodiscard]] const QList<KeyResult>& results() const;
    [[nodiscard]] const KeyResult& resultAt(int row) const;

    //! Counts per state for the status line, e.g. "12 track(s) · 10 OK · 2 changed".
    [[nodiscard]] QString summary() const;

private:
    //! Applies @p change to every row that shows the file of @p track.
    void updateRows(const Track& track, const std::function<void(KeyResult&)>& change);
    void emitRowChanged(int row);

    QList<KeyResult> m_results;
    QMultiHash<QString, int> m_rowsByTrack; //!< trackIdentity() -> row; a file can be selected twice
};

//! Sorts on SortRole and can hide everything but changed and failed rows.
class KeyAnalyzerFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit KeyAnalyzerFilterModel(QObject* parent = nullptr);

    void setChangedOnly(bool enabled);
    [[nodiscard]] bool changedOnly() const;

protected:
    [[nodiscard]] bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

private:
    bool m_changedOnly{false};
};

} // namespace Fooyin::KeyAnalyzer
