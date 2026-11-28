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

// Tempo benchmark for the detectors.
//
//   bpmanalyzer_bench [--algorithm soundtouch|queenmary|beatthis|all] [--length SECONDS] [--beats] FILE...
//
// Decodes the first SECONDS (default 60, the plugin's default analysis
// length; 0 = whole file) of each file with ffmpeg at its native rate and
// channel count, runs each detector on it and prints one tab-separated line
// per file and detector: file, algorithm, raw BPM ("-" for none), beat
// count, CPU seconds of the detector, status. The plugin's 45-190 BPM range
// is not applied. Independent of fooyin's decoders.

#include "benchdecode.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <ctime>
#include <exception>
#include <print>

using namespace Fooyin::BpmAnalyzer;
using namespace Qt::StringLiterals;

namespace {

struct Pcm
{
    int sampleRate{0};
    int channels{0};
    std::vector<float> samples;
};

std::optional<std::pair<int, int>> probe(const QString& path)
{
    QProcess ffprobe;
    ffprobe.start(u"ffprobe"_s, {u"-v"_s, u"error"_s, u"-select_streams"_s, u"a:0"_s, u"-show_entries"_s,
                                 u"stream=sample_rate,channels"_s, u"-of"_s, u"json"_s, path});
    if(!ffprobe.waitForFinished(-1) || ffprobe.exitCode() != 0) {
        return {};
    }
    const QJsonArray streams = QJsonDocument::fromJson(ffprobe.readAllStandardOutput()).object().value(u"streams"_s).toArray();
    if(streams.isEmpty()) {
        return {};
    }
    const QJsonObject stream = streams.first().toObject();
    const int rate           = stream.value(u"sample_rate"_s).toString().toInt();
    const int channels       = stream.value(u"channels"_s).toInt();
    if(rate <= 0 || channels <= 0) {
        return {};
    }
    return std::pair{rate, channels};
}

std::optional<Pcm> decode(const QString& path, double seconds)
{
    const auto format = probe(path);
    if(!format) {
        return {};
    }
    Pcm pcm{.sampleRate = format->first, .channels = format->second, .samples = {}};

    QStringList args{u"-v"_s, u"error"_s, u"-i"_s, path};
    if(seconds > 0.0) {
        args << u"-t"_s << QString::number(seconds, 'f', 3);
    }
    args << u"-f"_s << u"f32le"_s << u"-c:a"_s << u"pcm_f32le"_s << u"-"_s;
    QProcess ffmpeg;
    ffmpeg.start(u"ffmpeg"_s, args);
    if(!ffmpeg.waitForStarted()) {
        return {};
    }
    Bench::PcmFramer framer{pcm.channels};
    while(ffmpeg.waitForReadyRead(-1) || ffmpeg.bytesAvailable() > 0) {
        const auto frames = framer.push(ffmpeg.readAll());
        pcm.samples.insert(pcm.samples.end(), frames.begin(), frames.end());
        if(ffmpeg.state() == QProcess::NotRunning && ffmpeg.bytesAvailable() == 0) {
            break;
        }
    }
    ffmpeg.waitForFinished(-1);
    if(ffmpeg.exitCode() != 0) {
        return {};
    }
    return pcm;
}

double threadCpuSeconds()
{
    timespec now{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return static_cast<double>(now.tv_sec) + static_cast<double>(now.tv_nsec) * 1e-9;
}

} // namespace

int main(int argc, char** argv)
{
    const QCoreApplication app{argc, argv};
    QStringList args = QCoreApplication::arguments().mid(1);

    std::vector<BpmAlgorithm> algorithms = Bench::algorithmsFromName(u"all"_s);
    double length{60.0};
    bool printBeats{false};
    while(!args.isEmpty() && args.front().startsWith(u"--"_s)) {
        const QString flag = args.takeFirst();
        if(flag == u"--algorithm"_s && !args.isEmpty()) {
            algorithms = Bench::algorithmsFromName(args.takeFirst());
            if(algorithms.empty()) {
                std::println(stderr, "unknown algorithm");
                return 2;
            }
        }
        else if(flag == u"--length"_s && !args.isEmpty()) {
            length = args.takeFirst().toDouble();
        }
        else if(flag == u"--beats"_s) {
            printBeats = true;
        }
        else {
            std::println(stderr, "unknown option {}", flag.toStdString());
            return 2;
        }
    }

    std::println("file\talgorithm\tbpm\tbeats\tcpu_s\tstatus");
    for(const QString& path : args) {
        const std::string name = path.toStdString();
        const auto pcm         = decode(path, length);
        if(!pcm) {
            std::println("{}\t-\t-\t0\t0\tdecode error", name);
            continue;
        }
        for(const BpmAlgorithm algorithm : algorithms) {
            const std::string algo = algorithmName(algorithm).toStdString();
            std::optional<double> bpm;
            std::vector<double> beats;
            std::string status{"ok"};
            const double start = threadCpuSeconds();
            try {
                const auto detector = makeDetector(algorithm, pcm->sampleRate, pcm->channels);
                // Decoder-sized blocks, as in the plugin.
                const std::size_t block = 16384 * static_cast<std::size_t>(pcm->channels);
                const std::span<const float> all{pcm->samples};
                for(std::size_t pos{0}; pos < all.size(); pos += block) {
                    detector->addSamples(all.subspan(pos, std::min(block, all.size() - pos)));
                }
                bpm   = detector->finish();
                beats = detector->beats();
                if(!bpm) {
                    status = "no tempo";
                }
            }
            catch(const std::exception& error) {
                status = std::string{"error: "} + error.what();
            }
            const double cpu = threadCpuSeconds() - start;
            std::println("{}\t{}\t{}\t{}\t{:.3f}\t{}", name, algo, bpm ? std::format("{:.3f}", *bpm) : std::string{"-"},
                         beats.size(), cpu, status);
            if(printBeats) {
                std::string line{"#beats"};
                for(const double beat : beats) {
                    line += std::format(" {:.3f}", beat);
                }
                std::println("{}", line);
            }
            std::fflush(stdout);
        }
    }
    return 0;
}
