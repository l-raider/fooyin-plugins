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

namespace Fooyin::FakeBitrate {

// Settings keys (stored in fooyin's settings file)
namespace SettingsKey {
constexpr auto AnalysisMode     = "FakeBitrate/AnalysisMode";
constexpr auto Sensitivity      = "FakeBitrate/Sensitivity";
constexpr auto CheckLossy       = "FakeBitrate/CheckLossy";
constexpr auto CheckHiRes       = "FakeBitrate/CheckHiRes";
constexpr auto CheckCodecGrid   = "FakeBitrate/CheckCodecGrid";
constexpr auto UseLossprint     = "FakeBitrate/UseLossprint";
constexpr auto UseLossprintLossy = "FakeBitrate/UseLossprintLossy";
constexpr auto ConcurrencyAuto  = "FakeBitrate/ConcurrencyAuto";
constexpr auto ConcurrencyCount = "FakeBitrate/ConcurrencyCount";
constexpr auto TagField         = "FakeBitrate/TagField";
constexpr auto TagFormat        = "FakeBitrate/TagFormat";
constexpr auto SkipTagged       = "FakeBitrate/SkipTagged";

constexpr auto SpecFftSize       = "FakeBitrate/Spectrogram/FftSize";
constexpr auto SpecWindow        = "FakeBitrate/Spectrogram/Window";
constexpr auto SpecPalette       = "FakeBitrate/Spectrogram/Palette";
constexpr auto SpecChannel       = "FakeBitrate/Spectrogram/Channel";
constexpr auto SpecMinDb         = "FakeBitrate/Spectrogram/MinDb";
constexpr auto SpecMaxDb         = "FakeBitrate/Spectrogram/MaxDb";
constexpr auto SpecLogFrequency  = "FakeBitrate/Spectrogram/LogFrequency";
constexpr auto SpecEncoderLines  = "FakeBitrate/Spectrogram/EncoderLines";
constexpr auto DialogSplitter    = "FakeBitrate/DialogSplitterState";
constexpr auto DialogSpectrogram = "FakeBitrate/DialogShowSpectrogram";
} // namespace SettingsKey

constexpr auto DefaultTagField  = "LOSSLESS_CHECK";
constexpr auto DefaultTagFormat = "%summary%";

} // namespace Fooyin::FakeBitrate
