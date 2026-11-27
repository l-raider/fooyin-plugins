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

#include "onnxweights.h"

#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace Fooyin::FakeBitrate::Lossprint {

constexpr int FamilyCount = 7;

//! The model's outputs for one window.
struct WindowScore
{
    float transcodeProbability{0.0F};
    std::array<float, FamilyCount> familyProbabilities{};
    float bitrateKbps{0.0F};
};

/*!
 * The lossprint 1.0 network (model.onnx, opset 17), evaluated directly:
 *
 *   4 × [Conv 3×3 pad 1 (BN folded) → ReLU → MaxPool (4,2),(4,2),(4,2),(4,1)]
 *   → [T, 128·4] (feature = channel·4 + row)
 *   → 2 × bidirectional LSTM (hidden 128, ONNX gate order i, o, f, c, zero state)
 *   → mean ‖ max over time → Gemm 512→256 → ReLU
 *   → sigmoid(Gemm 256→1), softmax(Gemm 256→7), 64 · 2^(Gemm 256→1).
 */
class Model
{
public:
    //! Builds the network from ONNX initializers; fails when a tensor is missing or misshapen.
    static std::expected<Model, std::string> fromTensors(std::map<std::string, Tensor> tensors);
    //! The model embedded in the plugin (checksum-verified); nullptr when it cannot be loaded.
    static const Model* embedded();
    //! Bytes of the embedded model.onnx.
    static std::span<const std::byte> embeddedBytes();

    //! Scores one [4, 1024, frames] window.
    [[nodiscard]] WindowScore run(std::span<const float> window, std::size_t frames) const;

private:
    struct ConvLayer
    {
        int inChannels{0};
        int outChannels{0};
        int poolRows{0};
        int poolColumns{0};
        std::vector<float> weights;  // [out][in·9]
        std::vector<float> bias;
    };
    struct LstmLayer
    {
        int input{0};
        // Per direction: W [4H][input], R [4H][H], bias Wb + Rb [4H].
        std::array<std::vector<float>, 2> w;
        std::array<std::vector<float>, 2> r;
        std::array<std::vector<float>, 2> bias;
    };

    std::array<ConvLayer, 4> m_convs;
    std::array<LstmLayer, 2> m_lstms;
    std::vector<float> m_fcWeights;  // [256][512]
    std::vector<float> m_fcBias;
    std::vector<float> m_headP;      // [256]
    float m_headPBias{0.0F};
    std::vector<float> m_headFamily;  // [7][256]
    std::vector<float> m_headFamilyBias;
    std::vector<float> m_headKbps;  // [256]
    float m_headKbpsBias{0.0F};
};

} // namespace Fooyin::FakeBitrate::Lossprint
