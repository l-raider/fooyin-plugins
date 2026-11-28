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

#include "onnxweights.h"

#include <array>
#include <cstddef>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Fooyin::BpmAnalyzer::BeatThis {

//! Frames per model pass and frames dropped at either side of a pass (beat_this inference.py).
constexpr std::size_t ChunkFrames  = 1500;
constexpr std::size_t BorderFrames = 6;

/*!
 * Chunk starts of beat_this's split_piece(chunk 1500, border 6,
 * avoid_short_end): every 1488 frames from -6, the last one moved to end at
 * the end of the piece. Starts may be negative (zero padding).
 */
[[nodiscard]] std::vector<std::ptrdiff_t> chunkStarts(std::size_t frames);

/*!
 * The Beat This! small0 network (beat_this/model/beat_tracker.py and
 * roformer.py) in float32: a stem convolution, three frontend blocks of
 * frequency- and time-directed attention with a strided convolution, six
 * pre-norm transformer layers with rotary embeddings and gated attention,
 * and a summing beat/downbeat head. BatchNorms are folded into the
 * neighbouring convolutions at load time, except the input BatchNorm1d,
 * which precedes zero padding.
 *
 * Immutable after loading; run() and logits() may be called from several
 * threads at once.
 */
class Model
{
public:
    //! The embedded small0 weights, loaded once; nullptr when they fail their checks.
    [[nodiscard]] static const Model* embedded();
    [[nodiscard]] static std::span<const std::byte> embeddedBytes();
    //! A model from export_weights.py's tensors; fails on a missing or misshapen tensor.
    [[nodiscard]] static std::expected<Model, std::string> fromTensors(std::map<std::string, Tensor> tensors);

    /*!
     * One pass over a (frames, 128) log-mel spectrogram, row-major. Returns
     * 2·frames logits: the beat logits (beat + downbeat outputs, as SumHead),
     * then the downbeat logits. Empty when @p cancelled returned true (it is
     * polled between the network's stages, about every 0.1 s).
     */
    [[nodiscard]] std::vector<float> run(std::span<const float> spectrogram, std::size_t frames,
                                         const std::function<bool()>& cancelled = {}) const;

    /*!
     * beat_this's split_predict_aggregate(): passes over chunks of 1500
     * frames, zero padded at the piece's edges, keeping each chunk's middle
     * and the earlier chunk where they overlap. Same layout as run(), or
     * nullopt when @p cancelled returned true.
     */
    [[nodiscard]] std::optional<std::vector<float>> logits(std::span<const float> spectrogram, std::size_t frames,
                                                           const std::function<bool()>& cancelled = {}) const;

    // ---- Parts, for the tests ----

    //! Main transformer layer @p layer's attention (without the residual) on (n, 128) input.
    [[nodiscard]] std::vector<float> mainAttention(std::size_t layer, std::span<const float> input,
                                                   std::size_t n) const;
    //! Frontend block @p block's PartialFTTransformer on (channels, bins, frames) input, same layout out.
    [[nodiscard]] std::vector<float> frontendPartial(std::size_t block, std::span<const float> input,
                                                     std::size_t bins, std::size_t frames) const;

    struct Linear
    {
        std::size_t in{0};
        std::size_t out{0};
        std::size_t ld{0};         //!< out rounded up to whole 16-float tiles
        std::vector<float> weights; //!< transposed: in rows of ld
        std::vector<float> bias;    //!< ld, zero without a bias
    };

    struct Attention
    {
        std::size_t dim{0};
        std::size_t heads{0};
        std::vector<float> norm; //!< RMSNorm gamma · sqrt(dim)
        Linear qkv;
        Linear gates;
        Linear out;
    };

    struct FeedForward
    {
        std::vector<float> norm;
        Linear up;
        Linear down;
    };

    struct Block
    {
        Attention attnF;
        FeedForward ffF;
        Attention attnT;
        FeedForward ffT;
        Linear conv; //!< (2·3·in) → out, im2col order (kf, kt, in), BatchNorm folded
    };

private:
    Model() = default;

    std::vector<float> m_inputScale; //!< stem BatchNorm1d over the 128 bins
    std::vector<float> m_inputShift;
    Linear m_stem;                   //!< 4·3 → 32, BatchNorm2d folded
    std::array<Block, 3> m_blocks;
    Linear m_project;                //!< 1024 → 128
    std::array<Attention, 6> m_attention;
    std::array<FeedForward, 6> m_feedForward;
    std::vector<float> m_finalNorm;
    Linear m_head;                   //!< 128 → 2 (beat, downbeat)
    std::vector<float> m_rotaryFreqs; //!< 16
};

} // namespace Fooyin::BpmAnalyzer::BeatThis
