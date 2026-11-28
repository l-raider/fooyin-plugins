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

#include "audiochecksumstyle.h"

#include <QFileInfo>
#include <QFont>
#include <QPainter>
#include <QPixmap>

#include <array>
#include <utility>

namespace Fooyin::AudioChecksum {

QColor severityColour(Severity severity)
{
    switch(severity) {
        case Severity::Good:     return QColor{0x3f, 0xae, 0x6a};
        case Severity::Warning:  return QColor{0xd9, 0xa3, 0x3a};
        case Severity::Serious:  return QColor{0xe0, 0x74, 0x2e};
        case Severity::Critical: return QColor{0xe0, 0x52, 0x4d};
        case Severity::Neutral:  return QColor{0x8a, 0x8d, 0x93};
    }
    std::unreachable();
}

QIcon severityIcon(Severity severity)
{
    static std::array<QIcon, 5> cache;
    QIcon& icon = cache[std::to_underlying(severity)];
    if(!icon.isNull()) {
        return icon;
    }

    static constexpr std::array<const char*, 5> Glyphs{"✔", "?", "↑", "✖", "–"};
    for(const int size : {16, 32}) {
        QPixmap pixmap{size, size};
        pixmap.fill(Qt::transparent);
        QPainter painter{&pixmap};
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(severityColour(severity));
        painter.drawEllipse(QRectF{1.0, 1.0, size - 2.0, size - 2.0});
        QFont font = painter.font();
        font.setPixelSize(size * 11 / 16);
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(QColor{0x11, 0x11, 0x11});
        painter.drawText(QRectF{0.0, 0.0, static_cast<qreal>(size), static_cast<qreal>(size)}, Qt::AlignCenter,
                         QString::fromUtf8(Glyphs[std::to_underlying(severity)]));
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

int severityRank(Severity severity)
{
    switch(severity) {
        case Severity::Critical: return 4;
        case Severity::Serious:  return 3;
        case Severity::Warning:  return 2;
        case Severity::Neutral:  return 1;
        case Severity::Good:     return 0;
    }
    std::unreachable();
}

QString displayFileName(const Track& track)
{
    const QString name = QFileInfo{track.filepath()}.fileName();
    return name.isEmpty() ? track.filename() : name;
}

} // namespace Fooyin::AudioChecksum
