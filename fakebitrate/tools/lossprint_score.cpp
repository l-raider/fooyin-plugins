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

// Scores files with the C++ lossprint port, streaming them through the same
// ClipCollector the plugin uses (length estimated from the millisecond
// duration, like fooyin's), and prints one JSON line per file in the format
// of the reference example built from the Rust crate:
//   {"path":..,"p":..,"families":[7],"kbps":..,"encoder":..,"windows":[{"p","families","kbps"}]}
// Floats are printed in shortest round-trip form, like Rust's {:?}.

#include "lossprint/lossprint.h"
#include "lossprint/lossprintfrontend.h"

#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QStringList>

#include <cmath>
#include <cstring>
#include <numbers>
#include <format>
#include <print>
#include <string>
#include <vector>

using namespace Qt::StringLiterals;
using namespace Fooyin::FakeBitrate;

namespace {

struct Decoded
{
    uint32_t sampleRate{0};
    int channels{0};
    double durationSeconds{0.0};
    std::vector<float> interleaved;
};

std::optional<Decoded> decode(const QString& path)
{
    QProcess probe;
    probe.start(u"ffprobe"_s, {u"-v"_s, u"error"_s, u"-select_streams"_s, u"a:0"_s, u"-show_entries"_s,
                               u"stream=sample_rate,channels:format=duration"_s, u"-of"_s,
                               u"default=noprint_wrappers=1"_s, path});
    if(!probe.waitForFinished(60000) || probe.exitCode() != 0) {
        return {};
    }
    Decoded decoded;
    for(const QString& line : QString::fromUtf8(probe.readAllStandardOutput()).split(u'\n')) {
        const auto parts = line.split(u'=');
        if(parts.size() != 2) {
            continue;
        }
        if(parts[0] == u"sample_rate"_s) {
            decoded.sampleRate = parts[1].toUInt();
        }
        else if(parts[0] == u"channels"_s) {
            decoded.channels = parts[1].toInt();
        }
        else if(parts[0] == u"duration"_s) {
            decoded.durationSeconds = parts[1].toDouble();
        }
    }
    QProcess ffmpeg;
    ffmpeg.start(u"ffmpeg"_s, {u"-nostdin"_s, u"-v"_s, u"error"_s, u"-i"_s, path, u"-map"_s, u"0:a:0"_s, u"-f"_s,
                               u"f32le"_s, u"-"_s});
    if(!ffmpeg.waitForFinished(600000) || ffmpeg.exitCode() != 0) {
        return {};
    }
    const QByteArray raw = ffmpeg.readAllStandardOutput();
    decoded.interleaved.resize(static_cast<std::size_t>(raw.size()) / sizeof(float));
    std::memcpy(decoded.interleaved.data(), raw.constData(), decoded.interleaved.size() * sizeof(float));
    return decoded;
}

//! Reference spectrogram with a double-precision FFT (diagnostic only).
std::vector<float> doubleSpectrogram(const Lossprint::Clip& clip, std::size_t frames)
{
    const int nFft  = Lossprint::fftSize(clip.sampleRate);
    const auto plane = static_cast<std::size_t>(Lossprint::Bins) * frames;
    std::vector<float> out(Lossprint::Channels * plane, Lossprint::Silence);
    const std::size_t samples = clip.channels[0].size();
    std::vector<float> mid(samples), side(samples);
    const bool stereo = clip.channels.size() == 2;
    for(std::size_t i{0}; i < samples; ++i) {
        const float l = clip.channels[0][i];
        const float r = stereo ? clip.channels[1][i] : l;
        mid[i]  = stereo ? (l + r) * 0.5F : l;
        side[i] = (l - r) * 0.5F;
    }
    const auto plane1 = [&](bool isShort, const std::vector<float>& sig, float* dst) {
        const int n = isShort ? nFft / 4 : nFft;
        const auto window = Lossprint::periodicHann(n);
        const int bins = isShort ? Lossprint::ShortBins : Lossprint::Bins;
        const int repeat = isShort ? 4 : 1;
        std::vector<double> cosT(n), sinT(n);
        for(int t{0}; t < n; ++t) {
            cosT[t] = std::cos(-2.0 * std::numbers::pi * t / n);
            sinT[t] = std::sin(-2.0 * std::numbers::pi * t / n);
        }
        for(std::size_t f{0}; f < frames; ++f) {
            const std::size_t start = f * static_cast<std::size_t>(nFft / 4);
            for(int k{0}; k < bins; ++k) {
                double re{0.0}, im{0.0};
                for(int t{0}; t < n; ++t) {
                    const double x = static_cast<double>(sig[start + t] * window[t]);
                    const auto idx = static_cast<std::size_t>((static_cast<int64_t>(k) * t) % n);
                    re += x * cosT[idx];
                    im += x * sinT[idx];
                }
                const float level = Lossprint::logMagnitude(std::hypot(static_cast<float>(re), static_cast<float>(im)));
                for(int row{k * repeat}; row < (k + 1) * repeat; ++row) {
                    dst[static_cast<std::size_t>(row) * frames + f] = level;
                }
            }
        }
    };
    plane1(false, mid, out.data());
    plane1(true, mid, out.data() + 2 * plane);
    if(stereo) {
        plane1(false, side, out.data() + plane);
        plane1(true, side, out.data() + 3 * plane);
    }
    return out;
}

std::string floats(std::span<const float> values)
{
    std::string out;
    for(const float value : values) {
        out += (out.empty() ? "" : ",") + std::format("{}", value);
    }
    return out;
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app{argc, argv};
    const Lossprint::Model* model = Lossprint::Model::embedded();
    if(!model) {
        std::println(stderr, "lossprint model failed to load");
        return 1;
    }
    // --check FILE DIR: compare against reference spectrograms DIR/w<i>.f32
    // and run the network on both, isolating frontend from network error.
    if(app.arguments().size() == 4 && app.arguments()[1] == u"--check"_s) {
        const auto decoded = decode(app.arguments()[2]);
        if(!decoded) {
            return 1;
        }
        const auto estimate = static_cast<uint64_t>(decoded->interleaved.size()) / decoded->channels;
        Lossprint::ClipCollector collector{decoded->channels, decoded->sampleRate, estimate};
        collector.add(decoded->interleaved);
        const Lossprint::Transform transform{decoded->sampleRate};
        int index{0};
        for(const auto& clip : collector.clips()) {
            std::vector<std::span<const float>> channels(clip.channels.begin(), clip.channels.end());
            const auto mine = transform.write(channels);
            QFile file{app.arguments()[3] + u"/w%1.f32"_s.arg(index)};
            if(!file.open(QIODevice::ReadOnly)) {
                break;
            }
            const QByteArray raw = file.readAll();
            std::vector<float> theirs(static_cast<std::size_t>(raw.size()) / sizeof(float));
            std::memcpy(theirs.data(), raw.constData(), theirs.size() * sizeof(float));
            double maxDiff{0.0};
            std::size_t differing{0};
            for(std::size_t i{0}; i < std::min(theirs.size(), mine.values.size()); ++i) {
                const double d = std::abs(static_cast<double>(theirs[i]) - mine.values[i]);
                maxDiff        = std::max(maxDiff, d);
                differing += d > 0.0 ? 1 : 0;
            }
            if(qEnvironmentVariableIsSet("LOSSPRINT_DFT") && index == 0) {
                const auto exact = doubleSpectrogram(clip, mine.frames);
                double dRust{0.0}, dMine{0.0};
                for(std::size_t i{0}; i < exact.size(); ++i) {
                    dRust = std::max(dRust, std::abs(static_cast<double>(theirs[i]) - exact[i]));
                    dMine = std::max(dMine, std::abs(static_cast<double>(mine.values[i]) - exact[i]));
                }
                const auto onExact = model->run(exact, mine.frames);
                std::println("   exact DFT: max|rust-exact| {:.3g} max|cpp-exact| {:.3g} p(exact) {}", dRust, dMine,
                             onExact.transcodeProbability);
            }
            const auto onTheirs = model->run(theirs, mine.frames);
            const auto onMine   = model->run(mine.values, mine.frames);
            std::println("w{} sizes {}/{} differing {} ({:.3f}%) max {:.3g} | p(rust spec) {} p(cpp spec) {} | kbps {} {}",
                         index, theirs.size(), mine.values.size(), differing,
                         100.0 * static_cast<double>(differing) / static_cast<double>(theirs.size()), maxDiff,
                         onTheirs.transcodeProbability, onMine.transcodeProbability, onTheirs.bitrateKbps,
                         onMine.bitrateKbps);
            ++index;
        }
        return 0;
    }
    for(const QString& path : app.arguments().mid(1)) {
        const std::string name = path.toStdString();
        const auto decoded     = decode(path);
        if(!decoded) {
            std::println("{{\"path\":\"{}\",\"error\":\"decode failed\"}}", name);
            continue;
        }
        const auto estimate = static_cast<uint64_t>(std::llround(decoded->durationSeconds * 1000.0))
                            * decoded->sampleRate / 1000;
        Lossprint::ClipCollector collector{decoded->channels, decoded->sampleRate, estimate};
        if(!collector.isActive()) {
            std::println("{{\"path\":\"{}\",\"error\":\"unsupported\"}}", name);
            continue;
        }
        // Feed in decoder-sized blocks, like the plugin.
        constexpr std::size_t Block = 4096;
        const auto step             = Block * static_cast<std::size_t>(decoded->channels);
        for(std::size_t i{0}; i < decoded->interleaved.size(); i += step) {
            const std::size_t count = std::min(step, decoded->interleaved.size() - i);
            collector.add(std::span{decoded->interleaved}.subspan(i, count));
        }
        const auto clips = collector.clips();
        std::string windows;
        std::vector<Lossprint::WindowScore> scores;
        for(const auto& clip : clips) {
            const auto one = Lossprint::score(*model, std::span{&clip, 1});
            if(!one) {
                continue;
            }
            scores.push_back({.transcodeProbability = one->transcodeProbability,
                              .familyProbabilities  = one->encoderProbabilities,
                              .bitrateKbps          = one->bitrateKbps});
            windows += std::format("{}{{\"p\":{},\"families\":[{}],\"kbps\":{}}}", windows.empty() ? "" : ",",
                                   one->transcodeProbability, floats(one->encoderProbabilities), one->bitrateKbps);
        }
        if(scores.empty()) {
            std::println("{{\"path\":\"{}\",\"error\":\"too short\"}}", name);
            continue;
        }
        const auto track = Lossprint::pool(scores);
        std::println("{{\"path\":\"{}\",\"p\":{},\"families\":[{}],\"kbps\":{},\"encoder\":\"{}\",\"windows\":[{}]}}",
                     name, track.transcodeProbability, floats(track.encoderProbabilities), track.bitrateKbps,
                     Lossprint::encoderId(track.mostLikelyEncoder().first), windows);
        std::fflush(stdout);
    }
    return 0;
}
