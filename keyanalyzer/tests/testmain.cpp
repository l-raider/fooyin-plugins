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

#include <gtest/gtest.h>

#include <QApplication>
#include <QDir>
#include <QStandardPaths>
#include <QTemporaryDir>

// Every test binary gets a QApplication (offscreen platform, set by CTest)
// so widget and model tests share one entry point.
int main(int argc, char** argv)
{
    // CTest runs every test case as its own process, several at a time, so each
    // needs its own settings. In Qt's test mode fooyin uses an absolute
    // XDG_CONFIG_HOME as it is: an inherited one would be shared by all tests,
    // and could hold the user's real settings.
    const QTemporaryDir config{QDir::temp().absoluteFilePath(QStringLiteral("keyanalyzer-tests-XXXXXX"))};
    if(!config.isValid()) {
        qCritical("Cannot create a directory for the settings: %s", qPrintable(config.errorString()));
        return 1;
    }
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(config.path()));
    QStandardPaths::setTestModeEnabled(true);
    if(qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }

    const QApplication app{argc, argv};
    QApplication::setOrganizationName(QStringLiteral("fooyin-plugins-tests"));
    QApplication::setApplicationName(QStringLiteral("keyanalyzer-tests"));

    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
