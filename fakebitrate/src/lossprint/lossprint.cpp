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

#include "lossprint.h"

#include "floatmath.h"
#include "lossprintfrontend.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace Fooyin::FakeBitrate::Lossprint {

namespace {

constexpr std::size_t WindowHalfSeconds = 29;
//! Capture margin around each estimated window: the larger of 2 s and 1 % of the length.
constexpr uint64_t MarginSeconds   = 2;
constexpr uint64_t MarginDivisor   = 100;

} // namespace

std::string_view encoderId(Encoder encoder)
{
    switch(encoder) {
        case Encoder::Mp3:
            return "mp3";
        case Encoder::Aac:
            return "ffmpeg_aac";
        case Encoder::Vorbis:
            return "vorbis";
        case Encoder::Opus:
            return "opus";
        case Encoder::Wma:
            return "wma";
        case Encoder::Mp2:
            return "mp2";
        case Encoder::Musepack:
            return "musepack";
    }
    return {};
}

std::string_view encoderName(Encoder encoder)
{
    switch(encoder) {
        case Encoder::Mp3:
            return "MP3";
        case Encoder::Aac:
            return "AAC";
        case Encoder::Vorbis:
            return "Vorbis";
        case Encoder::Opus:
            return "Opus";
        case Encoder::Wma:
            return "WMA";
        case Encoder::Mp2:
            return "MP2";
        case Encoder::Musepack:
            return "Musepack";
    }
    return {};
}

std::size_t windowLength(uint32_t sampleRate)
{
    return static_cast<std::size_t>(sampleRate) * WindowHalfSeconds / 2;
}

std::vector<WindowSpan> windowPlan(std::size_t total, uint32_t sampleRate)
{
    const std::size_t length = windowLength(sampleRate);
    if(total <= length) {
        return {{.start = 0, .length = total}};
    }
    const double lo = 0.04 * static_cast<double>(total);
    const double hi = 0.96 * static_cast<double>(total) - static_cast<double>(length);
    if(hi > lo) {
        const double step = (hi - lo) / static_cast<double>(MaxWindows - 1);
        std::vector<WindowSpan> plan;
        for(std::size_t i{0}; i < MaxWindows; ++i) {
            plan.push_back({.start  = static_cast<std::size_t>(std::floor(lo + static_cast<double>(i) * step)),
                            .length = length});
        }
        return plan;
    }
    const auto start = static_cast<std::size_t>(std::floor(lo));
    return {{.start = start, .length = std::min(length, total - start)}};
}

bool supports(uint32_t sampleRate, int channels)
{
    return sampleRate >= MinSampleRate && sampleRate <= MaxSampleRate && (channels == 1 || channels == 2);
}

std::pair<Encoder, float> TrackScore::mostLikelyEncoder() const
{
    std::size_t best{0};
    for(std::size_t i{1}; i < encoderProbabilities.size(); ++i) {
        if(encoderProbabilities[i] > encoderProbabilities[best]) {
            best = i;
        }
    }
    return {static_cast<Encoder>(best), encoderProbabilities[best]};
}

TrackScore pool(std::span<const WindowScore> scores)
{
    TrackScore track;
    if(scores.empty()) {
        return track;
    }
    const auto windows = static_cast<float>(scores.size());
    float transcodeSum{0.0F};
    std::array<float, FamilyCount> encoderSums{};
    float log2BitrateSum{0.0F};
    for(const auto& score : scores) {
        transcodeSum += score.transcodeProbability;
        for(std::size_t k{0}; k < encoderSums.size(); ++k) {
            encoderSums[k] += score.familyProbabilities[k];
        }
        log2BitrateSum += FloatMath::log2(std::max(score.bitrateKbps, 1.0F));
    }
    track.transcodeProbability = transcodeSum / windows;
    for(std::size_t k{0}; k < encoderSums.size(); ++k) {
        track.encoderProbabilities[k] = encoderSums[k] / windows;
    }
    track.bitrateKbps = FloatMath::exp2(log2BitrateSum / windows);
    track.windows     = static_cast<int>(scores.size());
    return track;
}

std::optional<TrackScore> score(const Model& model, std::span<const Clip> clips)
{
    std::vector<WindowScore> scores;
    std::map<uint32_t, Transform> transforms;
    for(const auto& clip : clips) {
        if(clip.channels.empty() || clip.channels.size() > 2) {
            continue;
        }
        auto it = transforms.find(clip.sampleRate);
        if(it == transforms.end()) {
            it = transforms.emplace(clip.sampleRate, Transform{clip.sampleRate}).first;
        }
        std::vector<std::span<const float>> channels(clip.channels.begin(), clip.channels.end());
        const SpectrogramWindow window = it->second.write(channels);
        if(window.frames == 0) {
            continue;
        }
        scores.push_back(model.run(window.values, window.frames));
    }
    if(scores.empty()) {
        return {};
    }
    return pool(scores);
}

// ---- ClipCollector ----

