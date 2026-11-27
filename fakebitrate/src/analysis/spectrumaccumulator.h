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
#include "analysis/detectorparams.h"

#include <core/engine/dsp/realfft.h>

#include <span>
#include <vector>

namespace Fooyin::FakeBitrate {

/*!
 * Streaming STFT, averaged over the channels' power spectra.
 *
 * Feed interleaved float frames in any chunk size. Every hop (fftSize / 2)
 * each channel's Blackman-Harris window is transformed and the power
 * spectra are averaged; windows quieter than the gate are skipped. Power
 * is normalised so a full-scale sine reads 0 dB.
 *
 * Averaging power rather than transforming a mono mix-down keeps content
 * that is out of phase between the channels: in a mix-down it cancels, and
 * a high band held in anti-phase (stereo wideners) would then read as an
 * encoder lowpass. For identical channels the two give the same spectrum.
 * The accumulator keeps the whole-track mean power plus one cell profile
 * per segment, so memory stays bounded regardless of track length.
 *
 * Not thread-safe; use one instance per worker.
 */
class SpectrumAccumulator
{
public:
    SpectrumAccumulator(int sampleRate, int channels, const DetectorParams& params);

    [[nodiscard]] bool isValid() const;

    //! Interleaved samples; a trailing partial frame is ignored.
    void addInterleaved(std::span<const float> samples);

    /*!
     * Marks a gap in the input (e.g. after a seek in sampled mode): the
     * window buffer is reset and the current segment is closed.
     */
    void markDiscontinuity();

    //! Closes the last segment and returns the summary. The accumulator is spent afterwards.
    [[nodiscard]] SpectrumSummary finish();

private:
    void processWindow();
    void closeSegment();

    int m_sampleRate;
    int m_channels;
    DetectorParams m_params;
    Dsp::RealFft m_fft;

    std::vector<float> m_window;     // window coefficients
    float m_magnitudeScale{1.0F};
    std::vector<std::vector<float>> m_buffers; // pending samples per channel (< fftSize + hop)
    std::vector<float> m_windowed;
    std::vector<float> m_magnitudes;
    std::vector<double> m_windowPower;
    double m_gateMeanSquare{0.0};

    std::vector<double> m_totalPower;
    uint64_t m_windowsUsed{0};
    uint64_t m_windowsTotal{0};
    uint64_t m_framesSeen{0};

    std::vector<double> m_segmentPower;
    uint64_t m_segmentWindows{0};
    double m_segmentMeanSquareSum{0.0};
    uint64_t m_segmentAllWindows{0};
    uint64_t m_segmentStartFrame{0};
    uint64_t m_segmentFrames{0};
    uint64_t m_framesPerSegment{0};

    std::vector<SegmentProfile> m_segments;
};

} // namespace Fooyin::FakeBitrate
