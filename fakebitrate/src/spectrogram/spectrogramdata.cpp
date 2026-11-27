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

#include "spectrogramdata.h"

#include "analysis/cellprofile.h"

#include <core/engine/visualisationservice.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace Fooyin::FakeBitrate {

namespace {
constexpr double LevelsPerDb = 255.0 / (SpectrogramData::MaxDb - SpectrogramData::MinDb);
} // namespace

// ---- SpectrogramData ----

SpectrogramData::SpectrogramData(int sampleRate, int fftSize, int columns, double durationSeconds)
    : m_sampleRate{sampleRate}
    , m_fftSize{fftSize}
    , m_columns{std::max(0, columns)}
    , m_bins{fftSize > 0 ? fftSize / 2 + 1 : 0}
    , m_duration{durationSeconds}
    , m_levels(static_cast<std::size_t>(m_columns) * static_cast<std::size_t>(m_bins), 0)
{ }

bool SpectrogramData::isValid() const
{
    return m_sampleRate > 0 && m_columns > 0 && m_bins > 0;
}

double SpectrogramData::binHz() const
{
    return m_fftSize > 0 ? static_cast<double>(m_sampleRate) / m_fftSize : 0.0;
}

double SpectrogramData::nyquistHz() const
{
    return m_sampleRate / 2.0;
}

SpectrogramData::View SpectrogramData::view() const
{
    return View{m_levels.data(), static_cast<std::size_t>(m_columns), static_cast<std::size_t>(m_bins)};
}

double SpectrogramData::dbAt(int column, int bin) const
{
    if(column < 0 || column >= m_columns || bin < 0 || bin >= m_bins) {
        return MinDb;
    }
    return dequantise(view()[static_cast<std::size_t>(column), static_cast<std::size_t>(bin)]);
}

void SpectrogramData::setColumns(int firstColumn, std::span<const uint8_t> packed)
{
    if(m_bins == 0 || firstColumn < 0 || firstColumn >= m_columns) {
        return;
    }
    const auto count = std::min<std::size_t>(packed.size() / static_cast<std::size_t>(m_bins),
                                             static_cast<std::size_t>(m_columns - firstColumn));
    std::ranges::copy(packed.first(count * static_cast<std::size_t>(m_bins)),
                      m_levels.begin() + static_cast<std::ptrdiff_t>(firstColumn) * m_bins);
    m_ready = std::max(m_ready, firstColumn + static_cast<int>(count));
}

std::vector<float> SpectrogramData::averageSpectrumDb() const
{
    std::vector<float> average(static_cast<std::size_t>(m_bins), static_cast<float>(MinDb));
    if(m_ready == 0) {
        return average;
    }
    const auto levels = view();
    for(int bin{0}; bin < m_bins; ++bin) {
        double power{0.0};
        for(int column{0}; column < m_ready; ++column) {
            power += std::pow(10.0, dequantise(levels[static_cast<std::size_t>(column), static_cast<std::size_t>(bin)]) / 10.0);
        }
        average[static_cast<std::size_t>(bin)] = static_cast<float>(powerToDb(power / m_ready));
    }
    return average;
}

uint8_t SpectrogramData::quantise(double db)
{
    const double level = (std::clamp(db, MinDb, MaxDb) - MinDb) * LevelsPerDb;
    return static_cast<uint8_t>(std::lround(level));
}

double SpectrogramData::dequantise(uint8_t level)
{
    return MinDb + level / LevelsPerDb;
}

// ---- SpectrogramBuilder ----

SpectrogramBuilder::SpectrogramBuilder(int sampleRate, int channels, uint64_t totalFrames,
                                       const SpectrogramParams& params)
    : m_sampleRate{sampleRate}
    , m_channels{channels}
    , m_totalFrames{totalFrames}
    , m_params{params}
    , m_columns{static_cast<int>(std::min<uint64_t>(static_cast<uint64_t>(std::max(1, params.columns)), totalFrames))}
    , m_fft{params.fftSize}
{
    if(!isValid()) {
        return;
    }

    const int n = m_fft.fftSize();
    const auto function = params.window == SpectrogramWindow::BlackmanHarris
                            ? VisualisationSession::SpectrumWindowFunction::BlackmanHarris
                            : VisualisationSession::SpectrumWindowFunction::Hann;
    m_window.resize(static_cast<std::size_t>(n));
    for(int i{0}; i < n; ++i) {
        const float phase = 2.0F * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(n - 1);
        m_window[static_cast<std::size_t>(i)] = spectrumWindowGain(function, phase);
    }
    m_scale = static_cast<float>(n) / std::reduce(m_window.cbegin(), m_window.cend(), 0.0F);

    m_ring.assign(static_cast<std::size_t>(n), 0.0F);
    m_input.resize(static_cast<std::size_t>(n));
    m_magnitudes.resize(static_cast<std::size_t>(m_fft.binCount()));
    m_power.assign(static_cast<std::size_t>(m_fft.binCount()), 0.0);
    m_hop = std::max<uint64_t>(1, std::min<uint64_t>(static_cast<uint64_t>(n / 2), totalFrames / static_cast<uint64_t>(m_columns)));
}

