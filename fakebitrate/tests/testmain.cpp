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

#include <gtest/gtest.h>

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <cstdlib>

// Every test binary gets a QApplication (offscreen platform, set by CTest)
// so widget, model and QFuture tests can share one entry point. Settings and
// config writes are redirected to a throwaway location.
int main(int argc, char** argv)
{
    QStandardPaths::setTestModeEnabled(true);
    qputenv("QT_QPA_PLATFORM", qgetenv("QT_QPA_PLATFORM").isEmpty() ? "offscreen" : qgetenv("QT_QPA_PLATFORM"));

    const QApplication app{argc, argv};
    QApplication::setOrganizationName(QStringLiteral("fooyin-plugins-tests"));
    // One settings file per test process: gtest_discover_tests runs every test
    // case as its own process and CTest runs them in parallel, so a case that
    // changes a setting must not affect another running at the same time.
    const QString appName = QStringLiteral("fakebitrate-tests-%1-%2")
                                .arg(QFileInfo{QString::fromLocal8Bit(argv[0])}.fileName())
                                .arg(QCoreApplication::applicationPid());
    QApplication::setApplicationName(appName);

    // Remove only this process's own settings directory, also when a death
    // test's child leaves through std::exit().
    static QString settingsDir;
    settingsDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    std::atexit([] {
        QDir dir{settingsDir};
        if(dir.dirName().startsWith(QStringLiteral("fakebitrate-tests-"))) {
            dir.removeRecursively();
        }
    });

    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
