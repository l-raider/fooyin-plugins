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

#include "spectrogramcontroller.h"

#include "spectrogram/spectrogramgenerator.h"
#include "spectrogram/spectrogramwidget.h"
#include "ui/verdicttext.h"

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {

SpectrogramController::SpectrogramController(std::shared_ptr<AudioLoader> audioLoader, SpectrogramWidget* widget,
                                             QObject* parent)
    : QObject{parent}
    , m_widget{widget}
    , m_generator{std::make_unique<SpectrogramGenerator>(std::move(audioLoader))}
{
    QObject::connect(m_generator.get(), &SpectrogramGenerator::started, this, &SpectrogramController::onStarted);
    QObject::connect(m_generator.get(), &SpectrogramGenerator::columnsReady, this, &SpectrogramController::onColumns);
    QObject::connect(m_generator.get(), &SpectrogramGenerator::finished, this, &SpectrogramController::onFinished);
}

SpectrogramController::~SpectrogramController() = default;

QString SpectrogramController::cacheKey(const Track& track, const SpectrogramParams& params)
{
    return u"%1|%2|%3|%4|%5|%6"_s.arg(track.uniqueFilepath())
        .arg(track.offset())
        .arg(params.fftSize)
        .arg(std::to_underlying(params.window))
        .arg(std::to_underlying(params.channel))
        .arg(params.columns);
}

void SpectrogramController::show(const Track& track, const SpectrogramParams& params,
                                 const AnalysisOptions& analysis, std::optional<AnalysisResult> known)
{
    const QString key = cacheKey(track, params);
    m_known           = std::move(known);

    // The spectrogram depends on the key alone, its analysis on the options too.
    if(key == m_currentKey && analysis == m_currentOptions && (m_generating || m_data)) {
        if(const auto analysisToShow = currentAnalysis()) {
            applyAnalysis(*analysisToShow);
        }
        return;
    }

    m_currentKey     = key;
    m_currentOptions = analysis;
    m_analysis.reset();
    m_widget->setCutoff({}, {});

    const auto matches = [&](const CacheEntry& entry) { return entry.key == key && entry.options == analysis; };
    if(const auto it = std::ranges::find_if(m_cache, matches); it != m_cache.end()) {
        cancelRequest();
        m_cache.splice(m_cache.begin(), m_cache, it);
        m_data     = it->data;
        m_analysis = it->analysis;
        m_widget->setData(m_data);
        m_widget->setMessage({});
        if(const auto analysisToShow = currentAnalysis()) {
            applyAnalysis(*analysisToShow);
        }
        emit progressChanged(100);
        emit generationFinished({});
        return;
    }

    m_data.reset();
    m_widget->setData(nullptr);
    m_widget->setMessage(tr("Generating spectrogram…"));
    m_generating = true;
    m_request    = m_generator->generate(track, params, analysis);
    emit progressChanged(0);
}

void SpectrogramController::cancelRequest()
{
    // Cancelling does not recall signals the worker already queued (or posts
    // before it notices): forget the id so the handlers drop them. Ids start at 1.
    m_generator->cancel();
    m_generating = false;
    m_request    = 0;
}

void SpectrogramController::clear(const QString& message)
{
    cancelRequest();
    m_currentKey.clear();
    m_data.reset();
    m_known.reset();
    m_analysis.reset();
    m_widget->setData(nullptr);
    m_widget->setCutoff({}, {});
    m_widget->setHeader({}, {});
    m_widget->setMessage(message);
}

bool SpectrogramController::isGenerating() const
{
    return m_generating;
}

std::optional<AnalysisResult> SpectrogramController::currentAnalysis() const
{
    return m_known ? m_known : m_analysis;
}

SpectrogramGenerator* SpectrogramController::generator() const
{
    return m_generator.get();
}

void SpectrogramController::onStarted(uint64_t request, int sampleRate, int fftSize, int columns,
                                      double durationSeconds)
{
    if(request != m_request) {
        return;
    }
    m_data = std::make_shared<SpectrogramData>(sampleRate, fftSize, columns, durationSeconds);
    m_widget->setData(m_data);
    if(m_known) {
        applyAnalysis(*m_known);
    }
}

void SpectrogramController::onColumns(uint64_t request, int firstColumn, const QByteArray& packed)
{
    if(request != m_request || !m_data) {
        return;
    }
    m_data->setColumns(firstColumn, {reinterpret_cast<const uint8_t*>(packed.constData()),
                                     static_cast<std::size_t>(packed.size())});
    m_widget->notifyDataChanged();
    emit progressChanged(m_data->columns() > 0 ? m_data->readyColumns() * 100 / m_data->columns() : 0);
}

void SpectrogramController::onFinished(uint64_t request, const QString& error, const AnalysisResult& analysis)
{
    if(request != m_request) {
        return;
    }
    m_generating = false;

    if(!error.isEmpty()) {
        m_data.reset();
        m_widget->setData(nullptr);
        m_widget->setMessage(error);
        emit generationFinished(error);
        return;
    }

    m_analysis = analysis;
    if(!m_known) {
        applyAnalysis(analysis);
    }
    emit analysisReady(analysis);

    if(m_data) {
        std::erase_if(m_cache, [this](const CacheEntry& entry) { return entry.key == m_currentKey; });
        m_cache.push_front({.key = m_currentKey, .options = m_currentOptions, .data = m_data, .analysis = analysis});
        if(m_cache.size() > CacheSize) {
            m_cache.pop_back();
        }
    }
    m_widget->setMessage({});
    m_widget->notifyDataChanged();
    emit progressChanged(100);
    emit generationFinished({});
}

void SpectrogramController::applyAnalysis(const AnalysisResult& analysis)
{
    m_widget->setCutoff(analysis.cutoffHz, cutoffLabel(analysis));
}

} // namespace Fooyin::FakeBitrate

#include "moc_spectrogramcontroller.cpp"
