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

// Accuracy benchmark for the analysis core.
//
//   fakebitrate_bench [--sensitivity conservative|balanced|aggressive] [--verbose] FILE...
//
// Decodes each file with ffmpeg (signed 32-bit, native rate and channels),
// runs TrackAnalyzer and prints one line per file. Independent of fooyin's
// decoders, so results can be compared with the plugin's.

#include "analysis/encodertable.h"
#include "analysis/trackanalyzer.h"
#include "benchprobe.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>

#include <cstdio>
#include <print>
#include <vector>

using namespace Fooyin::FakeBitrate;
using namespace Qt::StringLiterals;

namespace {

constexpr std::string_view verdictName(LosslessVerdict verdict)
{
    switch(verdict) {
        case LosslessVerdict::Genuine:         return "Genuine";
        case LosslessVerdict::BandLimited:     return "BandLimited";
        case LosslessVerdict::Uncertain:       return "Uncertain";
        case LosslessVerdict::LikelyTranscode: return "Transcode";
        case LosslessVerdict::FakeBitrate:     return "FakeBitrate";
        case LosslessVerdict::ConsistentLossy: return "Consistent";
        case LosslessVerdict::Inconclusive:    return "Inconclusive";
        case LosslessVerdict::NotChecked:      return "NotChecked";
    }
    std::unreachable();
}

constexpr std::string_view hiresName(HiResVerdict verdict)
{
    switch(verdict) {
        case HiResVerdict::NotApplicable:      return "-";
        case HiResVerdict::Genuine:            return "hires";
        case HiResVerdict::Upsampled:          return "upsampled";
        case HiResVerdict::PaddedBitDepth:     return "padded";
        case HiResVerdict::UpsampledAndPadded: return "ups+pad";
        case HiResVerdict::Limited:            return "limited";
    }
    std::unreachable();
}

std::optional<AnalysisResult> analyseFile(const QString& path, const AnalysisOptions& options)
{
    const auto stream = probeStream(path);
    if(!stream) {
        return {};
    }

    QProcess ffmpeg;
    ffmpeg.start(u"ffmpeg"_s, {u"-v"_s, u"error"_s, u"-i"_s, path, u"-f"_s, u"s32le"_s, u"-c:a"_s, u"pcm_s32le"_s,
                               u"-"_s});
    if(!ffmpeg.waitForStarted()) {
        return {};
    }

    TrackAnalyzer analyzer{*stream, options};
    const qsizetype frameBytes = static_cast<qsizetype>(sizeof(int32_t)) * std::max(1, stream->channels);
    std::vector<float> floats;
    QByteArray pending;
    while(ffmpeg.waitForReadyRead(-1) || ffmpeg.bytesAvailable() > 0) {
        pending += ffmpeg.readAll();
        // Whole frames only: the analyzer drops a trailing partial frame, and
        // pipe reads need not end on a frame (4096 bytes is not a 6-channel frame multiple).
        const qsizetype usable = pending.size() - pending.size() % frameBytes;
        const auto* ints       = reinterpret_cast<const int32_t*>(pending.constData());
        const std::span<const int32_t> samples{ints, static_cast<std::size_t>(usable / 4)};
        floats.resize(samples.size());
        std::ranges::transform(samples, floats.begin(), [](int32_t s) { return static_cast<float>(s) / 2147483648.0F; });
        analyzer.addLeftAligned(samples);
        analyzer.addFloat(floats);
        pending.remove(0, usable);
        if(ffmpeg.state() == QProcess::NotRunning && ffmpeg.bytesAvailable() == 0) {
            break;
        }
    }
    ffmpeg.waitForFinished(-1);
    return analyzer.finish();
}

} // namespace

int main(int argc, char** argv)
{
    const QCoreApplication app{argc, argv};
    QStringList args = QCoreApplication::arguments().mid(1);

    AnalysisOptions options;
    bool verbose{false};
    while(!args.isEmpty() && args.front().startsWith(u"--"_s)) {
        const QString flag = args.takeFirst();
        if(flag == u"--verbose"_s) {
            verbose = true;
        }
        else if(flag == u"--no-grid"_s) {
            options.checkCodecGrid = false;
        }
        else if(flag == u"--no-lossprint"_s) {
            options.useLossprint      = false;
            options.useLossprintLossy = false;
        }
        else if(flag == u"--no-lossprint-lossy"_s) {
            options.useLossprintLossy = false;
        }
        else if(flag == u"--sensitivity"_s && !args.isEmpty()) {
            const QString value = args.takeFirst();
            options.params      = DetectorParams::forSensitivity(value == u"conservative"_s ? Sensitivity::Conservative
                                                                 : value == u"aggressive"_s ? Sensitivity::Aggressive
                                                                                            : Sensitivity::Balanced);
        }
    }

    std::println("{:<46} {:>12} {:>5} {:>8} {:>6} {:>6} {:>6} {:>5} {:>9} {:>5} {:>13} {:>16}  {}", "file",
                 "verdict", "conf", "cutoff", "contr", "step", "floor", "cons", "hires", "grid", "steps", "lossprint",
                 "source");
    for(const QString& path : args) {
        const auto result = analyseFile(path, options);
        const std::string name = QFileInfo{path}.fileName().toStdString();
        if(!result) {
            std::println("{:<46} ERROR", name);
            continue;
        }
        const auto& wall = result->wall;
        const auto& steps = result->gridSteps;
        const auto& model = result->classifier;
        std::println("{:<46} {:>12} {:>5} {:>8} {:>6.1f} {:>6.1f} {:>6.1f} {:>5} {:>9} {:>5} {:>13} {:>16}  {}", name,
                     verdictName(result->verdict), result->confidence,
                     result->cutoffHz ? std::format("{:.0f}", *result->cutoffHz) : std::string{"-"},
                     wall ? wall->contrastDb : 0.0, wall ? wall->stepDb : 0.0, wall ? wall->floorDb : 0.0,
                     result->hasReason(ReasonKind::ConsistentSegments) ? "yes" : "no", hiresName(result->hires),
                     result->gridRatio ? std::format("{:.1f}", *result->gridRatio) : std::string{"-"},
                     steps ? std::format("{} {:.2f}/{:.2f}", codecFamilyName(steps->family), steps->steps.fraction,
                                         steps->steps.baseline)
                           : std::string{"-"},
                     model ? std::format("{:.4f} {}", model->probability, model->encoder) : std::string{"-"},
                     result->sourceEstimate);
        if(verbose) {
            std::println("    extent {:.0f} Hz, hires edge {:.0f} Hz contrast {:.1f} dB, bits {}", result->extentHz,
                         result->contentEdgeHz, result->contentEdgeContrastDb, result->effectiveBits);
            for(const auto& reason : result->reasons) {
                std::println("    reason {} a={:.1f} b={:.1f} c={:.1f} {}", std::to_underlying(reason.kind), reason.a,
                             reason.b, reason.c, reason.text);
            }
        }
        std::fflush(stdout);
    }
    return 0;
}
