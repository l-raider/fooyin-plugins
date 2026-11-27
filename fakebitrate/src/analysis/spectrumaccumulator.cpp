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

#include "spectrumaccumulator.h"

#include "analysis/cellprofile.h"

#include <core/engine/visualisationservice.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace Fooyin::FakeBitrate {

SpectrumAccumulator::SpectrumAccumulator(int sampleRate, int channels, const DetectorParams& params)
    : m_sampleRate{sampleRate}
    , m_channels{channels}
    , m_params{params}
    , m_fft{params.fftSize}
{
    if(!isValid()) {
        return;
    }

    const int n = m_fft.fftSize();
    m_window.resize(static_cast<std::size_t>(n));
    for(int i{0}; i < n; ++i) {
        const float phase = 2.0F * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(n - 1);
        m_window[static_cast<std::size_t>(i)]
            = spectrumWindowGain(VisualisationSession::SpectrumWindowFunction::BlackmanHarris, phase);
    }

    // RealFft already scales by 2/N; dividing by the window's coherent gain
    // makes a full-scale sine read 1.0 (0 dB).
    const float gainSum = std::reduce(m_window.cbegin(), m_window.cend(), 0.0F);
    m_magnitudeScale    = static_cast<float>(n) / gainSum;

    m_windowed.resize(static_cast<std::size_t>(n));
    m_magnitudes.resize(static_cast<std::size_t>(m_fft.binCount()));
    m_windowPower.resize(static_cast<std::size_t>(m_fft.binCount()));
    m_totalPower.assign(static_cast<std::size_t>(m_fft.binCount()), 0.0);
    m_segmentPower.assign(static_cast<std::size_t>(m_fft.binCount()), 0.0);
    m_buffers.resize(static_cast<std::size_t>(channels));
    for(auto& buffer : m_buffers) {
        buffer.reserve(static_cast<std::size_t>(n) * 2);
    }

    const double gateRms = std::pow(10.0, params.frameGateDbfs / 20.0);
    m_gateMeanSquare     = gateRms * gateRms;
    m_framesPerSegment
        = std::max<uint64_t>(1, static_cast<uint64_t>(std::llround(params.segmentSeconds * sampleRate)));
}

bool SpectrumAccumulator::isValid() const
{
    return m_sampleRate > 0 && m_channels > 0 && m_fft.isValid();
}

void SpectrumAccumulator::addInterleaved(std::span<const float> samples)
{
    if(!isValid()) {
        return;
    }

    const auto channels = static_cast<std::size_t>(m_channels);
    const std::size_t frames = samples.size() / channels;
    const auto n             = static_cast<std::size_t>(m_fft.fftSize());
    const std::size_t hop    = n / 2;

    for(std::size_t frame{0}; frame < frames; ++frame) {
        for(std::size_t c{0}; c < channels; ++c) {
            m_buffers[c].push_back(samples[frame * channels + c]);
        }
        ++m_framesSeen;
        ++m_segmentFrames;

        if(m_buffers[0].size() == n) {
            processWindow();
            for(auto& buffer : m_buffers) {
                buffer.erase(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(hop));
            }
        }
        if(m_segmentFrames >= m_framesPerSegment) {
            closeSegment();
        }
    }
}

void SpectrumAccumulator::markDiscontinuity()
{
    for(auto& buffer : m_buffers) {
        buffer.clear();
    }
    closeSegment();
}

void SpectrumAccumulator::processWindow()
{
    ++m_windowsTotal;
    ++m_segmentAllWindows;

    // Mean over channels of each channel's mean square, matching the power average below.
    double meanSquare{0.0};
    for(const auto& buffer : m_buffers) {
        meanSquare += std::transform_reduce(buffer.cbegin(), buffer.cend(), 0.0, std::plus{},
                                            [](float s) { return static_cast<double>(s) * s; })
                    / static_cast<double>(buffer.size());
    }
    meanSquare /= static_cast<double>(m_buffers.size());
    m_segmentMeanSquareSum += meanSquare;

    if(meanSquare < m_gateMeanSquare) {
        return;
    }

    std::ranges::fill(m_windowPower, 0.0);
    for(const auto& buffer : m_buffers) {
        std::ranges::transform(buffer, m_window, m_windowed.begin(), std::multiplies{});
        if(!m_fft.transformMagnitudes(m_windowed, m_magnitudes)) {
            return;
        }
        for(std::size_t bin{0}; bin < m_magnitudes.size(); ++bin) {
            const double magnitude = static_cast<double>(m_magnitudes[bin]) * m_magnitudeScale;
            m_windowPower[bin] += magnitude * magnitude;
        }
    }

    const double perChannel = 1.0 / static_cast<double>(m_buffers.size());
    for(std::size_t bin{0}; bin < m_windowPower.size(); ++bin) {
        const double power = m_windowPower[bin] * perChannel;
        m_totalPower[bin] += power;
        m_segmentPower[bin] += power;
    }
    ++m_windowsUsed;
    ++m_segmentWindows;
}

void SpectrumAccumulator::closeSegment()
{
    if(m_segmentFrames == 0) {
        return;
    }

    if(m_segmentWindows > 0) {
        SegmentProfile segment;
        segment.startSeconds = static_cast<double>(m_segmentStartFrame) / m_sampleRate;
        segment.rmsDb        = m_segmentAllWindows > 0
                                 ? powerToDb(m_segmentMeanSquareSum / static_cast<double>(m_segmentAllWindows))
                                 : -300.0;

        const double scale = 1.0 / static_cast<double>(m_segmentWindows);
        for(double& power : m_segmentPower) {
            power *= scale;
        }
        segment.cellsDb = cellsFromPower(m_segmentPower, static_cast<double>(m_sampleRate) / m_fft.fftSize(),
                                         m_params.cellHz);
        m_segments.push_back(std::move(segment));
    }

    std::ranges::fill(m_segmentPower, 0.0);
    m_segmentWindows       = 0;
    m_segmentAllWindows    = 0;
    m_segmentMeanSquareSum = 0.0;
    m_segmentStartFrame    = m_framesSeen;
    m_segmentFrames        = 0;
}

SpectrumSummary SpectrumAccumulator::finish()
{
    SpectrumSummary summary;
    summary.sampleRate = m_sampleRate;
    summary.fftSize    = isValid() ? m_fft.fftSize() : 0;
    summary.cellHz     = m_params.cellHz;
    summary.framesSeen = m_framesSeen;

    if(!isValid()) {
        return summary;
    }

    // A short tail that never filled a window still deserves one transform,
    // otherwise sub-window inputs produce no spectrum at all.
    if(m_windowsTotal == 0 && !m_buffers[0].empty()) {
        for(auto& buffer : m_buffers) {
            buffer.resize(static_cast<std::size_t>(m_fft.fftSize()), 0.0F);
        }
        processWindow();
    }
    closeSegment();

    summary.windowsUsed  = m_windowsUsed;
    summary.windowsTotal = m_windowsTotal;
    summary.segments     = std::move(m_segments);
    summary.meanPower    = std::move(m_totalPower);
    if(m_windowsUsed > 0) {
        const double scale = 1.0 / static_cast<double>(m_windowsUsed);
        for(double& power : summary.meanPower) {
            power *= scale;
        }
    }
    return summary;
}

} // namespace Fooyin::FakeBitrate
