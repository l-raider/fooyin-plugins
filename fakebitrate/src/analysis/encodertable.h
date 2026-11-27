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

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Fooyin::FakeBitrate {

//! Lossy codec family, used both for source estimates and for lossy-file checks.
enum class CodecFamily : uint8_t
{
    Mp3 = 0,
    Aac,
    Vorbis,
    Opus,
};

/*!
 * The observed spectral edge left by one encoder setting.
 *
 * Values come from the encoders' own lowpass tables (LAME optimum_bandwidth
 * and VBR presets, libvorbis _psy_lowpass_44, libopus fullband edge) and were
 * cross-checked against measured transcodes made with ffmpeg. The edge is
 * where the measured wall lies, which for LAME ≤ 128 kbps is the sfb21 shelf
 * (~16 kHz) rather than the nominal 17 kHz lowpass.
 */
struct EncoderProfile
{
    CodecFamily family;
    std::string_view label;  ///< e.g. "MP3 192k", "MP3 V2", "AAC 128k (FDK)"
    int edgeHz;              ///< Measured wall position
    int toleranceHz;         ///< Match window around edgeHz
    int nominalKbps;         ///< Typical stereo bitrate (VBR: average)
    bool isVbr{false};
};

// clang-format off
// Edges measured with LAME 3.100, FFmpeg 8 native AAC, libfdk-aac 2, libvorbis
// 1.3.7 and libopus 1.5 (wall position = last bin above the midpoint between
// the bands either side of the wall, see CutoffDetector).
inline constexpr std::array EncoderProfiles{
    // LAME CBR / ABR
    EncoderProfile{CodecFamily::Mp3, "MP3 64k",   11170, 300,  64},
    EncoderProfile{CodecFamily::Mp3, "MP3 80k",   13250, 300,  80},
    EncoderProfile{CodecFamily::Mp3, "MP3 96k",   15260, 250,  96},
    EncoderProfile{CodecFamily::Mp3, "MP3 112k",  15290, 250, 112},
    EncoderProfile{CodecFamily::Mp3, "MP3 128k",  16620, 300, 128},
    EncoderProfile{CodecFamily::Mp3, "MP3 160k",  17360, 250, 160},
    EncoderProfile{CodecFamily::Mp3, "MP3 192k",  18740, 250, 192},
    EncoderProfile{CodecFamily::Mp3, "MP3 224k",  19445, 250, 224},
    EncoderProfile{CodecFamily::Mp3, "MP3 256k",  19445, 250, 256},
    EncoderProfile{CodecFamily::Mp3, "MP3 320k",  20100, 300, 320},
    // LAME VBR (V0 has no lowpass)
    EncoderProfile{CodecFamily::Mp3, "MP3 V1",    19420, 250, 225, true},
    EncoderProfile{CodecFamily::Mp3, "MP3 V2",    18690, 250, 190, true},
    EncoderProfile{CodecFamily::Mp3, "MP3 V3",    18000, 250, 175, true},
    EncoderProfile{CodecFamily::Mp3, "MP3 V4",    17290, 250, 165, true},
    EncoderProfile{CodecFamily::Mp3, "MP3 V5",    16575, 250, 130, true},
    EncoderProfile{CodecFamily::Mp3, "MP3 V6",    16550, 250, 115, true},
    // AAC (FDK keeps a ~17 kHz edge even at 256k)
    EncoderProfile{CodecFamily::Aac, "AAC 96k (FDK)",     14310, 300,  96},
    EncoderProfile{CodecFamily::Aac, "AAC 96k (FFmpeg)",  16490, 250,  96},
    EncoderProfile{CodecFamily::Aac, "AAC 128k (FDK)",    15540, 300, 128},
    EncoderProfile{CodecFamily::Aac, "AAC 128k (FFmpeg)", 17285, 250, 128},
    EncoderProfile{CodecFamily::Aac, "AAC 192k (FDK)",    17050, 250, 192},
    EncoderProfile{CodecFamily::Aac, "AAC 192k (FFmpeg)", 19350, 250, 192},
    EncoderProfile{CodecFamily::Aac, "AAC 256k (FDK)",    17050, 250, 256},
    EncoderProfile{CodecFamily::Aac, "AAC 256k",          19950, 250, 256},
    // Vorbis (q6 and above have no lowpass)
    EncoderProfile{CodecFamily::Vorbis, "Vorbis q0", 15210, 250,  64},
    EncoderProfile{CodecFamily::Vorbis, "Vorbis q1", 16430, 150,  80},
    EncoderProfile{CodecFamily::Vorbis, "Vorbis q2", 16590, 150,  96},
    EncoderProfile{CodecFamily::Vorbis, "Vorbis q3", 17280, 250, 112},
    EncoderProfile{CodecFamily::Vorbis, "Vorbis q4", 19330, 250, 128},
    EncoderProfile{CodecFamily::Vorbis, "Vorbis q5", 20690, 250, 160},
    // Opus: CELT codes up to a hard 20 kHz edge at every music bitrate
    EncoderProfile{CodecFamily::Opus, "Opus",        20080, 250,  96},
};
// clang-format on

namespace detail {
consteval bool profilesAreValid()
{
    return std::ranges::all_of(EncoderProfiles, [](const EncoderProfile& p) {
        return !p.label.empty() && p.edgeHz > 0 && p.toleranceHz > 0 && p.toleranceHz < 1000 && p.nominalKbps > 0;
    });
}

consteval bool cbrEdgesAreMonotonic(CodecFamily family)
{
    int lastKbps{0};
    int lastEdge{0};
    for(const auto& profile : EncoderProfiles) {
        if(profile.family != family || profile.isVbr) {
            continue;
        }
        if(profile.nominalKbps < lastKbps || profile.edgeHz < lastEdge) {
            return false;
        }
        lastKbps = profile.nominalKbps;
        lastEdge = profile.edgeHz;
    }
    return true;
}
} // namespace detail

static_assert(detail::profilesAreValid());
static_assert(detail::cbrEdgesAreMonotonic(CodecFamily::Mp3));
static_assert(detail::cbrEdgesAreMonotonic(CodecFamily::Vorbis));

//! One possible source encoder for a measured wall.
struct SourceCandidate
{
    const EncoderProfile* profile{nullptr};
    int distanceHz{0};
};

/*!
 * Returns every profile whose edge lies within its (scaled) tolerance of
 * @p cutoffHz, nearest first. Ties keep table order (CBR before VBR).
 */
[[nodiscard]] std::vector<SourceCandidate> estimateSources(double cutoffHz, double toleranceScale = 1.0);

/*!
 * Short human-readable summary of the best candidates, e.g.
 * "MP3 192k / AAC 192k (FFmpeg)". Empty when there is no candidate.
 */
[[nodiscard]] std::string describeSources(const std::vector<SourceCandidate>& candidates, std::size_t maxItems = 2);

/*!
 * Lowest wall position a genuine encode of @p family at @p declaredKbps would
 * show. Uses the most aggressive encoder among the profiles at or below the
 * declared bitrate, so a file is only called "fake bitrate" when no common
 * encoder setting explains its cutoff. nullopt when the bitrate is unknown or
 * below the table.
 */
[[nodiscard]] std::optional<int> expectedMinimumEdgeHz(CodecFamily family, int declaredKbps);

/*!
 * Best-matching CBR bitrate class for a wall measured in a file of @p family,
 * i.e. the bitrate that file was really encoded at. nullopt without a match
 * within toleranceScale × the profile tolerance.
 */
[[nodiscard]] std::optional<int> estimateTrueKbps(CodecFamily family, double cutoffHz, double toleranceScale = 1.0);

//! Short name of a codec family: "MP3", "AAC", "Vorbis", "Opus".
[[nodiscard]] std::string_view codecFamilyName(CodecFamily family);

/*!
 * Source description when a codec frame grid identified @p family: the wall
 * candidates of that family when there are any, "<family> (no lowpass)" style
 * labels when there is no wall (the encoders that keep the whole band), else
 * just the family name.
 */
[[nodiscard]] std::string describeGridSource(CodecFamily family, const std::vector<SourceCandidate>& candidates,
                                             bool hasWall);

//! Maps a fooyin codec string (e.g. "MP3", "AAC", "Vorbis", "Opus") to a family.
[[nodiscard]] std::optional<CodecFamily> codecFamilyFromName(std::string_view codec);

} // namespace Fooyin::FakeBitrate
