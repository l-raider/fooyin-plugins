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

// Key benchmark for the detectors.
//
//   keyanalyzer_bench [--algorithm keyfinder|queenmary] [--length SECONDS] [--threads N] FILE...
//
// Decodes each file with ffmpeg at its native rate and channel count, the
// whole file or its first SECONDS, and streams it into the detector as the
// plugin does. Prints one tab-separated line per file: file, key ("-" for
// none), CPU seconds of the detector, status. The wall time, CPU time and peak
// memory of the whole run, without ffmpeg's, go to stderr. Independent of
// fooyin's decoders. keyanalyzer_score.py compares the output with annotations.

#include "detectors/keydetector.h"

#include <QCoreApplication>
#include <QProcess>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <exception>
#include <mutex>
#include <print>
#include <thread>

#include <sys/resource.h>

using namespace Fooyin::KeyAnalyzer;
using namespace Qt::StringLiterals;

namespace {

double cpuSeconds(clockid_t clock)
{
    timespec now{};
    clock_gettime(clock, &now);
    return static_cast<double>(now.tv_sec) + static_cast<double>(now.tv_nsec) * 1e-9;
}

//! Sample rate and channel count of the first audio stream; zero when unreadable.
std::pair<int, int> probe(const QString& path)
{
    QProcess ffprobe;
    ffprobe.start(u"ffprobe"_s, {u"-v"_s, u"error"_s, u"-select_streams"_s, u"a:0"_s, u"-show_entries"_s,
                                 u"stream=sample_rate,channels"_s, u"-of"_s, u"csv=p=0"_s, path});
    if(!ffprobe.waitForFinished(-1) || ffprobe.exitCode() != 0) {
        return {};
    }
    const QStringList fields = QString::fromUtf8(ffprobe.readAllStandardOutput()).trimmed().split(u',');
    return fields.size() < 2 ? std::pair{0, 0} : std::pair{fields.at(0).toInt(), fields.at(1).toInt()};
}

//! @p text as a TSV field, quoted as in CSV where a tab, quote or line break needs it.
std::string tsvField(const QString& text)
{
    QString field = text;
    if(field.contains(u'\t') || field.contains(u'"') || field.contains(u'\n') || field.contains(u'\r')) {
        field.replace(u"\""_s, u"\"\""_s);
        field = u'"' + field + u'"';
    }
    return field.toStdString();
}

struct Result
{
    std::string key{"-"};
    double cpu{0.0};
    std::string status{"ok"};
};

Result analyse(const QString& path, KeyAlgorithm algorithm, double length)
{
    const auto [sampleRate, channels] = probe(path);
    if(sampleRate <= 0 || channels <= 0) {
        return {.status = "decode error"};
    }

    QStringList args{u"-v"_s, u"error"_s, u"-nostdin"_s, u"-i"_s, path, u"-map"_s, u"0:a:0"_s};
    if(length > 0.0) {
        args << u"-t"_s << QString::number(length, 'f', 3);
    }
    args << u"-f"_s << u"f32le"_s << u"-"_s;
    QProcess ffmpeg;
    // Read only when asked to, so ffmpeg waits for the detector.
    ffmpeg.start(u"ffmpeg"_s, args);
    if(!ffmpeg.waitForStarted()) {
        return {.status = "decode error"};
    }

    Result result;
    try {
        const auto detector   = makeDetector(algorithm, sampleRate, channels);
        const auto frameBytes = static_cast<qsizetype>(sizeof(float)) * channels;
        QByteArray pending;
        const auto feed = [&] {
            pending += ffmpeg.readAll();
            const qsizetype usable = pending.size() / frameBytes * frameBytes;
            if(usable == 0) {
                return;
            }
            std::vector<float> samples(static_cast<std::size_t>(usable) / sizeof(float));
            std::memcpy(samples.data(), pending.constData(), static_cast<std::size_t>(usable));
            pending.remove(0, usable);
            const double start = cpuSeconds(CLOCK_THREAD_CPUTIME_ID);
            detector->addSamples(samples);
            result.cpu += cpuSeconds(CLOCK_THREAD_CPUTIME_ID) - start;
        };
        while(ffmpeg.bytesAvailable() > 0 || ffmpeg.waitForReadyRead(-1)) {
            feed();
        }
        if(ffmpeg.state() != QProcess::NotRunning) {
            ffmpeg.waitForFinished(-1);
        }
        feed();
        if(ffmpeg.exitStatus() != QProcess::NormalExit || ffmpeg.exitCode() != 0) {
            result.status = "decode error";
            return result;
        }
        const double start = cpuSeconds(CLOCK_THREAD_CPUTIME_ID);
        const auto key     = detector->finish();
        result.cpu += cpuSeconds(CLOCK_THREAD_CPUTIME_ID) - start;
        if(key) {
            result.key = keyText(*key, KeyNotation::Traditional).toStdString();
        }
        else {
            result.status = "no key";
        }
    }
    catch(const std::exception& error) {
        ffmpeg.kill();
        ffmpeg.waitForFinished(-1);
        result.status = std::string{"error: "} + error.what();
    }
    return result;
}

} // namespace

