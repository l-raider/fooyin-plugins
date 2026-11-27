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

#include "encodertable.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>
#include <ranges>

namespace Fooyin::FakeBitrate {

std::vector<SourceCandidate> estimateSources(double cutoffHz, double toleranceScale)
{
    auto candidates = EncoderProfiles
                    | std::views::transform([cutoffHz](const EncoderProfile& profile) {
                          return SourceCandidate{
                              .profile    = &profile,
                              .distanceHz = static_cast<int>(std::lround(std::abs(cutoffHz - profile.edgeHz)))};
                      })
                    | std::views::filter([toleranceScale](const SourceCandidate& candidate) {
                          return candidate.distanceHz <= candidate.profile->toleranceHz * toleranceScale;
                      })
                    | std::ranges::to<std::vector>();

    std::ranges::stable_sort(candidates, std::less{}, &SourceCandidate::distanceHz);
    return candidates;
}

std::string describeSources(const std::vector<SourceCandidate>& candidates, std::size_t maxItems)
{
    std::string result;
    for(const auto& candidate : candidates | std::views::take(maxItems)) {
        if(!result.empty()) {
            result += " / ";
        }
        result += candidate.profile->label;
    }
    return result;
}

std::optional<int> expectedMinimumEdgeHz(CodecFamily family, int declaredKbps)
{
    if(declaredKbps <= 0) {
        return {};
    }

    // Highest CBR class not above the declared bitrate (5 % slack for
    // container overhead). VBR averages vary too much to define a class.
    const auto atOrBelow = [&](const EncoderProfile& p) {
        return p.family == family && !p.isVbr && p.nominalKbps <= declaredKbps * 105 / 100;
    };

    std::optional<int> bestKbps;
    for(const auto& profile : EncoderProfiles | std::views::filter(atOrBelow)) {
        bestKbps = std::max(bestKbps.value_or(0), profile.nominalKbps);
    }
    if(!bestKbps) {
        return {};
    }

    std::optional<int> minimumEdge;
    for(const auto& profile : EncoderProfiles | std::views::filter(atOrBelow)) {
        if(profile.nominalKbps == *bestKbps) {
            minimumEdge = std::min(minimumEdge.value_or(profile.edgeHz), profile.edgeHz);
        }
    }
    return minimumEdge;
}

std::optional<int> estimateTrueKbps(CodecFamily family, double cutoffHz, double toleranceScale)
{
    std::optional<int> best;
    int bestDistance{0};
    for(const auto& profile : EncoderProfiles) {
        // Bitrate classes are CBR; VBR averages vary per track.
        if(profile.family != family || profile.isVbr) {
            continue;
        }
        const int distance = static_cast<int>(std::lround(std::abs(cutoffHz - profile.edgeHz)));
        if(distance > profile.toleranceHz * toleranceScale) {
            continue;
        }
        if(!best || distance < bestDistance) {
            best         = profile.nominalKbps;
            bestDistance = distance;
        }
    }
    return best;
}

std::string_view codecFamilyName(CodecFamily family)
{
    switch(family) {
        case CodecFamily::Mp3:
            return "MP3";
        case CodecFamily::Aac:
            return "AAC";
        case CodecFamily::Vorbis:
            return "Vorbis";
        case CodecFamily::Opus:
            return "Opus";
    }
    return {};
}

std::string describeGridSource(CodecFamily family, const std::vector<SourceCandidate>& candidates, bool hasWall)
{
    std::vector<SourceCandidate> sameFamily;
    std::ranges::copy_if(candidates, std::back_inserter(sameFamily),
                         [family](const SourceCandidate& c) { return c.profile->family == family; });
    if(!sameFamily.empty()) {
        return describeSources(sameFamily);
    }
    if(hasWall) {
        return std::string{codecFamilyName(family)};
    }
    switch(family) {
        case CodecFamily::Mp3:
            return "MP3 V0 / no lowpass";
        case CodecFamily::Aac:
            return "AAC 256k+ / no lowpass";
        case CodecFamily::Vorbis:
            return "Vorbis q6+ / no lowpass";
        case CodecFamily::Opus:
            break;
    }
    return std::string{codecFamilyName(family)};
}

std::optional<CodecFamily> codecFamilyFromName(std::string_view codec)
{
    std::string lower;
    lower.reserve(codec.size());
    for(const char c : codec) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }

    if(lower.contains("mp3") || lower.contains("mpeg-1 layer 3") || lower.contains("mpeg audio")) {
        return CodecFamily::Mp3;
    }
    if(lower.contains("aac") || lower.contains("mp4a")) {
        return CodecFamily::Aac;
    }
    if(lower.contains("vorbis")) {
        return CodecFamily::Vorbis;
    }
    if(lower.contains("opus")) {
        return CodecFamily::Opus;
    }
    return {};
}

} // namespace Fooyin::FakeBitrate
