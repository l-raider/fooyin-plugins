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

#pragma once

#include "analysis/trackanalyzer.h"
#include "spectrogram/spectrogramdata.h"

#include <core/track.h>

#include <QObject>

#include <list>
#include <memory>
#include <optional>

namespace Fooyin {
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::FakeBitrate {

class SpectrogramGenerator;
class SpectrogramWidget;

/*!
 * Shows a track's spectrogram in a SpectrogramWidget: starts generation,
 * streams columns into the widget, overlays the detected cutoff and keeps
 * the last few spectrograms in an LRU cache.
 */
class SpectrogramController : public QObject
{
    Q_OBJECT

public:
    static constexpr std::size_t CacheSize = 4;

    SpectrogramController(std::shared_ptr<AudioLoader> audioLoader, SpectrogramWidget* widget,
                          QObject* parent = nullptr);
    ~SpectrogramController() override;

    /*!
     * Displays @p track. With @p known, its cutoff is overlaid immediately;
     * otherwise the generator's own analysis is used once finished.
     */
    void show(const Track& track, const SpectrogramParams& params, const AnalysisOptions& analysis,
              std::optional<AnalysisResult> known = {});
    void clear(const QString& message);

    [[nodiscard]] bool isGenerating() const;
    [[nodiscard]] std::optional<AnalysisResult> currentAnalysis() const;
    [[nodiscard]] SpectrogramGenerator* generator() const;

signals:
    void progressChanged(int percent);
    void analysisReady(const Fooyin::FakeBitrate::AnalysisResult& analysis);
    void generationFinished(const QString& error);

private:
    struct CacheEntry
    {
        QString key;
        AnalysisOptions options;
        std::shared_ptr<SpectrogramData> data;
        std::optional<AnalysisResult> analysis;
    };

    void onStarted(uint64_t request, int sampleRate, int fftSize, int columns, double durationSeconds);
    void onColumns(uint64_t request, int firstColumn, const QByteArray& packed);
    void onFinished(uint64_t request, const QString& error, const AnalysisResult& analysis);
    void applyAnalysis(const AnalysisResult& analysis);
    void cancelRequest();
    [[nodiscard]] static QString cacheKey(const Track& track, const SpectrogramParams& params);

    SpectrogramWidget* m_widget;
    std::unique_ptr<SpectrogramGenerator> m_generator;
    std::list<CacheEntry> m_cache;
    QString m_currentKey;
    AnalysisOptions m_currentOptions;
    uint64_t m_request{0};
    std::shared_ptr<SpectrogramData> m_data;
    std::optional<AnalysisResult> m_known;
    std::optional<AnalysisResult> m_analysis;
    bool m_generating{false};
};

} // namespace Fooyin::FakeBitrate
