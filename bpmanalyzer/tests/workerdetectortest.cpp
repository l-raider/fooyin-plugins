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

// Every detector through the worker: awkward input never escapes as an
// exception or a made-up tempo, and cancellation stops an analysis promptly.

#include "signalgen.h"
#include "synth.h"
#include "testdecoder.h"

#include "bpmanalyzercancellation.h"
#include "bpmanalyzerdefs.h"
#include "bpmanalyzerworker.h"

#include <core/coresettings.h>

#include <QDir>

#include <gtest/gtest.h>

#include <chrono>
#include <future>
#include <limits>
#include <thread>

using namespace Qt::StringLiterals;

namespace Fooyin::BpmAnalyzer {
void PrintTo(BpmAlgorithm algorithm, std::ostream* os)
{
    *os << algorithmName(algorithm).remove(u' ').remove(u'!').toStdString();
}
} // namespace Fooyin::BpmAnalyzer

namespace Fooyin::BpmAnalyzer::TestSupport {
namespace {

QString dataPath(const QString& name)
{
    const QString dir = QString::fromLatin1(BPMANALYZER_TEST_BINARY_DIR) + u"/data"_s;
    QDir{}.mkpath(dir);
    return dir + u'/' + name;
}

void useAlgorithm(BpmAlgorithm algorithm, int sampleLength = 60)
{
    FySettings settings;
    settings.setValue(QLatin1String{SettingAlgorithm}, static_cast<int>(algorithm));
    settings.setValue(QLatin1String{SettingAnalysisSampleLength}, sampleLength);
    settings.setValue(QLatin1String{SettingSkipExisting}, false);
    settings.setValue(QLatin1String{SettingBpmPrecision}, 2);
    settings.sync();
}

QString writeFloat(const QString& name, int rate, int channels, const std::vector<float>& interleaved)
{
    const QString path = dataPath(name);
    EXPECT_TRUE(writeRawFile<float>(path, rate, channels, SampleFormat::F32, interleaved));
    return path;
}

BpmResult analyse(const QString& path, uint64_t durationMs)
{
    BpmAnalyzerWorker worker{makeTestLoader()};
    CancellationToken token;
    return worker.computeBpm(makeTrack(path, durationMs), token);
}

class WorkerDetectorTest : public ::testing::TestWithParam<BpmAlgorithm>
{
protected:
    void SetUp() override
    {
        useAlgorithm(GetParam());
    }
    void TearDown() override
    {
        useAlgorithm(DefaultAlgorithm);
    }