bool SpectrogramBuilder::isValid() const
{
    return m_sampleRate > 0 && m_channels > 0 && m_totalFrames > 0 && m_columns > 0 && m_fft.isValid();
}

int SpectrogramBuilder::bins() const
{
    return m_fft.isValid() ? m_fft.binCount() : 0;
}

void SpectrogramBuilder::addInterleaved(std::span<const float> samples)
{
    if(!isValid()) {
        return;
    }

    const auto channels = static_cast<std::size_t>(m_channels);
    const std::size_t frames = samples.size() / channels;
    const auto n             = m_ring.size();

    for(std::size_t frame{0}; frame < frames; ++frame) {
        const auto values = samples.subspan(frame * channels, channels);
        float value{0.0F};
        switch(m_params.channel) {
            case SpectrogramChannel::Mix:
                value = std::reduce(values.begin(), values.end(), 0.0F) / static_cast<float>(m_channels);
                break;
            case SpectrogramChannel::Left:
                value = values[0];
                break;
            case SpectrogramChannel::Right:
                value = values[std::min<std::size_t>(1, channels - 1)];
                break;
            case SpectrogramChannel::Side:
                value = channels > 1 ? 0.5F * (values[0] - values[1]) : 0.0F;
                break;
        }

        m_ring[m_head] = value;
        m_head         = (m_head + 1) % n;

        const int column = static_cast<int>(std::min<uint64_t>(m_frames * static_cast<uint64_t>(m_columns) / m_totalFrames,
                                                               static_cast<uint64_t>(m_columns - 1)));
        ++m_frames;
        if(column != m_column) {
            completeColumn();
            m_column   = column;
            m_sinceHop = 0;
        }
        if(m_sinceHop++ % m_hop == 0) {
            analyseWindow();
        }
    }
}

void SpectrogramBuilder::analyseWindow()
{
    const auto n = m_ring.size();
    for(std::size_t i{0}; i < n; ++i) {
        m_input[i] = m_ring[(m_head + i) % n] * m_window[i];
    }
    if(!m_fft.transformMagnitudes(m_input, m_magnitudes)) {
        return;
    }
    for(std::size_t bin{0}; bin < m_magnitudes.size(); ++bin) {
        const double magnitude = static_cast<double>(m_magnitudes[bin]) * m_scale;
        m_power[bin] += magnitude * magnitude;
    }
    ++m_windowsInColumn;
}

void SpectrogramBuilder::completeColumn()
{
    if(m_completed > m_column) {
        return;
    }
    if(m_windowsInColumn == 0) {
        analyseWindow();
    }
    const double scale = 1.0 / std::max(1, m_windowsInColumn);
    for(double& power : m_power) {
        m_pending.push_back(SpectrogramData::quantise(powerToDb(power * scale)));
        power = 0.0;
    }
    m_windowsInColumn = 0;
    m_completed       = m_column + 1;
}

void SpectrogramBuilder::finish()
{
    if(!isValid()) {
        return;
    }
    if(m_frames > 0) {
        completeColumn();
    }
    // Decoding ended early (duration metadata too long): pad with silence.
    const std::size_t bins = m_power.size();
    while(m_completed < m_columns) {
        m_pending.insert(m_pending.end(), bins, uint8_t{0});
        ++m_completed;
    }
    m_column = m_columns;
}

std::vector<uint8_t> SpectrogramBuilder::takeCompleted(int& firstColumn)
{
    firstColumn = m_taken;
    m_taken     = m_completed;
    return std::exchange(m_pending, {});
}

} // namespace Fooyin::FakeBitrate
