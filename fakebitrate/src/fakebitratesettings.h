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

#include "analysis/detectorparams.h"

#include <QString>

#include <cstdint>

class QSettings;

namespace Fooyin::FakeBitrate {

enum class AnalysisMode : uint8_t
{
    Full = 0, ///< Decode and analyse every frame
    Sampled,  ///< Seek to evenly spaced windows (falls back to Full when not seekable)
};

//! Spectrogram analysis channel.
enum class SpectrogramChannel : uint8_t
{
    Mix = 0,
    Left,
    Right,
    Side,
};

//! Spectrogram window function (maps onto fooyin's SpectrumWindowFunction).
enum class SpectrogramWindow : uint8_t
{
    Hann = 0,
    BlackmanHarris,
};

enum class PaletteKind : uint8_t
{
    Sox = 0,  ///< Spek's default (Rob Sykes' SoX palette)
    Spectrum, ///< Spek's wavelength palette
    Magma,
    Mono,
};

//! Single source of truth for the plugin's persisted settings.
struct FakeBitrateSettings
{
    static constexpr int SampledWindows      = 8;
    static constexpr int SampledWindowSecond = 10;
    static constexpr int MaxConcurrency      = 64;

    AnalysisMode mode{AnalysisMode::Full};
    Sensitivity sensitivity{Sensitivity::Balanced};
    bool checkLossy{true};
    bool checkHiRes{true};
    bool checkCodecGrid{true};
    bool useLossprint{true};
    bool useLossprintLossy{true};
    bool concurrencyAuto{true};
    int concurrencyCount{4};
    QString tagField;
    QString tagFormat;
    bool skipTagged{false};

    int specFftSize{4096};
    SpectrogramWindow specWindow{SpectrogramWindow::Hann};
    PaletteKind specPalette{PaletteKind::Sox};
    SpectrogramChannel specChannel{SpectrogramChannel::Mix};
    int specMinDb{-120};
    int specMaxDb{0};
    bool specLogFrequency{false};
    bool specEncoderLines{false};

    FakeBitrateSettings();

    //! Effective worker thread count (Auto → idealThreadCount()).
    [[nodiscard]] int threadCount() const;

    //! Values are validated and clamped on load.
    [[nodiscard]] static FakeBitrateSettings load(const QSettings& settings);
    void save(QSettings& settings) const;

    //! Convenience wrappers using fooyin's settings file.
    [[nodiscard]] static FakeBitrateSettings load();
    void save() const;

    friend bool operator==(const FakeBitrateSettings&, const FakeBitrateSettings&) = default;
};

} // namespace Fooyin::FakeBitrate
