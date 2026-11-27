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

#include "spectrogramgenerator.h"

#include "scan/cancellation.h"
#include "scan/fakebitrateworker.h"
#include "scan/trackpcmreader.h"

#include <core/engine/audiobuffer.h>
#include <core/engine/audioconverter.h>

#include <QtConcurrent/QtConcurrentRun>

#include <chrono>

namespace Fooyin::FakeBitrate {

namespace {
constexpr auto EmitInterval = std::chrono::milliseconds{100};
} // namespace

SpectrogramGenerator::SpectrogramGenerator(std::shared_ptr<AudioLoader> audioLoader, QObject* parent)
    : QObject{parent}
    , m_audioLoader{std::move(audioLoader)}
{
    qRegisterMetaType<AnalysisResult>();
    m_pool.setMaxThreadCount(1);
}

SpectrogramGenerator::~SpectrogramGenerator()
{
    cancel();
    m_pool.waitForDone();
}

uint64_t SpectrogramGenerator::generate(const Track& track, const SpectrogramParams& params,
                                        const AnalysisOptions& analysis)
{
    cancel();
    const uint64_t request = ++m_request;
    m_token                = std::make_shared<CancellationToken>();
    QtConcurrent::run(&m_pool, [this, request, track, params, analysis, token = m_token]() {
        run(request, track, params, analysis, token);
    });
    return request;
}

void SpectrogramGenerator::cancel()
{
    if(m_token) {
        m_token->cancel();
        m_token.reset();
    }
}

uint64_t SpectrogramGenerator::currentRequest() const
{
    return m_request.load();
}

void SpectrogramGenerator::waitForDone()
{
    m_pool.waitForDone();
}

void SpectrogramGenerator::run(uint64_t request, const Track& track, const SpectrogramParams& params,
                               const AnalysisOptions& analysis, const std::shared_ptr<CancellationToken>& token)
{
    // Signals are emitted through queued functors with `this` as context, so
    // they are dropped if the generator is destroyed (the destructor waits
    // for this function to return).
    const auto finish = [this, request](const QString& error, const AnalysisResult& result = {}) {
        QMetaObject::invokeMethod(
            this, [this, request, error, result]() { emit finished(request, error, result); }, Qt::QueuedConnection);
    };

    TrackPcmReader reader{m_audioLoader, *token};
    const auto format = reader.open(track);
    if(!format) {
        finish(format.error().message);
        return;
    }

    const auto totalFrames = static_cast<uint64_t>(track.duration()) * static_cast<uint64_t>(format->sampleRate()) / 1000;
    SpectrogramBuilder builder{format->sampleRate(), format->channelCount(), totalFrames, params};
    if(!builder.isValid()) {
        finish(tr("Unable to compute a spectrogram for this track (unknown duration or invalid format)."));
        return;
    }

    const StreamInfo stream = streamInfoFor(track, *format);
    TrackAnalyzer analyzer{stream, analysis};

    QMetaObject::invokeMethod(
        this,
        [this, request, rate = format->sampleRate(), fft = params.fftSize, cols = builder.columns(),
         seconds = static_cast<double>(track.duration()) / 1000.0]() {
            emit started(request, rate, fft, cols, seconds);
        },
        Qt::QueuedConnection);

    auto lastEmit = std::chrono::steady_clock::now();
    const auto flush = [&]() {
        int first{0};
        auto packed = builder.takeCompleted(first);
        if(packed.empty()) {
            return;
        }
        QByteArray bytes{reinterpret_cast<const char*>(packed.data()), static_cast<qsizetype>(packed.size())};
        QMetaObject::invokeMethod(
            this, [this, request, first, bytes]() { emit columnsReady(request, first, bytes); }, Qt::QueuedConnection);
        lastEmit = std::chrono::steady_clock::now();
    };

    bool conversionFailed{false};
    const auto read = reader.read([&](const AudioBuffer& buffer) {
        conversionFailed |= !feedBuffer(analyzer, buffer);
        AudioFormat floatFormat = buffer.format();
        floatFormat.setSampleFormat(SampleFormat::F32);
        const AudioBuffer floats = buffer.format().sampleFormat() == SampleFormat::F32 ? buffer
                                                                                       : Audio::convert(buffer, floatFormat);
        if(!floats.isValid()) {
            conversionFailed = true;
            return;
        }
        builder.addInterleaved({reinterpret_cast<const float*>(floats.data()),
                                static_cast<std::size_t>(floats.byteCount()) / sizeof(float)});
        if(std::chrono::steady_clock::now() - lastEmit >= EmitInterval) {
            flush();
        }
    });

    if(!read) {
        if(!read.error().cancelled) {
            finish(read.error().message);
        }
        return;
    }
    if(conversionFailed) {
        finish(tr("Audio format conversion failed"));
        return;
    }

    builder.finish();
    flush();
    finish({}, analyzer.finish());
}

} // namespace Fooyin::FakeBitrate

#include "moc_spectrogramgenerator.cpp"
