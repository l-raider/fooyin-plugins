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

#include "keyanalyzercsv.h"

#include "keyanalyzerdefs.h"
#include "keyanalyzerresultsmodel.h"

#include <QCoreApplication>
#include <QSaveFile>

using namespace Qt::StringLiterals;

namespace Fooyin::KeyAnalyzer {

QString csvEscape(const QString& value)
{
    if(value.contains(u',') || value.contains(u'"') || value.contains(u'\n') || value.contains(u'\r')) {
        QString escaped = value;
        escaped.replace(u"\""_s, u"\"\""_s);
        return u'"' + escaped + u'"';
    }
    return value;
}

QString resultsToCsv(const QList<KeyResult>& results)
{
    const QStringList header{u"Status"_s, u"Path"_s, u"Key"_s, u"Stored key"_s, u"Algorithm"_s, u"Error"_s};
    QStringList lines{header.join(u',')};
    for(const auto& result : results) {
        const QStringList fields{stateText(stateOf(result)),
                                 result.track.filepath(),
                                 result.keyText(),
                                 storedKeyText(result.stored),
                                 result.algorithm ? algorithmName(*result.algorithm) : QString{},
                                 result.saveError.isEmpty() ? result.errorString : result.saveError};
        QStringList escaped;
        for(const auto& field : fields) {
            escaped.append(csvEscape(field));
        }
        lines.append(escaped.join(u','));
    }
    return lines.join(u"\r\n"_s) + u"\r\n"_s;
}

QString writeCsvFile(const QString& path, const QList<KeyResult>& results)
{
    QSaveFile file{path};
    if(!file.open(QIODevice::WriteOnly)) {
        return file.errorString();
    }
    file.write("\xEF\xBB\xBF");
    file.write(resultsToCsv(results).toUtf8());
    if(!file.commit()) {
        return file.errorString().isEmpty()
                 ? QCoreApplication::translate("KeyAnalyzer", "Could not write the file")
                 : file.errorString();
    }
    return {};
}

} // namespace Fooyin::KeyAnalyzer
