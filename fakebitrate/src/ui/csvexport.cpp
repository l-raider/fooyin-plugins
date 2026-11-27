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

#include "csvexport.h"

#include "ui/verdicttext.h"

#include <QCoreApplication>
#include <QSaveFile>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {

QString csvEscape(const QString& value)
{
    if(value.contains(u',') || value.contains(u'"') || value.contains(u'\n') || value.contains(u'\r')) {
        QString escaped = value;
        escaped.replace(u"\""_s, u"\"\""_s);
        return u'"' + escaped + u'"';
    }
    return value;
}

QString resultsToCsv(const QList<TrackResult>& results)
{
    const QStringList header{u"Verdict"_s,  u"Hi-res"_s,          u"Confidence"_s,     u"Path"_s,
                             u"Format"_s,   u"Cutoff (Hz)"_s,     u"Wall (dB)"_s,      u"Floor (dB)"_s,
                             u"Estimated source"_s, u"Effective bits"_s, u"Reasons"_s};

    QStringList lines;
    lines.append(header.join(u','));
    for(const auto& result : results) {
        const auto& analysis = result.analysis;
        const bool analysed  = result.status == TrackResult::Status::Analysed;
        const bool wall      = analysis.wall && analysis.cutoffHz;
        const QStringList fields{
            combinedVerdictText(result),
            analysed ? hiresText(analysis.hires) : QString{},
            analysed && analysis.confidence > 0 ? QString::number(analysis.confidence) : QString{},
            result.track.filepath(),
            result.formatDescription,
            analysis.cutoffHz ? QString::number(*analysis.cutoffHz, 'f', 0) : QString{},
            wall ? QString::number(analysis.wall->contrastDb, 'f', 1) : QString{},
            wall ? QString::number(analysis.wall->floorDb, 'f', 1) : QString{},
            QString::fromStdString(analysis.sourceEstimate),
            analysis.effectiveBits > 0 ? QString::number(analysis.effectiveBits) : QString{},
            analysed ? reasonTexts(analysis).join(u" "_s) : result.error,
        };
        QStringList escaped;
        for(const auto& field : fields) {
            escaped.append(csvEscape(field));
        }
        lines.append(escaped.join(u','));
    }
    return lines.join(u"\r\n"_s) + u"\r\n"_s;
}

QString writeCsvFile(const QString& path, const QList<TrackResult>& results)
{
    QSaveFile file{path};
    if(!file.open(QIODevice::WriteOnly)) {
        return file.errorString();
    }
    file.write("\xEF\xBB\xBF");
    file.write(resultsToCsv(results).toUtf8());
    if(!file.commit()) {
        return file.errorString().isEmpty() ? QCoreApplication::translate("FakeBitrate", "Could not write the file")
                                            : file.errorString();
    }
    return {};
}

} // namespace Fooyin::FakeBitrate
