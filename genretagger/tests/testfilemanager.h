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

#include <QDesktopServices>
#include <QList>
#include <QObject>
#include <QUrl>

namespace Fooyin::GenreTagger::TestSupport {

//! Stands in for the file manager.
class FileManager : public QObject
{
    Q_OBJECT

public:
    FileManager()
    {
        QDesktopServices::setUrlHandler(QStringLiteral("file"), this, "open");
    }
    ~FileManager() override
    {
        QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
    }

    QList<QUrl> opened;

public slots:
    void open(const QUrl& url)
    {
        opened.append(url);
    }
};

} // namespace Fooyin::GenreTagger::TestSupport
