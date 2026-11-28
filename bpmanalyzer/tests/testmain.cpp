/*
 * Fooyin BPM Analyzer Plugin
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
#include <QFileInfo>
#include <QStandardPaths>

// Every test binary gets a QApplication (offscreen platform, set by CTest)
// so widget and model tests share one entry point. Settings writes are
// redirected to a throwaway location.
int main(int argc, char** argv)
{
    QStandardPaths::setTestModeEnabled(true);
    qputenv("QT_QPA_PLATFORM", qgetenv("QT_QPA_PLATFORM").isEmpty() ? "offscreen" : qgetenv("QT_QPA_PLATFORM"));

    const QApplication app{argc, argv};
    QApplication::setOrganizationName(QStringLiteral("fooyin-plugins-tests"));
    // One settings file per test binary: CTest runs them in parallel, and a
    // binary that changes the algorithm must not race another's worker tests.
    QApplication::setApplicationName(QStringLiteral("bpmanalyzer-tests-") + QFileInfo{QString::fromLocal8Bit(argv[0])}.fileName());

    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
