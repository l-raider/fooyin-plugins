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

#include "fakebitratesettings.h"

#include <core/engine/dsp/realfft.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace Fooyin::FakeBitrate {

struct SpectrogramParams
{
    int fftSize{4096};
    SpectrogramWindow window{SpectrogramWindow::Hann};
    SpectrogramChannel channel{SpectrogramChannel::Mix};
    int columns{2400};  ///< Time resolution, independent of the widget width

    friend bool operator==(const SpectrogramParams&, const SpectrogramParams&) = default;
};

/*!
 * Resolution-independent spectrogram: columns × bins of dB values quantised
 * to 8 bits over [MinDb, MaxDb] (≈ 0.75 dB steps), so palette, dB range,
 * frequency scale and zoom can change without recomputing the STFT.
 */
class SpectrogramData
{
public:
    static constexpr double MinDb = -180.0;
    static constexpr double MaxDb = 10.0;

    //! Unchecked [column, bin] access. Not std::mdspan, which needs GCC 16:
    //! fooyin's Flatpak SDK has GCC 15.
    struct View
    {
        const uint8_t* levels;
        std::size_t bins;

        [[nodiscard]] uint8_t operator[](std::size_t column, std::size_t bin) const
        {
            return levels[column * bins + bin];
        }
    };

    SpectrogramData() = default;
    SpectrogramData(int sampleRate, int fftSize, int columns, double durationSeconds);

    [[nodiscard]] bool isValid() const;
    [[nodiscard]] int sampleRate() const
    {
        return m_sampleRate;
    }
    [[nodiscard]] int fftSize() const
    {
        return m_fftSize;
    }
    [[nodiscard]] int columns() const
    {
        return m_columns;
    }
    [[nodiscard]] int bins() const
    {
        return m_bins;
    }
    [[nodiscard]] double durationSeconds() const
    {
        return m_duration;
    }
    [[nodiscard]] double binHz() const;
    [[nodiscard]] double nyquistHz() const;
    //! Columns filled so far (generation is progressive, left to right).
    [[nodiscard]] int readyColumns() const
    {
        return m_ready;
    }

    //! [column][bin] view of the quantised levels.
    [[nodiscard]] View view() const;
    [[nodiscard]] double dbAt(int column, int bin) const;

    //! Copies packed columns (count × bins bytes) starting at @p firstColumn.
    void setColumns(int firstColumn, std::span<const uint8_t> packed);

    //! Mean dB of a bin over the ready columns (for the averaged-spectrum strip).
    [[nodiscard]] std::vector<float> averageSpectrumDb() const;

    [[nodiscard]] static uint8_t quantise(double db);
    [[nodiscard]] static double dequantise(uint8_t level);

private:
    int m_sampleRate{0};
    int m_fftSize{0};
    int m_columns{0};
    int m_bins{0};
    double m_duration{0.0};
    int m_ready{0};
    std::vector<uint8_t> m_levels;
};

/*!
 * Turns streamed PCM into spectrogram columns.
 *
 * Frame f belongs to column f·columns/totalFrames. Windows (hop ≤ the column
 * width, so every column gets at least one) are power-averaged per column,
 * normalised so a full-scale sine reads 0 dB. Completed columns are collected
 * with takeCompleted().
 */
class SpectrogramBuilder
{
public:
    SpectrogramBuilder(int sampleRate, int channels, uint64_t totalFrames, const SpectrogramParams& params);

    [[nodiscard]] bool isValid() const;
    [[nodiscard]] int columns() const
    {
        return m_columns;
    }
    [[nodiscard]] int bins() const;

    void addInterleaved(std::span<const float> samples);
    //! Completes the current and any never-reached columns.
    void finish();

    /*!
     * Packed columns completed since the last call (count × bins bytes);
     * @p firstColumn receives the index of the first one.
     */
    [[nodiscard]] std::vector<uint8_t> takeCompleted(int& firstColumn);

private:
    void analyseWindow();
    void completeColumn();

    int m_sampleRate;
    int m_channels;
    uint64_t m_totalFrames;
    SpectrogramParams m_params;
    int m_columns{0};
    Dsp::RealFft m_fft;

    std::vector<float> m_window;
    float m_scale{1.0F};
    std::vector<float> m_ring;
    std::size_t m_head{0};
    std::vector<float> m_input;
    std::vector<float> m_magnitudes;
    std::vector<double> m_power;
    int m_windowsInColumn{0};

    uint64_t m_frames{0};
    uint64_t m_hop{1};
    uint64_t m_sinceHop{0};
    int m_column{0};
    int m_completed{0};
    int m_taken{0};
    std::vector<uint8_t> m_pending;
};

} // namespace Fooyin::FakeBitrate
