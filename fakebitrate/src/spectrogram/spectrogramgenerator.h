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

#include <QByteArray>
#include <QObject>
#include <QThreadPool>

#include <atomic>
#include <memory>

namespace Fooyin {
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::FakeBitrate {

class CancellationToken;

/*!
 * Computes a whole-track spectrogram in the background.
 *
 * One request runs at a time on a private single-thread pool; a new
 * generate() cancels the previous request (its decoder is aborted) and stale
 * signals are filtered by request id. The same decode pass also runs the
 * analyser, so the viewer can overlay the detected cutoff.
 */
class SpectrogramGenerator : public QObject
{
    Q_OBJECT

public:
    explicit SpectrogramGenerator(std::shared_ptr<AudioLoader> audioLoader, QObject* parent = nullptr);
    ~SpectrogramGenerator() override;

    //! Starts a request and returns its id; cancels any running request.
    uint64_t generate(const Track& track, const SpectrogramParams& params, const AnalysisOptions& analysis);
    void cancel();

    [[nodiscard]] uint64_t currentRequest() const;
    //! Blocks until the worker is idle (tests and shutdown).
    void waitForDone();

signals:
    void started(uint64_t request, int sampleRate, int fftSize, int columns, double durationSeconds);
    void columnsReady(uint64_t request, int firstColumn, const QByteArray& packed);
    void finished(uint64_t request, const QString& error, const Fooyin::FakeBitrate::AnalysisResult& analysis);

private:
    void run(uint64_t request, const Track& track, const SpectrogramParams& params, const AnalysisOptions& analysis,
             const std::shared_ptr<CancellationToken>& token);

    std::shared_ptr<AudioLoader> m_audioLoader;
    QThreadPool m_pool;
    std::atomic<uint64_t> m_request{0};
    std::shared_ptr<CancellationToken> m_token;
};

} // namespace Fooyin::FakeBitrate

Q_DECLARE_METATYPE(Fooyin::FakeBitrate::AnalysisResult)
