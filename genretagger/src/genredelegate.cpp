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

#include "genredelegate.h"

#include "genre/genres.h"

#include <QLineEdit>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

GenreCompleter::GenreCompleter(QObject* parent)
    : QCompleter{genreNames(), parent}
{
    setCaseSensitivity(Qt::CaseInsensitive);
    setFilterMode(Qt::MatchContains);
}

QStringList GenreCompleter::splitPath(const QString& path) const
{
    const qsizetype start = path.lastIndexOf(u';') + 1;
    m_before              = start > 0 ? path.first(start) + u' ' : QString{};
    return {path.sliced(start).trimmed()};
}

QString GenreCompleter::pathFromIndex(const QModelIndex& index) const
{
    return m_before + QCompleter::pathFromIndex(index);
}

QWidget* GenreDelegate::createEditor(QWidget* parent, const QStyleOptionViewItem& /*option*/,
                                     const QModelIndex& /*index*/) const
{
    auto* editor = new QLineEdit(parent);
    editor->setFrame(false);
    editor->setCompleter(new GenreCompleter(editor));
    return editor;
}

} // namespace Fooyin::GenreTagger

#include "moc_genredelegate.cpp"
