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

#include "scan/fakebitratescanner.h"
#include "signalgen.h"
#include "testdecoder.h"

#include <gtest/gtest.h>

#include <QSignalSpy>
#include <QTemporaryDir>

#include <map>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {
namespace {

using namespace TestSupport;

constexpr int Rate = 44100;

class ScannerTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        s_dir = std::make_unique<QTemporaryDir>();
        // Alternate transcodes and genuine tracks.
        for(int i{0}; i < 8; ++i) {
            const auto shape = i % 2 == 0 ? Gen::brickwall(16620.0) : Gen::fullBand();
            const auto mono  = Gen::shapedNoise(Rate, 12.0, shape, 100 + static_cast<uint32_t>(i));
            const QString path = s_dir->filePath(u"t%1.fbraw"_s.arg(i));
            const auto pcm     = toS16(Gen::toStereo(mono));
            ASSERT_TRUE(writeRawFile<int16_t>(path, Rate, 2, SampleFormat::S16, pcm));
            s_tracks.push_back(makeTrack(path, 12000));
        }
    }

    static void TearDownTestSuite()
    {
        s_tracks.clear();
        s_dir.reset();
    }

    static std::map<QString, LosslessVerdict> scan(int threads)
    {
        FakeBitrateScanner scanner{makeTestLoader()};
        QSignalSpy finished{&scanner, &FakeBitrateScanner::scanFinished};
        std::map<QString, LosslessVerdict> verdicts;
        QObject::connect(&scanner, &FakeBitrateScanner::trackScanned, [&](const TrackResult& result) {
            verdicts[result.track.filepath()] = result.analysis.verdict;
        });
        scanner.scanTracks(s_tracks, ScanOptions{}, threads);
        EXPECT_EQ(scanner.threadCount(), threads);
        EXPECT_TRUE(finished.wait(60000));
        EXPECT_FALSE(scanner.isRunning());
        return verdicts;
    }

    static inline std::unique_ptr<QTemporaryDir> s_dir;
    static inline TrackList s_tracks;
};

TEST_F(ScannerTest, ResultsIndependentOfThreadCount)
{
    const auto single = scan(1);
    ASSERT_EQ(single.size(), s_tracks.size());
    for(std::size_t i{0}; i < s_tracks.size(); ++i) {
        const auto expected = i % 2 == 0 ? LosslessVerdict::LikelyTranscode : LosslessVerdict::Genuine;
        EXPECT_EQ(single.at(s_tracks[i].filepath()), expected) << i;
    }
    EXPECT_EQ(scan(4), single);
    EXPECT_EQ(scan(8), single);
}

TEST_F(ScannerTest, CloseCancelsPromptly)
{
    FakeBitrateScanner scanner{makeTestLoader()};
    QSignalSpy finished{&scanner, &FakeBitrateScanner::scanFinished};
    int cancelled{0};
    int analysed{0};
    QObject::connect(&scanner, &FakeBitrateScanner::trackScanned, [&](const TrackResult& result) {
        cancelled += result.status == TrackResult::Status::Cancelled ? 1 : 0;
        analysed += result.status == TrackResult::Status::Analysed ? 1 : 0;
    });

    TrackList many;
    for(int i{0}; i < 10; ++i) {
        many.insert(many.end(), s_tracks.begin(), s_tracks.end());
    }
    scanner.scanTracks(many, ScanOptions{}, 2);
    scanner.close();
    EXPECT_TRUE(finished.wait(30000));
    EXPECT_LT(analysed, static_cast<int>(many.size()));
}

TEST_F(ScannerTest, DestroyWhileRunningIsSafe)
{
    auto scanner = std::make_unique<FakeBitrateScanner>(makeTestLoader());
    scanner->scanTracks(s_tracks, ScanOptions{}, 4);
    scanner.reset();  // cancels and waits for the workers
    EXPECT_EQ(RawTestDecoder::instances.load(), 0);
}

TEST_F(ScannerTest, ThreadCountIsAtLeastOne)
{
    FakeBitrateScanner scanner{makeTestLoader()};
    QSignalSpy finished{&scanner, &FakeBitrateScanner::scanFinished};
    scanner.scanTracks({}, ScanOptions{}, 0);
    EXPECT_EQ(scanner.threadCount(), 1);
    EXPECT_TRUE(finished.wait(5000) || finished.count() == 1);
}

} // namespace
} // namespace Fooyin::FakeBitrate
