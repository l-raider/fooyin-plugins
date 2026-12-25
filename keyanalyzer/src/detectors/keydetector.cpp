/*
 * Fooyin Key Analyzer Plugin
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

#include "keydetector.h"

#include "keyfinderdetector.h"
#include "queenmarykeydetector.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace Fooyin::KeyAnalyzer {

namespace {

bool isAudibleEnergy(double energy, uint64_t frames)
{
    // 10^(dB/10) is the mean square at that RMS level.
    static const double threshold = std::pow(10.0, SilenceDbfs / 10.0);
    return frames > 0 && energy > threshold * static_cast<double>(frames);
}

} // namespace

bool isAudible(std::span<const double> mono)
{
    double energy{0.0};
    for(const double sample : mono) {
        energy += sample * sample;
    }
    return isAudibleEnergy(energy, mono.size());
}

AudibleTime::AudibleTime(int sampleRate)
    : m_blockFrames{std::max<uint64_t>(1, static_cast<uint64_t>(sampleRate) * 7 / 10)}
    , m_neededFrames{static_cast<uint64_t>(sampleRate) * MinAudibleSeconds}
{ }

void AudibleTime::add(std::span<const double> mono)
{
    for(const double sample : mono) {
        m_energy += sample * sample;
        if(++m_frames == m_blockFrames) {
            endBlock();
        }
    }
}

void AudibleTime::finish()
{
    endBlock();
}

bool AudibleTime::isEnough() const
{
    return m_audibleFrames >= m_neededFrames;
}

void AudibleTime::endBlock()
{
    if(isAudibleEnergy(m_energy, m_frames)) {
        m_audibleFrames += m_frames;
    }
    m_energy = 0.0;
    m_frames = 0;
}

int minimumSampleRate(KeyAlgorithm algorithm)
{
    switch(algorithm) {
        case KeyAlgorithm::KeyFinder:
            return KeyFinderDetector::MinSampleRate;
        case KeyAlgorithm::QueenMary:
            return QueenMaryKeyDetector::MinSampleRate;
    }
    return QueenMaryKeyDetector::MinSampleRate;
}

std::unique_ptr<KeyDetector> makeDetector(KeyAlgorithm algorithm, int sampleRate, int channels)
{
    if(channels < 1) {
        throw std::invalid_argument{"no audio channels"};
    }
    if(sampleRate < minimumSampleRate(algorithm)) {
        throw std::invalid_argument{"sample rate below " + std::to_string(minimumSampleRate(algorithm)) + " Hz"};
    }
    switch(algorithm) {
        case KeyAlgorithm::KeyFinder:
            return std::make_unique<KeyFinderDetector>(sampleRate, channels);
        case KeyAlgorithm::QueenMary:
            return std::make_unique<QueenMaryKeyDetector>(sampleRate, channels);
    }
    throw std::invalid_argument{"unknown key detection algorithm"};
}

void appendMonoMix(std::span<const float> interleaved, int channels, std::vector<double>& mono)
{
    if(channels < 1) {
        return;
    }
    const auto width         = static_cast<std::size_t>(channels);
    const std::size_t frames = interleaved.size() / width;
    mono.reserve(mono.size() + frames);
    for(std::size_t frame{0}; frame < frames; ++frame) {
        double sum{0.0};
        for(const float sample : interleaved.subspan(frame * width, width)) {
            sum += std::isfinite(sample) ? static_cast<double>(sample) : 0.0;
        }
        mono.push_back(sum / channels);
    }
}

} // namespace Fooyin::KeyAnalyzer
