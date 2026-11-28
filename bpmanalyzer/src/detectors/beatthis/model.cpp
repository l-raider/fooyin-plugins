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

#include "model.h"

namespace Fooyin::BpmAnalyzer::BeatThis {

// Stub: the tests in beatthismodeltest.cpp fail until the model exists.

std::vector<std::ptrdiff_t> chunkStarts(std::size_t /*frames*/)
{
    return {};
}

const Model* Model::embedded()
{
    return nullptr;
}

std::span<const std::byte> Model::embeddedBytes()
{
    return {};
}

std::expected<Model, std::string> Model::fromTensors(std::map<std::string, Tensor> /*tensors*/)
{
    return std::unexpected{std::string{"not implemented"}};
}

std::vector<float> Model::run(std::span<const float> /*spectrogram*/, std::size_t /*frames*/) const
{
    return {};
}

std::optional<std::vector<float>> Model::logits(std::span<const float> /*spectrogram*/, std::size_t /*frames*/,
                                                const std::function<bool()>& /*cancelled*/) const
{
    return {};
}

std::vector<float> Model::mainAttention(std::size_t /*layer*/, std::span<const float> /*input*/, std::size_t /*n*/) const
{
    return {};
}

std::vector<float> Model::frontendPartial(std::size_t /*block*/, std::span<const float> /*input*/, std::size_t /*bins*/,
                                          std::size_t /*frames*/) const
{
    return {};
}

} // namespace Fooyin::BpmAnalyzer::BeatThis
