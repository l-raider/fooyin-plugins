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

#pragma once

// Copied from fakebitrate/src/lossprint/onnxweights.h (same repository);
// the plugins build separately, so neither links the other's code.

#include <cstdint>
#include <expected>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace Fooyin::BpmAnalyzer::BeatThis {

//! One float32 weight tensor.
struct Tensor
{
    std::vector<int64_t> dims;
    std::vector<float> values;

    //! Product of the dims; SIZE_MAX for a negative dim or on overflow (never a valid size).
    [[nodiscard]] std::size_t elementCount() const;
};

/*!
 * Reads the float32 initializers (weights) of an ONNX model.
 *
 * A minimal protobuf decoder: ModelProto.graph (7) → GraphProto.initializer
 * (5) → TensorProto {dims (1), data_type (2), float_data (4), name (8),
 * raw_data (9)}. Everything else in the file is skipped. Fails on malformed
 * input or on initializers that are not float32.
 */
[[nodiscard]] std::expected<std::map<std::string, Tensor>, std::string>
readOnnxInitializers(std::span<const std::byte> model);

} // namespace Fooyin::BpmAnalyzer::BeatThis
