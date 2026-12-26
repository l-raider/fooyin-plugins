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

#include "genretaggercsv.h"

#include "genretaggerresultsmodel.h"

#include <QCoreApplication>
#include <QSaveFile>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

QString csvEscape(const QString& value)
{
    if(value.contains(u',') || value.contains(u'"') || value.contains(u'\n') || value.contains(u'\r')) {
        QString escaped = value;
        escaped.replace(u"\""_s, u"\"\""_s);
        return u'"' + escaped + u'"';
    }
    return value;
}

QString resultsToCsv(const QList<GenreResult>& results, const PerField<bool>& fields)
{
    static constexpr PerField<const char*> Names{"Genre", "Style", "Mood"};
    static constexpr PerField<const char*> StoredNames{"Stored genre", "Stored style", "Stored mood"};

    QList<QStringList> rows;
    QStringList& header = rows.emplace_back(QStringList{u"Status"_s, u"Path"_s});
    for(const Field field : AllFields) {
        if(fields[field]) {
            header << QString::fromLatin1(Names[field]) << QString::fromLatin1(StoredNames[field]);
        }
    }
    header << u"Error"_s;

    for(const auto& result : results) {
        QStringList& row = rows.emplace_back(QStringList{stateText(stateOf(result)), result.track.filepath()});
        for(const Field field : AllFields) {
            if(fields[field]) {
                row << joinValues(result.changes[field].shown) << joinValues(result.stored[field]);
            }
        }
        row << (result.saveError.isEmpty() ? result.errorString : result.saveError);
    }

    QString csv;
    for(QStringList& row : rows) {
        std::ranges::transform(row, row.begin(), csvEscape);
        csv += row.join(u',') + u"\r\n"_s;
    }
    return csv;
}

QString writeCsvFile(const QString& path, const QList<GenreResult>& results, const PerField<bool>& fields)
{
    QSaveFile file{path};
    if(!file.open(QIODevice::WriteOnly)) {
        return file.errorString();
    }
    file.write("\xEF\xBB\xBF");
    file.write(resultsToCsv(results, fields).toUtf8());
    if(!file.commit()) {
        return file.errorString().isEmpty()
                 ? QCoreApplication::translate("GenreTagger", "Could not write the file")
                 : file.errorString();
    }
    return {};
}

} // namespace Fooyin::GenreTagger
