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

#include "bpmanalyzercsv.h"
#include "bpmanalyzerresults.h"
#include "bpmanalyzerresultsmodel.h"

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

namespace Fooyin::BpmAnalyzer {
namespace {

BpmResult makeResult(const QString& path, BpmResult::Status status, const QString& analyzed = {},
                     const QString& stored = {})
{
    BpmResult result;
    result.track       = Track{path};
    result.analyzedBpm = analyzed;
    result.storedBpm   = stored;
    result.status      = status;
    return result;
}

TEST(Csv, OneLinePerResultWithFullPaths)
{
    auto error        = makeResult(u"/m/b, c.mp3"_s, BpmResult::Status::Error);
    error.errorString = u"No decoder available"_s;
    const QString csv = resultsToCsv({makeResult(u"/m/a.mp3"_s, BpmResult::Status::New, u"128"_s, u"64"_s), error});
    const QStringList lines = csv.split(u"\r\n"_s);
    ASSERT_EQ(lines.size(), 4);
    EXPECT_EQ(lines.at(0), u"Status,Path,BPM,Stored BPM,Algorithm,Error"_s);
    EXPECT_EQ(lines.at(1), u"Changed,/m/a.mp3,128,64,,"_s);
    EXPECT_EQ(lines.at(2), u"Error,\"/m/b, c.mp3\",,,,No decoder available"_s);
    EXPECT_EQ(csvEscape(u"say \"hi\""_s), u"\"say \"\"hi\"\"\""_s);
}

TEST(Csv, WritesUtf8WithBom)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(u"out.csv"_s);
    EXPECT_TRUE(writeCsvFile(path, {makeResult(u"/m/ä.mp3"_s, BpmResult::Status::New, u"120"_s)}).isEmpty());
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
    BpmAnalyzerResults dialog{nullptr, std::make_shared<AudioLoader>(), {Track{u"/m/a.mp3"_s}}};
    EXPECT_EQ(dialog.statusText(), u"1 track(s) selected."_s);
    EXPECT_EQ(buttonTexts(dialog),
              (QStringList{u"&Analyze"_s, u"×2 &Double BPM"_s, u"½ &Halve BPM"_s, u"Export to &CSV…"_s,
                           u"&Save BPM to Tags"_s, u"Cancel"_s, u"Close"_s}));
    const auto* filter = dialog.findChild<QComboBox*>();
    ASSERT_NE(filter, nullptr);
    EXPECT_EQ(filter->itemText(0), u"Show: All"_s);
    EXPECT_EQ(filter->itemText(1), u"Show: Changed or failed only"_s);
    EXPECT_EQ(dialog.view()->horizontalHeader()->sortIndicatorSection(),
              std::to_underlying(BpmAnalyzerResultsModel::Column::Status));
    EXPECT_EQ(dialog.view()->horizontalHeader()->sortIndicatorOrder(), Qt::DescendingOrder);
}

TEST(Dialog, ScanReportsProgressAndASummary)
{
    // No decoders registered: every track fails, which exercises the whole
    // scan path without audio files.
    BpmAnalyzerResults dialog{nullptr, std::make_shared<AudioLoader>(), {Track{u"/m/a.mp3"_s}, Track{u"/m/b.mp3"_s}}};
    QSignalSpy finished{&dialog, &BpmAnalyzerResults::scanFinished};
    dialog.startScan();
    EXPECT_TRUE(dialog.isScanning());
    ASSERT_TRUE(finished.wait(10000));
    EXPECT_FALSE(dialog.isScanning());
    EXPECT_EQ(dialog.model()->rowCount(), 2);
    EXPECT_TRUE(dialog.statusText().startsWith(u"Done in "_s));
    EXPECT_TRUE(dialog.statusText().endsWith(u" · 2 track(s) · 2 failed"_s));

    dialog.findChild<QComboBox*>()->setCurrentIndex(1);
    EXPECT_TRUE(dialog.filterModel()->changedOnly());
    EXPECT_EQ(dialog.filterModel()->rowCount(), 2);

    QTemporaryDir dir;
    const QString path = dir.filePath(u"out.csv"_s);
    EXPECT_TRUE(dialog.exportCsv(path).isEmpty());
    QFile file{path};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(QString::fromUtf8(file.readAll()).count(u"\r\n"_s), 3);
}

TEST(Dialog, DoublesTheSelectedRows)
{
    BpmAnalyzerResults dialog{nullptr, std::make_shared<AudioLoader>(), {}};
    dialog.model()->setResults({makeResult(u"/m/a.mp3"_s, BpmResult::Status::New, u"64"_s),
                                makeResult(u"/m/b.mp3"_s, BpmResult::Status::New, u"90"_s)});
    dialog.view()->selectRow(0);
    const QString file = dialog.view()->model()->index(0, 1).data().toString();
    dialog.scaleSelectedBpm(2.0F);
    const auto& results = dialog.model()->results();
    const int changed   = file == u"a.mp3"_s ? 0 : 1;
    EXPECT_EQ(results.at(changed).analyzedBpm, changed == 0 ? u"128"_s : u"180"_s);
    EXPECT_EQ(results.at(1 - changed).analyzedBpm, changed == 0 ? u"90"_s : u"64"_s);
}

} // namespace
} // namespace Fooyin::BpmAnalyzer
