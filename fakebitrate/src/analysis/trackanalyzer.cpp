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

#include "trackanalyzer.h"

#include "analysis/cellprofile.h"
#include "analysis/cutoffdetector.h"
#include "analysis/verdict.h"

#include <cmath>

namespace Fooyin::FakeBitrate {

TrackAnalyzer::TrackAnalyzer(const StreamInfo& stream, const AnalysisOptions& options)
    : m_stream{stream}
    , m_options{options}
    , m_accumulator{stream.sampleRate, stream.channels, options.params}
{
    if(stream.lossless && options.checkCodecGrid && stream.sampleRate > 0 && stream.channels > 0) {
        const auto framesFor = [&stream](double seconds) {
            return static_cast<uint64_t>(std::llround(seconds * stream.sampleRate));
        };
        m_excerpt.emplace(stream.channels, framesFor(options.params.gridExcerptSeconds),
                          framesFor(options.params.gridMinSeconds));
    }
    // On lossy input only the bitrate estimate is used, and only for the
    // families it was validated on.
    const bool lossyCandidate = !stream.lossless && options.checkLossy && options.useLossprintLossy
                             && stream.declaredKbps > 0
                             && (stream.lossyFamily == CodecFamily::Mp3 || stream.lossyFamily == CodecFamily::Aac);
    const bool wanted = stream.lossless ? options.useLossprint : lossyCandidate;
    if(wanted && stream.sampleRate > 0 && Lossprint::Model::embedded()) {
        Lossprint::ClipCollector collector{stream.channels, static_cast<uint32_t>(stream.sampleRate),
                                           stream.estimatedFrames};
        if(collector.isActive()) {
            m_lossprint.emplace(std::move(collector));
        }
    }
}

bool TrackAnalyzer::isValid() const
{
    return m_accumulator.isValid();
}

void TrackAnalyzer::addFloat(std::span<const float> interleaved)
{
    m_accumulator.addInterleaved(interleaved);
    if(m_excerpt) {
        m_excerpt->add(interleaved);
    }
    if(m_lossprint) {
        m_lossprint->add(interleaved);
    }
}

void TrackAnalyzer::addLeftAligned(std::span<const int32_t> samples)
{
    m_bits.addLeftAligned(samples);
}

void TrackAnalyzer::addS16(std::span<const int16_t> samples)
{
    m_bits.addS16(samples);
}

void TrackAnalyzer::markDiscontinuity()
{
    m_accumulator.markDiscontinuity();
    if(m_excerpt) {
        m_excerpt->markDiscontinuity();
    }
    if(m_lossprint) {
        m_lossprint->markDiscontinuity();
    }
}

AnalysisResult TrackAnalyzer::finish()
{
    const SpectrumSummary summary = m_accumulator.finish();

    VerdictInputs inputs;
    inputs.stream      = m_stream;
    inputs.checkLossy  = m_options.checkLossy;
    inputs.checkHiRes  = m_options.checkHiRes;
    inputs.secondsSeen = summary.secondsSeen();
    inputs.windowsUsed = summary.windowsUsed;
    inputs.cutoff      = CutoffDetector{m_options.params}.analyse(summary);
    inputs.hires       = HiResDetector{m_options.params}.analyse(summary);
    if(m_excerpt) {
        inputs.grid = Grid::analyse(m_excerpt->excerpt(), m_stream.sampleRate);
    }
    inputs.bits        = {.containerBits = m_stream.containerBits, .effectiveBits = m_bits.effectiveBits()};
    if(m_lossprint) {
        const auto clips = m_lossprint->clips();
        if(const auto score = Lossprint::score(*Lossprint::Model::embedded(), clips)) {
            inputs.classifier = ClassifierReading{
                .probability = score->transcodeProbability,
                .encoder     = std::string{Lossprint::encoderName(score->mostLikelyEncoder().first)},
                .bitrateKbps = score->bitrateKbps,
                .windows     = score->windows};
        }
    }

    AnalysisResult result = decide(inputs, m_options.params);

    if(summary.windowsUsed > 0) {
        result.cellHz          = m_options.params.cellHz;
        result.spectrumCellsDb = cellsFromPower(summary.meanPower, summary.binHz(), result.cellHz);
        clampCells(result.spectrumCellsDb, inputs.cutoff.midRefDb - m_options.params.clampBelowMidDb);
    }
    return result;
}

} // namespace Fooyin::FakeBitrate
