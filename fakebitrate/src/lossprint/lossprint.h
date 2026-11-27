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

#include "lossprintmodel.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

/*!
 * C++ port of lossprint 1.1 (https://github.com/maxdjohnson/lossprint, MIT):
 * a neural classifier for lossy transcodes in lossless files. Window planning
 * and pooling follow src/audio.rs and src/lib.rs; the frontend is in
 * lossprintfrontend.h, the network in lossprintmodel.h.
 */
namespace Fooyin::FakeBitrate::Lossprint {

constexpr uint32_t MinSampleRate = 8'000;
constexpr uint32_t MaxSampleRate = 384'000;
constexpr std::size_t MinSeconds = 2;
constexpr std::size_t MaxWindows = 6;
//! The decision threshold of the lossprint CLI.
constexpr float Threshold = 0.5F;

//! The model's encoder columns, in order.
enum class Encoder : uint8_t
{
    Mp3 = 0,
    Aac,
    Vorbis,
    Opus,
    Wma,
    Mp2,
    Musepack,
};

//! lossprint's identifier (mp3, ffmpeg_aac, vorbis, opus, wma, mp2, musepack).
[[nodiscard]] std::string_view encoderId(Encoder encoder);
//! A display name (MP3, AAC, Vorbis, Opus, WMA, MP2, Musepack).
[[nodiscard]] std::string_view encoderName(Encoder encoder);

//! 14.5 seconds: sampleRate · 29 / 2 frames.
[[nodiscard]] std::size_t windowLength(uint32_t sampleRate);

struct WindowSpan
{
    std::size_t start{0};
    std::size_t length{0};

    friend bool operator==(const WindowSpan&, const WindowSpan&) = default;
};

/*!
 * (start, length) windows over @p total frames: the whole track up to one
 * window, otherwise up to six evenly spaced windows inside the middle 92 %.
 */
[[nodiscard]] std::vector<WindowSpan> windowPlan(std::size_t total, uint32_t sampleRate);

//! True when lossprint accepts audio of this rate and channel count.
[[nodiscard]] bool supports(uint32_t sampleRate, int channels);

//! One analysis window of planar samples (1 or 2 channels).
struct Clip
{
    std::vector<std::vector<float>> channels;
    uint32_t sampleRate{0};
};

//! Model outputs pooled across a track's windows.
struct TrackScore
{
    float transcodeProbability{0.0F};
    std::array<float, FamilyCount> encoderProbabilities{};
    float bitrateKbps{0.0F};
    int windows{0};

    //! The most likely encoder (first on ties) and its probability.
    [[nodiscard]] std::pair<Encoder, float> mostLikelyEncoder() const;
    [[nodiscard]] bool isTranscode() const
    {
        return transcodeProbability >= Threshold;
    }
};

//! Mean probabilities; the bitrate as the mean of log2(max(kbps, 1)).
[[nodiscard]] TrackScore pool(std::span<const WindowScore> scores);

//! Scores prepared windows with @p model; nullopt when there are none.
[[nodiscard]] std::optional<TrackScore> score(const Model& model, std::span<const Clip> clips);

/*!
 * Captures lossprint's windows while a track streams past.
 *
 * Contiguous reading (the whole track): the plan depends on the exact length,
 * known only at the end, so each window is captured with a margin around
 * where an estimated length puts it, then cut exactly once the length is
 * known. This reproduces lossprint's windows sample for sample.
 *
 * Sampled reading (seeks, signalled by markDiscontinuity): each contiguous
 * run becomes one window (up to 14.5 s), an approximation of the plan.
 */
class ClipCollector
{
public:
    ClipCollector(int channels, uint32_t sampleRate, uint64_t estimatedFrames);

    //! False when lossprint cannot score this stream (format or unknown length).
    [[nodiscard]] bool isActive() const
    {
        return m_active;
    }

    void add(std::span<const float> interleaved);
    void markDiscontinuity();

    //! The windows to score; empty when the audio was too short or the estimate too far off.
    [[nodiscard]] std::vector<Clip> clips() const;

private:
    struct Capture
    {
        uint64_t start{0};
        uint64_t end{0};
        std::vector<std::vector<float>> channels;
    };

    [[nodiscard]] std::size_t minFrames() const;
    void finishRun();

    bool m_active{false};
    int m_channels{0};
    uint32_t m_sampleRate{0};
    uint64_t m_position{0};
    bool m_discontinuous{false};
    std::vector<Capture> m_captures;
    std::vector<std::vector<float>> m_run;  // first window of the current run
    std::vector<Clip> m_runs;
};

} // namespace Fooyin::FakeBitrate::Lossprint