    [[nodiscard]] std::string tag() const
    {
        return algorithmName(GetParam()).remove(u' ').remove(u'!').toStdString();
    }
};

//! The result is an error or a tempo inside the reported range, never a made-up value.
void expectSane(const BpmResult& result, const std::string& what)
{
    if(result.status == BpmResult::Status::Error) {
        EXPECT_TRUE(result.analyzedBpm.isEmpty()) << what;
        EXPECT_FALSE(result.errorString.isEmpty()) << what;
        return;
    }
    bool ok{false};
    const double bpm = result.analyzedBpm.toDouble(&ok);
    EXPECT_TRUE(ok && std::isfinite(bpm) && bpm >= 45.0 && bpm <= 190.0) << what << ": " << result.analyzedBpm.toStdString();
}

TEST_P(WorkerDetectorTest, FindsTheLoopsTempo)
{
    const auto loop    = synthLoopFloat(44100, 30LL * 44100, 12000);
    const auto result  = analyse(writeFloat(u"loop_"_s + QString::fromStdString(tag()) + u".fbraw"_s, 44100, 2,
                                           interleave(loop, 2)),
                                 30000);
    ASSERT_NE(result.status, BpmResult::Status::Error) << result.errorString.toStdString();
    ASSERT_TRUE(result.algorithm.has_value());
    EXPECT_EQ(*result.algorithm, GetParam());
    const double bpm = result.analyzedBpm.toDouble();
    // SoundTouch may halve it.
    EXPECT_TRUE(std::abs(bpm - 120.0) <= 2.0 || std::abs(bpm - 60.0) <= 1.0) << bpm;
}

TEST_P(WorkerDetectorTest, AwkwardInputGivesAnErrorOrATempo)
{
    const std::string name = tag();
    // Silence, under a second, NaN and Inf, 8 channels, 8 and 192 kHz.
    expectSane(analyse(writeFloat(u"silence_%1.fbraw"_s.arg(QString::fromStdString(name)), 44100, 1,
                                  std::vector<float>(44100 * 20, 0.0F)),
                       20000),
               "silence");
    const auto silence = analyse(dataPath(u"silence_%1.fbraw"_s.arg(QString::fromStdString(name))), 20000);
    EXPECT_EQ(silence.status, BpmResult::Status::Error) << "silence";

    expectSane(analyse(writeFloat(u"short_%1.fbraw"_s.arg(QString::fromStdString(name)), 44100, 2,
                                  interleave(clicks(44100, 0.8, 120.0), 2)),
                       800),
               "0.8 s");

    auto poisoned = synthLoopFloat(48000, 20LL * 48000, 12000);
    for(std::size_t i{0}; i < poisoned.size(); i += 1009) {
        poisoned[i] = i % 2 ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity();
    }
    const auto nan = analyse(writeFloat(u"nan_%1.fbraw"_s.arg(QString::fromStdString(name)), 48000, 1, poisoned), 20000);
    expectSane(nan, "NaN/Inf");

    expectSane(analyse(writeFloat(u"eight_%1.fbraw"_s.arg(QString::fromStdString(name)), 44100, 8,
                                  interleave(synthLoopFloat(44100, 15LL * 44100, 12000), 8)),
                       15000),
               "8 channels");
    expectSane(analyse(writeFloat(u"low_%1.fbraw"_s.arg(QString::fromStdString(name)), 8000, 1,
                                  synthLoopFloat(8000, 15LL * 8000, 12000)),
                       15000),
               "8 kHz");
    expectSane(analyse(writeFloat(u"high_%1.fbraw"_s.arg(QString::fromStdString(name)), 192000, 2,
                                  interleave(synthLoopFloat(192000, 15LL * 192000, 12000), 2)),
                       15000),
               "192 kHz");
}

TEST_P(WorkerDetectorTest, CancellingMidAnalysisStopsPromptly)
{
    useAlgorithm(GetParam(), 120);
    const QString path = writeFloat(u"long_%1.fbraw"_s.arg(QString::fromStdString(tag())), 44100, 2,
                                    interleave(synthLoopFloat(44100, 120LL * 44100, 12000), 2));
    BpmAnalyzerWorker worker{makeTestLoader()};
    CancellationToken token;
    auto future = std::async(std::launch::async, [&] { return worker.computeBpm(makeTrack(path, 120000), token); });

    // Let the decoding finish and the analysis start (Beat This!: well into
    // its first pass), then cancel.
    std::this_thread::sleep_for(std::chrono::milliseconds{700});
    const auto cancelled = std::chrono::steady_clock::now();
    token.cancel();
    ASSERT_EQ(future.wait_for(std::chrono::seconds{10}), std::future_status::ready);
    const auto latency = std::chrono::steady_clock::now() - cancelled;
    const BpmResult result = future.get();
    // Wall-clock, so loose enough for a loaded parallel CTest run; running the
    // 120 s Beat This! analysis to completion would take about 3.6 s.
    EXPECT_LT(latency, std::chrono::milliseconds{1000});
    if(result.status == BpmResult::Status::Error) {
        EXPECT_EQ(result.errorString, u"Cancelled"_s);
    } // a fast detector may have finished before the cancel
}

INSTANTIATE_TEST_SUITE_P(All, WorkerDetectorTest,
                         ::testing::Values(BpmAlgorithm::SoundTouch, BpmAlgorithm::QueenMary, BpmAlgorithm::BeatThis),
                         [](const ::testing::TestParamInfo<BpmAlgorithm>& info) {
                             return algorithmName(info.param).remove(u' ').remove(u'!').toStdString();
                         });

} // namespace
} // namespace Fooyin::BpmAnalyzer::TestSupport
