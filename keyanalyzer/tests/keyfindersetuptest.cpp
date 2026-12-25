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

#include "detectors/keyfindersetup.h"

#include <keyfinder.h>

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <initializer_list>
#include <numbers>
#include <thread>
#include <vector>

namespace Fooyin::KeyAnalyzer {

namespace {

KeyFinder::key_t keyOfChord(std::initializer_list<int> midiNotes)
{
    constexpr int SampleRate = 44100;
    constexpr int Frames     = SampleRate * 2;

    KeyFinder::AudioData audio;
    audio.setChannels(1);
    audio.setFrameRate(SampleRate);
    audio.addToSampleCount(Frames);
    for(int i{0}; i < Frames; ++i) {
        double sample{0.0};
        for(const int note : midiNotes) {
            const double frequency = 440.0 * std::pow(2.0, (note - 69) / 12.0);
            sample += 0.1 * std::sin(2.0 * std::numbers::pi * frequency * i / SampleRate);
        }
        audio.setSample(static_cast<unsigned int>(i), sample);
    }
    return KeyFinder::KeyFinder{}.keyOfAudio(audio);
}

} // namespace

TEST(KeyFinderSetup, CanRunRepeatedly)
{
    prepareKeyFinder();
    prepareKeyFinder();
    EXPECT_EQ(keyOfChord({48, 52, 55, 60}), KeyFinder::C_MAJOR);
}

TEST(KeyFinderSetup, AnalysesOnSeveralThreads)
{
    prepareKeyFinder();

    std::atomic<int> wrong{0};
    std::vector<std::jthread> threads;
    for(int i{0}; i < 4; ++i) {
        threads.emplace_back([&wrong] {
            for(int run{0}; run < 4; ++run) {
                if(keyOfChord({48, 52, 55, 60}) != KeyFinder::C_MAJOR
                   || keyOfChord({57, 60, 64, 69}) != KeyFinder::A_MINOR) {
                    ++wrong;
                }
            }
        });
    }
    threads.clear();
    EXPECT_EQ(wrong, 0);
}

} // namespace Fooyin::KeyAnalyzer
