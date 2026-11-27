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

#include "analysis/analysistypes.h"
#include "fakebitratesettings.h"

#include <core/track.h>

#include <QWidget>

#include <memory>
#include <optional>

class QCheckBox;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QSpinBox;

namespace Fooyin {
class AudioLoader;
} // namespace Fooyin

namespace Fooyin::FakeBitrate {

class SpectrogramController;
class SpectrogramWidget;

/*!
 * Standalone Spek-style spectrogram window for one track.
 *
 * Toolbar: channel, FFT size, window, palette, dB range, encoder reference
 * lines, log frequency and PNG export. Choices are persisted. Channel, FFT
 * and window changes regenerate; palette, range and scale only re-render.
 */
class SpectrogramViewer : public QWidget
{
    Q_OBJECT

public:
    SpectrogramViewer(std::shared_ptr<AudioLoader> audioLoader, const Track& track,
                      std::optional<AnalysisResult> known = {}, QWidget* parent = nullptr);
    ~SpectrogramViewer() override;

    [[nodiscard]] SpectrogramWidget* spectrogram() const;
    [[nodiscard]] SpectrogramController* controller() const;

    //! Writes the current view to @p path (PNG); false on failure.
    bool exportPng(const QString& path) const;

private:
    void regenerate();
    void applyDisplaySettings();
    void saveSettings();
    void exportPngInteractive();
    void updateHeader();

    Track m_track;
    std::optional<AnalysisResult> m_known;
    FakeBitrateSettings m_settings;

    SpectrogramWidget* m_spectrogram;
    SpectrogramController* m_controller;
    QComboBox* m_channel;
    QComboBox* m_fftSize;
    QComboBox* m_window;
    QComboBox* m_palette;
    QSpinBox* m_minDb;
    QSpinBox* m_maxDb;
    QCheckBox* m_encoderLines;
    QCheckBox* m_logFrequency;
    QPushButton* m_exportButton;
    QProgressBar* m_progress;
    QLabel* m_status;
};

} // namespace Fooyin::FakeBitrate
