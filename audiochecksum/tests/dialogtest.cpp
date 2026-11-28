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

#include "audiochecksumcsv.h"
#include "audiochecksumresults.h"
#include "audiochecksumresultsmodel.h"

#include <core/engine/audioloader.h>

#include <gtest/gtest.h>

#include <QComboBox>
#include <QFile>
#include <QHeaderView>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableView>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace Fooyin::AudioChecksum {
namespace {

ChecksumResult makeResult(const QString& path, ChecksumResult::Status status, const QString& computed = {},
                          const QString& stored = {})
{
    ChecksumResult result;
    result.track        = Track{path};
    result.algorithm    = u"MD5"_s;
    result.computedHash = computed;
    result.storedHash   = stored;
    result.status       = status;
    return result;
}

TEST(Csv, EscapesFieldsThatNeedIt)
{
    EXPECT_EQ(csvEscape(u"plain"_s), u"plain"_s);
    EXPECT_EQ(csvEscape(u"a,b"_s), u"\"a,b\""_s);
    EXPECT_EQ(csvEscape(u"say \"hi\""_s), u"\"say \"\"hi\"\"\""_s);
    EXPECT_EQ(csvEscape(u"two\nlines"_s), u"\"two\nlines\""_s);
}

TEST(Csv, OneLinePerResultWithFullPaths)
{
    auto error        = makeResult(u"/m/b, c.mp3"_s, ChecksumResult::Status::Error);
    error.errorString = u"No decoder available"_s;
    const QString csv = resultsToCsv({makeResult(u"/m/a.mp3"_s, ChecksumResult::Status::Match, u"aa"_s, u"aa"_s), error});
    const QStringList lines = csv.split(u"\r\n"_s);
    ASSERT_EQ(lines.size(), 4);  // header, two rows, trailing empty
    EXPECT_EQ(lines.at(0), u"Status,Path,Algorithm,Computed checksum,Stored checksum,Error"_s);
    EXPECT_EQ(lines.at(1), u"Match,/m/a.mp3,MD5,aa,aa,"_s);
    EXPECT_EQ(lines.at(2), u"Error,\"/m/b, c.mp3\",MD5,,,No decoder available"_s);
    EXPECT_TRUE(lines.at(3).isEmpty());
}

TEST(Csv, WritesUtf8WithBom)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(u"out.csv"_s);
    EXPECT_TRUE(writeCsvFile(path, {makeResult(u"/m/ä.mp3"_s, ChecksumResult::Status::New, u"aa"_s)}).isEmpty());
    QFile file{path};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    EXPECT_TRUE(bytes.startsWith("\xEF\xBB\xBF"));
    EXPECT_TRUE(QString::fromUtf8(bytes).contains(u"/m/ä.mp3"_s));
    EXPECT_FALSE(writeCsvFile(dir.filePath(u"missing/out.csv"_s), {}).isEmpty());
}

QStringList buttonTexts(const QDialog& dialog)
{
    QStringList texts;
    for(const auto* button : dialog.findChildren<QPushButton*>()) {
        texts.append(button->text());
    }
    return texts;
}

TEST(Dialog, LaidOutLikeTheOtherPlugins)
{
    AudioChecksumResults dialog{nullptr, std::make_shared<AudioLoader>(), {Track{u"/m/a.mp3"_s}, Track{u"/m/b.mp3"_s}}};
    EXPECT_EQ(dialog.statusText(), u"2 track(s) selected."_s);
    EXPECT_EQ(buttonTexts(dialog),
              (QStringList{u"Calculate && &Verify"_s, u"Export to &CSV…"_s, u"&Save Checksums to Tags"_s,
                           u"Cancel"_s, u"Close"_s}));
    const auto* filter = dialog.findChild<QComboBox*>();
    ASSERT_NE(filter, nullptr);
    EXPECT_EQ(filter->itemText(0), u"Show: All"_s);
    EXPECT_EQ(filter->itemText(1), u"Show: Problems only"_s);
    EXPECT_EQ(dialog.view()->horizontalHeader()->sortIndicatorSection(),
              std::to_underlying(AudioChecksumResultsModel::Column::Status));
    EXPECT_EQ(dialog.view()->horizontalHeader()->sortIndicatorOrder(), Qt::DescendingOrder);
}

TEST(Dialog, ScanReportsProgressAndASummary)
{
    // No decoders registered: every track fails, which exercises the whole
    // scan path without audio files.
    AudioChecksumResults dialog{nullptr, std::make_shared<AudioLoader>(), {Track{u"/m/a.mp3"_s}, Track{u"/m/b.mp3"_s}}};
    QSignalSpy finished{&dialog, &AudioChecksumResults::scanFinished};
    dialog.startScan();
    EXPECT_TRUE(dialog.isScanning());
    ASSERT_TRUE(finished.wait(10000));
    EXPECT_FALSE(dialog.isScanning());
    EXPECT_EQ(dialog.model()->rowCount(), 2);
    EXPECT_TRUE(dialog.statusText().startsWith(u"Done in "_s));
    EXPECT_TRUE(dialog.statusText().endsWith(u" · 2 track(s) · 2 failed"_s));

    auto* filter = dialog.findChild<QComboBox*>();
    filter->setCurrentIndex(1);
    EXPECT_TRUE(dialog.filterModel()->problemsOnly());
    EXPECT_EQ(dialog.filterModel()->rowCount(), 2);  // errors are problems

    QTemporaryDir dir;
    const QString path = dir.filePath(u"out.csv"_s);
    EXPECT_TRUE(dialog.exportCsv(path).isEmpty());
    QFile file{path};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(QString::fromUtf8(file.readAll()).count(u"\r\n"_s), 3);
}

} // namespace
} // namespace Fooyin::AudioChecksum
