/*
 * Fooyin BPM Analyzer Plugin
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

#include "beatthisdetector.h"

#include "beatthis/frontend.h"
#include "beatthis/model.h"
#include "beatthis/postprocessor.h"

#include <algorithm>
#include <stdexcept>

namespace Fooyin::BpmAnalyzer {

namespace {

//! Frames each model pass adds to the previous ones (chunk minus both borders).
constexpr std::size_t PassFrames = BeatThis::ChunkFrames - 2 * BeatThis::BorderFrames;
//! A last pass adding at most this many frames (7.4 s) is skipped.
constexpr std::size_t SkippedTail = PassFrames / 4;

} // namespace

BeatThisDetector::BeatThisDetector(int sampleRate, int channels)
    : m_channels{channels}
    , m_resampler{std::max(sampleRate, 1), BeatThis::SampleRate}
{
    if(sampleRate < MinSampleRate || channels < 1) {
        throw std::invalid_argument{"unsupported audio format for Beat This!"};
    }
}

void BeatThisDetector::addSamples(std::span<const float> interleaved)
{
    if(m_finished) {
        return;
    }
    m_mono.clear();
    appendMonoMix(interleaved, m_channels, m_mono);
    m_resampler.process(m_mono, m_samples);
}

std::size_t BeatThisDetector::analysedFrames(std::size_t frames)
{
    // A multiple of PassFrames needs exactly frames / PassFrames passes
    // (chunkStarts() moves the last one to end at the end).
    const std::size_t tail = frames % PassFrames;
    if(frames > PassFrames && tail <= SkippedTail) {
        return frames - tail;
    }
    return frames;
}

std::optional<double> BeatThisDetector::finish(const CancelCheck& cancelled)
{
    if(m_finished) {
        return BeatThis::tempoFromBeats(m_beats);
    }
    m_finished = true;
    if(cancelled && cancelled()) {
        return {};
    }

    const BeatThis::Model* model = BeatThis::Model::embedded();
    if(!model) {
        throw std::runtime_error{"the Beat This! weights failed to load"};
    }

    m_resampler.finish(m_samples);
    const std::vector<float> mel = BeatThis::logMelSpectrogram(m_samples);
    m_samples                    = {};
    m_mono                       = {};
    const std::size_t frames     = analysedFrames(mel.size() / BeatThis::MelBands);
    if(frames == 0) {
        return {};
    }

    const auto logits = model->logits(std::span{mel}.first(frames * BeatThis::MelBands), frames, cancelled);
    if(!logits || (cancelled && cancelled())) {
        return {};
    }
    m_beats = BeatThis::postprocess(*logits, frames).beats;
    return BeatThis::tempoFromBeats(m_beats);
}

std::vector<double> BeatThisDetector::beats() const
{
    return m_beats;
}

} // namespace Fooyin::BpmAnalyzer