ClipCollector::ClipCollector(int channels, uint32_t sampleRate, uint64_t estimatedFrames)
    : m_active{supports(sampleRate, channels) && estimatedFrames > 0}
    , m_channels{channels}
    , m_sampleRate{sampleRate}
    , m_run(static_cast<std::size_t>(std::max(channels, 0)))
{
    if(!m_active) {
        return;
    }
    // Every window of every plan for a length within the margin; window i
    // moves monotonically with the length, so the two extremes bound it.
    const uint64_t margin = std::max(MarginSeconds * sampleRate, estimatedFrames / MarginDivisor);
    const uint64_t low    = estimatedFrames > margin ? estimatedFrames - margin : 1;
    const uint64_t high   = estimatedFrames + margin;
    const auto first      = windowPlan(low, sampleRate);
    const auto last       = windowPlan(high, sampleRate);
    if(first.size() != last.size()) {
        // Around a plan boundary (short tracks): keep everything.
        m_captures.push_back({.start = 0, .end = high, .channels = {}});
    }
    else {
        for(std::size_t i{0}; i < first.size(); ++i) {
            const uint64_t start = std::min(first[i].start, last[i].start);
            const uint64_t end   = std::max(first[i].start + first[i].length, last[i].start + last[i].length);
            if(!m_captures.empty() && start <= m_captures.back().end) {
                m_captures.back().end = std::max(m_captures.back().end, end);
            }
            else {
                m_captures.push_back({.start = start, .end = end, .channels = {}});
            }
        }
    }
    for(auto& capture : m_captures) {
        capture.channels.resize(static_cast<std::size_t>(channels));
    }
}

std::size_t ClipCollector::minFrames() const
{
    return MinSeconds * m_sampleRate;
}

void ClipCollector::add(std::span<const float> interleaved)
{
    if(!m_active) {
        return;
    }
    const auto channels      = static_cast<std::size_t>(m_channels);
    const std::size_t frames = interleaved.size() / channels;
    const uint64_t begin     = m_position;
    const uint64_t end       = begin + frames;

    // The run head, for sampled reading.
    const std::size_t runWanted = windowLength(m_sampleRate) - std::min(windowLength(m_sampleRate), m_run[0].size());
    const std::size_t runTake   = std::min(runWanted, frames);
    for(std::size_t c{0}; c < channels; ++c) {
        for(std::size_t f{0}; f < runTake; ++f) {
            m_run[c].push_back(interleaved[f * channels + c]);
        }
    }

    if(!m_discontinuous) {
        for(auto& capture : m_captures) {
            const uint64_t lo = std::max(begin, capture.start);
            const uint64_t hi = std::min(end, capture.end);
            for(uint64_t f{lo}; f < hi; ++f) {
                const std::size_t offset = static_cast<std::size_t>(f - begin) * channels;
                for(std::size_t c{0}; c < channels; ++c) {
                    capture.channels[c].push_back(interleaved[offset + c]);
                }
            }
        }
    }
    m_position = end;
}

void ClipCollector::finishRun()
{
    if(!m_run.empty() && m_run[0].size() >= minFrames()) {
        m_runs.push_back({.channels = m_run, .sampleRate = m_sampleRate});
    }
    for(auto& channel : m_run) {
        channel.clear();
    }
}

void ClipCollector::markDiscontinuity()
{
    if(!m_active) {
        return;
    }
    m_discontinuous = true;
    m_captures.clear();
    finishRun();
}

std::vector<Clip> ClipCollector::clips() const
{
    if(!m_active) {
        return {};
    }
    if(m_discontinuous) {
        std::vector<Clip> clips = m_runs;
        if(!m_run.empty() && m_run[0].size() >= minFrames()) {
            clips.push_back({.channels = m_run, .sampleRate = m_sampleRate});
        }
        return clips;
    }

    // The exact plan for the length actually read; a window must lie inside
    // one capture (it does unless the estimated length was far off). Like
    // lossprint, windows that received less than the minimum are dropped.
    std::vector<Clip> clips;
    if(m_position < minFrames()) {
        return clips;
    }
    for(const auto& span : windowPlan(static_cast<std::size_t>(m_position), m_sampleRate)) {
        const uint64_t end = std::min<uint64_t>(span.start + span.length, m_position);
        const auto it      = std::ranges::find_if(m_captures, [&](const Capture& capture) {
            return capture.start <= span.start && end <= capture.start + capture.channels[0].size();
        });
        if(it == m_captures.end() || end - span.start < minFrames()) {
            continue;
        }
        Clip clip{.channels = {}, .sampleRate = m_sampleRate};
        const auto from = static_cast<std::ptrdiff_t>(span.start - it->start);
        const auto to   = static_cast<std::ptrdiff_t>(end - it->start);
        for(const auto& channel : it->channels) {
            clip.channels.emplace_back(channel.begin() + from, channel.begin() + to);
        }
        clips.push_back(std::move(clip));
    }
    return clips;
}

} // namespace Fooyin::FakeBitrate::Lossprint
