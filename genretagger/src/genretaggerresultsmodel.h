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

#pragma once

#include "genretaggerresult.h"
#include "genretaggerstyle.h"

#include <QAbstractTableModel>
#include <QList>
#include <QMultiHash>
#include <QSortFilterProxyModel>

#include <cstdint>
#include <functional>

namespace Fooyin::GenreTagger {

struct PreparedWrite;

//! What a result means for the user, shown in the status column.
enum class TagState : uint8_t
{
    New,       ///< Saving fills an empty tag
    Unchanged, ///< Saving would change nothing
    Changed,   ///< Saving changes a tag that has a value
    Unsure,    ///< No field has a clear result
    NotSaved,  ///< The last attempt to save failed; can be tried again
    Skipped,   ///< Not analysed because nothing is missing
    Error,     ///< Decoding or analysis failed
    Count,
};

[[nodiscard]] TagState stateOf(const GenreResult& result);
[[nodiscard]] QString stateText(TagState state);
[[nodiscard]] Severity severityOf(const GenreResult& result);
//! Recomputes GenreResult::changes from the suggestions, edits and stored tags.
void updateChanges(GenreResult& result);

//! How many suggestions the tooltip and the context menu offer.
constexpr qsizetype SuggestionsShown = 5;
//! "Deep House (0.62)"
[[nodiscard]] QString suggestionText(const ScoredName& suggestion);

//! What pressing Save would write.
struct SavePlan
{
    QList<int> rows; ///< One source row per file
    int readOnly{0}; ///< Files left out because they cannot store tags
};

class GenreTaggerResultsModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum class Column : uint8_t
    {
        Status = 0,
        File,
        Genre,
        StoredGenre,
        Style,
        StoredStyle,
        Mood,
        StoredMood,
        Count,
    };

    //! The columns with the new and the stored values of @p field.
    [[nodiscard]] static int valueColumn(Field field);
    [[nodiscard]] static int storedColumn(Field field);

    //! Stable sort key for every column.
    static constexpr int SortRole = Qt::UserRole + 1;
    //! Severity (int) for filtering.
    static constexpr int SeverityRole = Qt::UserRole + 2;

    explicit GenreTaggerResultsModel(QList<GenreResult> results = {}, QObject* parent = nullptr);

    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] Qt::ItemFlags flags(const QModelIndex& index) const override;
    //! Takes a list separated by semicolons. Genres that MusicBrainz does not list are refused.
    bool setData(const QModelIndex& index, const QVariant& value, int role) override;
    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] int columnCount(const QModelIndex& parent = {}) const override;

    //! Replaces the entire result set and resets the view.
    void setResults(QList<GenreResult> results);
    //! Appends a single result incrementally during scanning.
    void appendResult(GenreResult result);

    //! Sets the new values of @p field by hand, in all rows of the same file. Empty: do not write the field.
    void editField(int sourceRow, Field field, const QStringList& values);
    //! The same for many rows, reported by a single edited().
    void editRows(const QList<int>& sourceRows, Field field, const QStringList& values);
    //! Adds @p name to the new values of @p field, or takes it out.
    void toggleValue(int sourceRow, Field field, const QString& name);

    //! Applies another choice for existing tags to all rows. Edits stay.
    void setExistingTags(const PerField<ExistingTags>& existing);

    //! The files Save would write.
    [[nodiscard]] SavePlan savePlan() const;

    //! Takes over the stored tags of @p track, which was changed elsewhere. Keeps edits and skip decisions.
    void refreshTrack(const Track& track);
    //! Records that @p written has been saved.
    void markSaved(const PreparedWrite& written);
    //! Records why the file of @p track was not saved.
    void markNotSaved(const Track& track, const QString& error);

    [[nodiscard]] const QList<GenreResult>& results() const;
    [[nodiscard]] const GenreResult& resultAt(int row) const;

    //! Counts per state for the status line, e.g. "12 track(s) · 10 new · 2 changed".
    [[nodiscard]] QString summary() const;

signals:
    //! The user changed new values.
    void edited();
    //! The user typed something that cannot be used.
    void editRejected(const QString& reason);

private:
    //! Applies @p change to every row that shows the file of @p track.
    void updateRows(const Track& track, const std::function<void(GenreResult&)>& change);

    QList<GenreResult> m_results;
    QMultiHash<QString, int> m_rowsByTrack; //!< trackIdentity() -> row; a file can be selected twice
};

//! Sorts on SortRole and can hide everything but changed and failed rows.
class GenreTaggerFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit GenreTaggerFilterModel(QObject* parent = nullptr);

    void setChangedOnly(bool enabled);
    [[nodiscard]] bool changedOnly() const;

protected:
    [[nodiscard]] bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

private:
    bool m_changedOnly{false};
};

} // namespace Fooyin::GenreTagger
