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

#include "audiochecksumdefs.h"
#include "audiochecksumplugin_settings.h"

#include <gtest/gtest.h>

#include <QApplication>
#include <QLineEdit>

namespace Fooyin::AudioChecksum {
namespace {

TEST(SettingsDialog, WideEnoughForTheTitleAndTheTagName)
{
    AudioChecksumSettingsDialog dialog;
    dialog.show();
    QApplication::processEvents();
    EXPECT_GE(dialog.width(), 420);
    const auto* field = dialog.findChild<QLineEdit*>();
    ASSERT_NE(field, nullptr);
    EXPECT_EQ(field->text(), QLatin1String{DefaultTagFieldName});
    EXPECT_GT(field->width(), field->fontMetrics().horizontalAdvance(field->text()));
}

} // namespace
} // namespace Fooyin::AudioChecksum