int main(int argc, char** argv)
{
    const QCoreApplication app{argc, argv};
    QStringList files = QCoreApplication::arguments().mid(1);

    KeyAlgorithm algorithm{KeyAlgorithm::KeyFinder};
    double length{0.0};
    int threads{1};
    while(!files.isEmpty() && files.front().startsWith(u"--"_s)) {
        const QString flag = files.takeFirst();
        if(flag != u"--algorithm"_s && flag != u"--length"_s && flag != u"--threads"_s) {
            std::println(stderr, "unknown option {}", flag.toStdString());
            return 2;
        }
        const QString value = files.isEmpty() ? QString{} : files.takeFirst();
        bool valid{false};
        if(flag == u"--algorithm"_s) {
            valid     = value == u"keyfinder"_s || value == u"queenmary"_s;
            algorithm = value == u"queenmary"_s ? KeyAlgorithm::QueenMary : KeyAlgorithm::KeyFinder;
        }
        else if(flag == u"--length"_s) {
            length = value.toDouble(&valid);
            valid  = valid && std::isfinite(length) && length >= 0.0;
        }
        else {
            threads = value.toInt(&valid);
            valid   = valid && threads >= 1;
        }
        if(!valid) {
            std::println(stderr, "invalid value for {}: \"{}\"", flag.toStdString(), value.toStdString());
            return 2;
        }
    }

    std::println("file\tkey\tcpu_s\tstatus");
    const auto wallStart  = std::chrono::steady_clock::now();
    const double cpuStart = cpuSeconds(CLOCK_PROCESS_CPUTIME_ID);
    std::atomic<qsizetype> next{0};
    std::mutex output;
    {
        std::vector<std::jthread> workers;
        for(int i{0}; i < threads; ++i) {
            workers.emplace_back([&] {
                for(qsizetype index = next++; index < files.size(); index = next++) {
                    const Result result = analyse(files.at(index), algorithm, length);
                    const std::scoped_lock lock{output};
                    std::println("{}\t{}\t{:.3f}\t{}", tsvField(files.at(index)), result.key, result.cpu,
                                 tsvField(QString::fromStdString(result.status)));
                    std::fflush(stdout);
                }
            });
        }
    }
    const std::chrono::duration<double> wall = std::chrono::steady_clock::now() - wallStart;
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    std::println(stderr, "wall {:.1f} s, CPU {:.1f} s, peak memory {:.0f} MB, {} thread(s)", wall.count(),
                 cpuSeconds(CLOCK_PROCESS_CPUTIME_ID) - cpuStart, static_cast<double>(usage.ru_maxrss) / 1024.0,
                 threads);
    return 0;
}
