/*
 * Fooyin Genre Tagger Plugin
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

// Prints the model scores of audio files, to choose the minimum scores with.
//
//   genretagger_bench [--threads N] MODEL_DIRECTORY FILE...
//
// Decodes each file with ffmpeg at its native rate, four at a time, and runs
// the models as the plugin does. Prints one JSON object per file and line:
// {"file": …, "styles": [400 scores], "moods": [5 scores]} or, after a
// problem, {"file": …, "error": …}. genretagger_score.py compares the output
// with annotations. Time and memory go to stderr.

#include "analysis/effnetclassifier.h"
#include "analysis/scoreaverage.h"
#include "audio/patchextractor.h"
#include "genre/genres.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QThread>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <exception>
#include <mutex>
#include <print>
#include <thread>
#include <utility>

#include <sys/resource.h>

using namespace Fooyin::GenreTagger;
using namespace Qt::StringLiterals;

namespace {

//! Sample rate and channel count of the first audio stream; zero when unreadable.
std::pair<int, int> probe(const QString& path)
{
    QProcess ffprobe;
    ffprobe.start(u"ffprobe"_s, {u"-v"_s, u"error"_s, u"-select_streams"_s, u"a:0"_s, u"-show_entries"_s,
                                 u"stream=sample_rate,channels"_s, u"-of"_s, u"csv=p=0"_s, path});
    if(!ffprobe.waitForFinished(-1) || ffprobe.exitStatus() != QProcess::NormalExit || ffprobe.exitCode() != 0) {
        return {};
    }
    const QStringList fields
        = QString::fromUtf8(ffprobe.readAllStandardOutput()).split(u'\n').constFirst().split(u',');
    return {fields.value(0).toInt(), fields.value(1).toInt()};
}

QJsonArray toJson(const std::vector<float>& values)
{
    QJsonArray array;
    for(const float value : values) {
        array.append(std::round(static_cast<double>(value) * 1e5) / 1e5);
    }
    return array;
}

QJsonObject analyse(const QString& path, Classifier& classifier)
{
    QJsonObject result{{u"file"_s, path}};
    const auto [sampleRate, channels] = probe(path);
    if(sampleRate <= 0 || channels <= 0) {
        result[u"error"_s] = u"cannot be decoded"_s;
        return result;
    }
    QProcess ffmpeg;
    // At the native rate and channel count: mixing and resampling are the plugin's.
    ffmpeg.start(u"ffmpeg"_s, {u"-v"_s, u"error"_s, u"-nostdin"_s, u"-i"_s, path, u"-map"_s, u"0:a:0"_s, u"-f"_s, u"f32le"_s, u"-"_s});
    if(!ffmpeg.waitForStarted()) {
        result[u"error"_s] = ffmpeg.errorString();
        return result;
    }

    ScoreAverage average;
    std::vector<float> patches;
    const auto classify = [&] {
        average.add(patches, classifier.classify(patches, true));
        patches.clear();
    };
    PatchExtractor extractor{sampleRate, [&](std::span<const float> patch) {
                                 patches.insert(patches.end(), patch.begin(), patch.end());
                                 if(patches.size() >= 64 * PatchSize) {
                                     classify();
                                 }
                             }};
    QByteArray pending;
    while(ffmpeg.bytesAvailable() > 0 || ffmpeg.waitForReadyRead(-1)) {
        pending += ffmpeg.readAll();
        const qsizetype frameBytes = channels * static_cast<qsizetype>(sizeof(float));
        std::vector<float> samples(static_cast<size_t>(pending.size() / frameBytes * channels));
        std::memcpy(samples.data(), pending.constData(), samples.size() * sizeof(float));
        pending.remove(0, static_cast<qsizetype>(samples.size() * sizeof(float)));
        extractor.addSamples(samples, channels);
    }
    ffmpeg.waitForFinished(-1);
    if(ffmpeg.exitStatus() != QProcess::NormalExit || ffmpeg.exitCode() != 0 || !pending.isEmpty()) {
        result[u"error"_s] = u"audio decoding failed"_s;
        return result;
    }
    extractor.finish();
    classify();
    if(!average.hasSound()) {
        result[u"error"_s] = u"too short or silent"_s;
        return result;
    }
    const PatchScores scores = average.result();
    result[u"styles"_s]      = toJson(withJamendoTags(scores.styles, scores.tags));
    result[u"moods"_s]       = toJson(scores.moods);
    return result;
}

} // namespace

int main(int argc, char** argv)
{
    const QCoreApplication app{argc, argv};
    QStringList arguments = QCoreApplication::arguments().mid(1);
    int threads           = QThread::idealThreadCount();
    if(arguments.size() >= 2 && arguments.first() == u"--threads"_s) {
        threads = std::max(1, arguments.value(1).toInt());
        arguments.remove(0, 2);
    }
    if(arguments.size() < 2) {
        std::println(stderr, "usage: genretagger_bench [--threads N] MODEL_DIRECTORY FILE...");
        return 2;
    }
    EffnetClassifier classifier{arguments.takeFirst(), threads};

    const auto start = std::chrono::steady_clock::now();
    std::atomic<qsizetype> next{0};
    std::mutex output;
    {
        std::vector<std::jthread> workers;
        for(int i{0}; i < 4; ++i) {
            workers.emplace_back([&] {
                for(qsizetype index = next++; index < arguments.size(); index = next++) {
                    QJsonObject result;
                    try {
                        result = analyse(arguments.at(index), classifier);
                    }
                    catch(const std::exception& error) {
                        result = {{u"file"_s, arguments.at(index)}, {u"error"_s, QString::fromUtf8(error.what())}};
                    }
                    const std::scoped_lock lock{output};
                    std::println("{}", QJsonDocument{result}.toJson(QJsonDocument::Compact).toStdString());
                }
            });
        }
    }
    const std::chrono::duration<double> wall = std::chrono::steady_clock::now() - start;
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    std::println(stderr, "{} files in {:.1f} s, peak memory {:.0f} MB, {} model thread(s)", arguments.size(), wall.count(),
                 static_cast<double>(usage.ru_maxrss) / 1024.0, threads);
    return 0;
}
