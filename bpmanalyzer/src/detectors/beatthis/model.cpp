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

// A port of Beat This! (MIT licence, CPJKU: beat_this/model/beat_tracker.py,
// roformer.py and inference.py) for the small0 checkpoint.

#include "model.h"

#include "frontend.h"
#include "vecmath.h"

#include <QByteArrayView>
#include <QCryptographicHash>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <tuple>

namespace Fooyin::BpmAnalyzer::BeatThis {

namespace {

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wc++26-extensions"
#endif
alignas(64) constexpr unsigned char EmbeddedWeights[] = {
#embed "../../../models/beatthis/small0.onnx"
};
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

//! SHA-256 of models/beatthis/small0.onnx (export_weights.py's output).
constexpr auto EmbeddedSha256 = "4d4021d2a6aa88a9124cc428893e78596eb08535daba7e5ba3c9bc89dda78f7b";

constexpr std::size_t Tile         = 16;
constexpr std::size_t HeadDim      = 32;
constexpr std::size_t RotaryPairs  = HeadDim / 2;
constexpr std::size_t StemChannels = 32;
constexpr std::size_t StemBins     = MelBands / 4;
constexpr std::size_t ModelDim     = 128;
constexpr std::size_t Layers       = 6;
constexpr float BatchNormEps       = 1e-5F;
constexpr float NormEps            = 1e-12F;
//! Rows per tile of the position-wise layers (feed-forward), to stay in cache.
constexpr std::size_t RowTile = 256;

std::size_t roundUp(std::size_t n, std::size_t multiple)
{
    return (n + multiple - 1) / multiple * multiple;
}

using Vec::V8;

// ---- Kernels ----

/*!
 * y[r·ldy + c] = bias[c] + Σ_k x[r·ldx + k] · w[k·ld + c] for r < rows and
 * c < ld (a multiple of 16).
 */
BEATTHIS_KERNEL void gemm(const float* x, std::size_t ldx, std::size_t rows, std::size_t depth, const float* w,
                          std::size_t ld, const float* bias, float* y, std::size_t ldy)
{
    // Six rows by 16 columns: twelve independent accumulators keep both FMA
    // pipes busy (five-cycle latency), with 8 loads per 12 multiply-adds.
    constexpr std::size_t Rows = 6;
    std::size_t r{0};
    for(; r + Rows <= rows; r += Rows) {
        const float* xr[Rows];
        for(std::size_t i{0}; i < Rows; ++i) {
            xr[i] = x + (r + i) * ldx;
        }
        for(std::size_t c{0}; c < ld; c += Tile) {
            const V8 b0 = Vec::load(bias + c);
            const V8 b1 = Vec::load(bias + c + 8);
            V8 acc[Rows][2];
            for(std::size_t i{0}; i < Rows; ++i) {
                acc[i][0] = b0;
                acc[i][1] = b1;
            }
            const float* wk = w + c;
            for(std::size_t k{0}; k < depth; ++k, wk += ld) {
                const V8 w0 = Vec::load(wk);
                const V8 w1 = Vec::load(wk + 8);
                for(std::size_t i{0}; i < Rows; ++i) {
                    acc[i][0] += xr[i][k] * w0;
                    acc[i][1] += xr[i][k] * w1;
                }
            }
            for(std::size_t i{0}; i < Rows; ++i) {
                float* out = y + (r + i) * ldy + c;
                Vec::store(out, acc[i][0]);
                Vec::store(out + 8, acc[i][1]);
            }
        }
    }
    for(; r < rows; ++r) {
        const float* x0 = x + r * ldx;
        for(std::size_t c{0}; c < ld; c += Tile) {
            V8 a0           = Vec::load(bias + c);
            V8 a1           = Vec::load(bias + c + 8);
            const float* wk = w + c;
            for(std::size_t k{0}; k < depth; ++k, wk += ld) {
                a0 += x0[k] * Vec::load(wk);
                a1 += x0[k] * Vec::load(wk + 8);
            }
            Vec::store(y + r * ldy + c, a0);
            Vec::store(y + r * ldy + c + 8, a1);
        }
    }
}

//! nn.GELU() in place over @p n floats.
BEATTHIS_KERNEL void geluInPlace(float* x, std::size_t n)
{
    std::size_t i{0};
    for(; i + 8 <= n; i += 8) {
        Vec::store(x + i, Vec::gelu(Vec::load(x + i)));
    }
    if(i < n) {
        float tail[8]{};
        std::memcpy(tail, x + i, (n - i) * sizeof(float));
        Vec::store(tail, Vec::gelu(Vec::load(tail)));
        std::memcpy(x + i, tail, (n - i) * sizeof(float));
    }
}

/*!
 * RMSNorm: out = x / max(‖x‖, 1e-12) · gamma (gamma pre-scaled by sqrt(dim))
 * for @p rows rows of @p dim floats.
 */
void rmsNorm(const float* x, std::size_t rows, std::size_t dim, const float* gamma, float* out)
{
    for(std::size_t r{0}; r < rows; ++r) {
        const float* in = x + r * dim;
        float sum{0.0F};
        for(std::size_t i{0}; i < dim; ++i) {
            sum += in[i] * in[i];
        }
        const float scale = 1.0F / std::max(std::sqrt(sum), NormEps);
        float* o          = out + r * dim;
        for(std::size_t i{0}; i < dim; ++i) {
            o[i] = in[i] * scale * gamma[i];
        }
    }
}

struct Rotary
{
    std::size_t positions{0};
    std::vector<float> cos; //!< positions × 16
    std::vector<float> sin;
};

Rotary makeRotary(std::span<const float> freqs, std::size_t positions)
{
    Rotary rotary;
    rotary.positions = positions;
    rotary.cos.resize(positions * RotaryPairs);
    rotary.sin.resize(positions * RotaryPairs);
    for(std::size_t p{0}; p < positions; ++p) {
        for(std::size_t i{0}; i < RotaryPairs; ++i) {
            // The angle in float32, as rotary_embedding_torch computes it.
            const float angle                    = static_cast<float>(p) * freqs[i];
            rotary.cos[p * RotaryPairs + i] = static_cast<float>(std::cos(static_cast<double>(angle)));
            rotary.sin[p * RotaryPairs + i] = static_cast<float>(std::sin(static_cast<double>(angle)));
        }
    }
    return rotary;
}

/*!
 * Rotates one head's 32 values at @p position: rotary_embedding_torch with
 * interleaved pairs, (x[2i], x[2i+1]) by position · freqs[i].
 */
void rotate(float* x, const Rotary& rotary, std::size_t position)
{
    const float* c = rotary.cos.data() + position * RotaryPairs;
    const float* s = rotary.sin.data() + position * RotaryPairs;
    for(std::size_t i{0}; i < RotaryPairs; ++i) {
        const float a = x[2 * i];
        const float b = x[2 * i + 1];
        x[2 * i]      = a * c[i] - b * s[i];
        x[2 * i + 1]  = b * c[i] + a * s[i];
    }
}

/*!
 * Scaled dot-product attention of one head over one sequence of @p n
 * positions: q, k and v rows of 32 floats @p ld apart; out rows @p ldo
 * apart, scaled by @p gates (one per position, already squashed).
 * @p keys holds 32·roundUp(n, 16) floats, @p values 32·n, @p scores
 * 6·roundUp(n, 16).
 */
BEATTHIS_KERNEL void attendHead(const float* q, const float* k, const float* v, std::size_t ld, std::size_t n,
                                const float* gates, float* out, std::size_t ldo, float* keys, float* values,
                                float* scores)
{
    const std::size_t padded = roundUp(n, 16);
    // Keys transposed, [d][j], zero beyond n; values contiguous, [j][d].
    for(std::size_t d{0}; d < HeadDim; ++d) {
        float* row = keys + d * padded;
        for(std::size_t j{0}; j < n; ++j) {
            row[j] = k[j * ld + d];
        }
        std::fill(row + n, row + padded, 0.0F);
    }
    for(std::size_t j{0}; j < n; ++j) {
        std::memcpy(values + j * HeadDim, v + j * ld, HeadDim * sizeof(float));
    }
    const float scale = 1.0F / std::sqrt(static_cast<float>(HeadDim));
    // Six query rows at a time, 16 keys or values per step: twelve
    // independent accumulators (see gemm()).
    constexpr std::size_t Rows = 6;

    for(std::size_t i0{0}; i0 < n; i0 += Rows) {
        const std::size_t rows = std::min(Rows, n - i0);
        // Rows past n repeat the last one; their results are not stored.
        const float* qr[Rows];
        for(std::size_t r{0}; r < Rows; ++r) {
            qr[r] = q + (i0 + std::min(r, rows - 1)) * ld;
        }
        // ---- scores = q·kᵀ ----
        for(std::size_t j{0}; j < padded; j += 16) {
            V8 acc[Rows][2]{};
            const float* kd = keys + j;
            for(std::size_t d{0}; d < HeadDim; ++d, kd += padded) {
                const V8 k0 = Vec::load(kd);
                const V8 k1 = Vec::load(kd + 8);
                for(std::size_t r{0}; r < Rows; ++r) {
                    acc[r][0] += qr[r][d] * k0;
                    acc[r][1] += qr[r][d] * k1;
                }
            }
            for(std::size_t r{0}; r < Rows; ++r) {
                Vec::store(scores + r * padded + j, acc[r][0] * scale);
                Vec::store(scores + r * padded + j + 8, acc[r][1] * scale);
            }
        }
        // ---- softmax over j < n ----
        float inverse[Rows];
        for(std::size_t r{0}; r < Rows; ++r) {
            float* s = scores + r * padded;
            std::fill(s + n, s + padded, -std::numeric_limits<float>::infinity());
            V8 peak = Vec::load(s);
            for(std::size_t j{8}; j < padded; j += 8) {
                peak = Vec::max(peak, Vec::load(s + j));
            }
            const float top = Vec::horizontalMax(peak);
            V8 sum{};
            for(std::size_t j{0}; j < padded; j += 8) {
                const V8 e = Vec::exp(Vec::load(s + j) - top);
                Vec::store(s + j, e);
                sum += e;
            }
            inverse[r] = 1.0F / Vec::horizontalSum(sum);
        }
        // ---- out = p·v, in two halves of 16 values ----
        for(std::size_t half{0}; half < HeadDim; half += 16) {
            V8 acc[Rows][2]{};
            for(std::size_t j{0}; j < n; ++j) {
                const V8 v0 = Vec::load(values + j * HeadDim + half);
                const V8 v1 = Vec::load(values + j * HeadDim + half + 8);
                for(std::size_t r{0}; r < Rows; ++r) {
                    const float p = scores[r * padded + j];
                    acc[r][0] += p * v0;
                    acc[r][1] += p * v1;
                }
            }
            for(std::size_t r{0}; r < rows; ++r) {
                const std::size_t row = i0 + r;
                const float g         = gates[row] * inverse[r];
                Vec::store(out + row * ldo + half, acc[r][0] * g);
                Vec::store(out + row * ldo + half + 8, acc[r][1] * g);
            }
        }
    }
}

void apply(const Model::Linear& linear, const float* x, std::size_t ldx, std::size_t rows, float* y, std::size_t ldy)
{
    gemm(x, ldx, rows, linear.in, linear.weights.data(), linear.ld, linear.bias.data(), y, ldy);
}

/*!
 * x += Attention(x) (or out = Attention(x) when @p residual is false) for
 * @p sequences sequences of @p length positions, rows of attention.dim.
 */
void attention(const Model::Attention& layer, float* x, std::size_t sequences, std::size_t length,
               const Rotary& rotary, bool residual = true, float* result = nullptr)
{
    const std::size_t dim  = layer.dim;
    const std::size_t rows = sequences * length;
    std::vector<float> normed(rows * dim);
    rmsNorm(x, rows, dim, layer.norm.data(), normed.data());

    std::vector<float> qkv(rows * layer.qkv.ld);
    apply(layer.qkv, normed.data(), dim, rows, qkv.data(), layer.qkv.ld);
    std::vector<float> gates(rows * layer.gates.ld);
    apply(layer.gates, normed.data(), dim, rows, gates.data(), layer.gates.ld);

    // Rotary embeddings on the queries and keys of every head.
    for(std::size_t row{0}; row < rows; ++row) {
        const std::size_t position = row % length;
        float* line                = qkv.data() + row * layer.qkv.ld;
        for(std::size_t h{0}; h < layer.heads; ++h) {
            rotate(line + h * HeadDim, rotary, position);
            rotate(line + dim + h * HeadDim, rotary, position);
        }
    }

    const std::size_t padded = roundUp(length, 16);
    std::vector<float> keys(HeadDim * padded);
    std::vector<float> values(HeadDim * length);
    std::vector<float> scores(6 * padded);
    std::vector<float> headGates(length);
    std::vector<float> attended(rows * dim);
    for(std::size_t s{0}; s < sequences; ++s) {
        const std::size_t first = s * length;
        for(std::size_t h{0}; h < layer.heads; ++h) {
            for(std::size_t p{0}; p < length; ++p) {
                const float g = gates[(first + p) * layer.gates.ld + h];
                headGates[p]  = 1.0F / (1.0F + std::exp(-g));
            }
            const float* base = qkv.data() + first * layer.qkv.ld + h * HeadDim;
            attendHead(base, base + dim, base + 2 * dim, layer.qkv.ld, length, headGates.data(),
                       attended.data() + first * dim + h * HeadDim, dim, keys.data(), values.data(), scores.data());
        }
    }

    std::vector<float> projected(rows * dim);
    apply(layer.out, attended.data(), dim, rows, projected.data(), dim);
    if(!residual) {
        std::ranges::copy(projected, result);
        return;
    }
    for(std::size_t i{0}; i < rows * dim; ++i) {
        x[i] += projected[i];
    }
}

//! x += FeedForward(x) over @p rows rows.
void feedForward(const Model::FeedForward& layer, float* x, std::size_t rows)
{
    const std::size_t dim    = layer.up.in;
    const std::size_t hidden = layer.up.ld;
    std::vector<float> normed(RowTile * dim);
    std::vector<float> inner(RowTile * hidden);
    std::vector<float> out(RowTile * dim);
    for(std::size_t first{0}; first < rows; first += RowTile) {
        const std::size_t count = std::min(RowTile, rows - first);
        float* tile             = x + first * dim;
        rmsNorm(tile, count, dim, layer.norm.data(), normed.data());
        apply(layer.up, normed.data(), dim, count, inner.data(), hidden);
        geluInPlace(inner.data(), count * hidden);
        apply(layer.down, inner.data(), hidden, count, out.data(), dim);
        for(std::size_t i{0}; i < count * dim; ++i) {
            tile[i] += out[i];
        }
    }
}

//! [a][b][c] → [b][a][c].
std::vector<float> swapOuter(const float* x, std::size_t a, std::size_t b, std::size_t c)
{
    std::vector<float> out(a * b * c);
    for(std::size_t i{0}; i < a; ++i) {
        for(std::size_t j{0}; j < b; ++j) {
            std::memcpy(out.data() + (j * a + i) * c, x + (i * b + j) * c, c * sizeof(float));
        }
    }
    return out;
}

/*!
 * PartialFTTransformer on x laid out [bins][frames][channels]: attention and
 * feed-forward across bins for every frame, then across frames for every bin.
 */
void partial(const Model::Block& block, std::vector<float>& x, std::size_t bins, std::size_t frames,
             const Rotary& rotary, const std::function<bool()>& stop = {})
{
    const std::size_t channels = block.attnF.dim;
    std::vector<float> byFrame = swapOuter(x.data(), bins, frames, channels); // [frames][bins][channels]
    attention(block.attnF, byFrame.data(), frames, bins, rotary);
    feedForward(block.ffF, byFrame.data(), frames * bins);
    x = swapOuter(byFrame.data(), frames, bins, channels);
    if(stop && stop()) {
        return; // run() checks again and gives up
    }
    attention(block.attnT, x.data(), bins, frames, rotary);
    feedForward(block.ffT, x.data(), bins * frames);
}

/*!
 * Conv2d(kernel (kernelBins, 3), stride (kernelBins, 1), padding (0, 1)) with
 * its BatchNorm folded in, then GELU, on x [bins][frames][channels]; returns
 * [bins / kernelBins][frames][out].
 */
std::vector<float> convolve(const Model::Linear& conv, const float* x, std::size_t bins, std::size_t frames,
                            std::size_t channels, std::size_t kernelBins)
{
    const std::size_t outBins = bins / kernelBins;
    const std::size_t depth   = kernelBins * 3 * channels;
    const std::size_t out     = conv.ld;
    std::vector<float> columns(frames * depth);
    std::vector<float> result(outBins * frames * out);
    for(std::size_t ob{0}; ob < outBins; ++ob) {
        // columns[t][(kf·3 + kt)·channels + i] = x[ob·kernelBins + kf][t + kt - 1][i], zero outside.
        for(std::size_t t{0}; t < frames; ++t) {
            float* row = columns.data() + t * depth;
            for(std::size_t kf{0}; kf < kernelBins; ++kf) {
                const float* bin = x + (ob * kernelBins + kf) * frames * channels;
                for(std::size_t kt{0}; kt < 3; ++kt) {
                    float* dst = row + (kf * 3 + kt) * channels;
                    if((kt == 0 && t == 0) || (kt == 2 && t + 1 == frames)) {
                        std::fill_n(dst, channels, 0.0F);
                    }
                    else {
                        std::memcpy(dst, bin + (t + kt - 1) * channels, channels * sizeof(float));
                    }
                }
            }
        }
        float* dst = result.data() + ob * frames * out;
        apply(conv, columns.data(), depth, frames, dst, out);
        geluInPlace(dst, frames * out);
    }
    return result;
}

// ---- Loading ----

using TensorMap = std::map<std::string, Tensor>;

std::expected<std::vector<float>, std::string> take(TensorMap& tensors, const std::string& name,
                                                    std::initializer_list<int64_t> dims)
{
    const auto it = tensors.find(name);
    if(it == tensors.end()) {
        return std::unexpected{"missing tensor " + name};
    }
    if(!std::ranges::equal(it->second.dims, dims) || it->second.elementCount() != it->second.values.size()) {
        return std::unexpected{"unexpected shape for " + name};
    }
    return std::move(it->second.values);
}

//! A Linear from a PyTorch (out, in) weight and an optional bias.
Model::Linear makeLinear(std::span<const float> weight, std::span<const float> bias, std::size_t in, std::size_t out)
{
    Model::Linear linear;
    linear.in  = in;
    linear.out = out;
    linear.ld  = roundUp(out, Tile);
    linear.weights.assign(in * linear.ld, 0.0F);
    linear.bias.assign(linear.ld, 0.0F);
    for(std::size_t o{0}; o < out; ++o) {
        for(std::size_t i{0}; i < in; ++i) {
            linear.weights[i * linear.ld + o] = weight[o * in + i];
        }
        if(!bias.empty()) {
            linear.bias[o] = bias[o];
        }
    }
    return linear;
}

class Loader
{
public:
    explicit Loader(TensorMap tensors)
        : m_tensors{std::move(tensors)}
    { }

    std::vector<float> get(const std::string& name, std::initializer_list<int64_t> dims)
    {
        auto values = take(m_tensors, name, dims);
        if(!values) {
            if(m_error.empty()) {
                m_error = values.error();
            }
            int64_t count{1};
            for(const int64_t d : dims) {
                count *= d;
            }
            return std::vector<float>(static_cast<std::size_t>(count), 0.0F);
        }
        return std::move(*values);
    }

    std::vector<float> norm(const std::string& name, std::size_t dim)
    {
        auto gamma        = get(name, {static_cast<int64_t>(dim)});
        const float scale = std::sqrt(static_cast<float>(dim));
        for(float& g : gamma) {
            g *= scale;
        }
        return gamma;
    }

    Model::Linear linear(const std::string& prefix, std::size_t in, std::size_t out, bool bias)
    {
        const auto weight = get(prefix + ".weight", {static_cast<int64_t>(out), static_cast<int64_t>(in)});
        const auto b      = bias ? get(prefix + ".bias", {static_cast<int64_t>(out)}) : std::vector<float>{};
        return makeLinear(weight, b, in, out);
    }

    Model::Attention attention(const std::string& prefix, std::size_t dim)
    {
        Model::Attention layer;
        layer.dim   = dim;
        layer.heads = dim / HeadDim;
        layer.norm  = norm(prefix + ".norm.gamma", dim);
        layer.qkv   = linear(prefix + ".to_qkv", dim, 3 * dim, false);
        layer.gates = linear(prefix + ".to_gates", dim, layer.heads, true);
        layer.out   = linear(prefix + ".to_out.0", dim, dim, false);
        return layer;
    }

    Model::FeedForward feedForward(const std::string& prefix, std::size_t dim)
    {
        Model::FeedForward layer;
        layer.norm = norm(prefix + ".net.0.gamma", dim);
        layer.up   = linear(prefix + ".net.1", dim, 4 * dim, true);
        layer.down = linear(prefix + ".net.4", 4 * dim, dim, true);
        return layer;
    }

    //! BatchNorm (eval) as y = x·scale + shift.
    std::pair<std::vector<float>, std::vector<float>> batchNorm(const std::string& prefix, std::size_t dim)
    {
        const auto d      = static_cast<int64_t>(dim);
        const auto weight = get(prefix + ".weight", {d});
        const auto bias   = get(prefix + ".bias", {d});
        const auto mean   = get(prefix + ".running_mean", {d});
        const auto var    = get(prefix + ".running_var", {d});
        std::vector<float> scale(dim);
        std::vector<float> shift(dim);
        for(std::size_t i{0}; i < dim; ++i) {
            scale[i] = weight[i] / std::sqrt(var[i] + BatchNormEps);
            shift[i] = bias[i] - mean[i] * scale[i];
        }
        return {scale, shift};
    }

    /*!
     * Conv2d (out, in, kernelBins, 3) without bias followed by a BatchNorm,
     * as a Linear over im2col rows ordered (kf, kt, in).
     */
    Model::Linear conv(const std::string& weightName, const std::string& normPrefix, std::size_t in, std::size_t out,
                       std::size_t kernelBins)
    {
        const auto weight = get(weightName, {static_cast<int64_t>(out), static_cast<int64_t>(in),
                                             static_cast<int64_t>(kernelBins), 3});
        const auto [scale, shift] = batchNorm(normPrefix, out);
        const std::size_t depth   = kernelBins * 3 * in;
        std::vector<float> folded(out * depth);
        for(std::size_t o{0}; o < out; ++o) {
            for(std::size_t i{0}; i < in; ++i) {
                for(std::size_t kf{0}; kf < kernelBins; ++kf) {
                    for(std::size_t kt{0}; kt < 3; ++kt) {
                        folded[o * depth + (kf * 3 + kt) * in + i]
                            = weight[((o * in + i) * kernelBins + kf) * 3 + kt] * scale[o];
                    }
                }
            }
        }
        return makeLinear(folded, shift, depth, out);
    }

    [[nodiscard]] const std::string& error() const
    {
        return m_error;
    }

private:
    TensorMap m_tensors;
    std::string m_error;
};

} // namespace

std::vector<std::ptrdiff_t> chunkStarts(std::size_t frames)
{
    // np.arange(-border, len - border, chunk - 2·border), last moved to len - (chunk - border).
    const auto length = static_cast<std::ptrdiff_t>(frames);
    const auto chunk  = static_cast<std::ptrdiff_t>(ChunkFrames);
    const auto border = static_cast<std::ptrdiff_t>(BorderFrames);
    std::vector<std::ptrdiff_t> starts;
    for(std::ptrdiff_t start = -border; start < length - border; start += chunk - 2 * border) {
        starts.push_back(start);
    }
    if(!starts.empty() && length > chunk - 2 * border) {
        starts.back() = length - (chunk - border);
    }
    return starts;
}

// ---- Model ----

std::expected<Model, std::string> Model::fromTensors(std::map<std::string, Tensor> tensors)
{
    Loader load{std::move(tensors)};
    Model model;

    std::tie(model.m_inputScale, model.m_inputShift) = load.batchNorm("frontend.stem.bn1d", MelBands);
    model.m_stem = load.conv("frontend.stem.conv2d.weight", "frontend.stem.bn2d", 1, StemChannels, 4);

    std::size_t channels{StemChannels};
    for(std::size_t b{0}; b < model.m_blocks.size(); ++b) {
        const std::string prefix = "frontend.blocks." + std::to_string(b);
        auto& block              = model.m_blocks[b];
        block.attnF              = load.attention(prefix + ".partial.attnF", channels);
        block.ffF                = load.feedForward(prefix + ".partial.ffF", channels);
        block.attnT              = load.attention(prefix + ".partial.attnT", channels);
        block.ffT                = load.feedForward(prefix + ".partial.ffT", channels);
        block.conv               = load.conv(prefix + ".conv2d.weight", prefix + ".norm", channels, 2 * channels, 2);
        channels *= 2;
    }
    model.m_project = load.linear("frontend.linear", channels * (StemBins / 8), ModelDim, true);

    for(std::size_t l{0}; l < Layers; ++l) {
        const std::string prefix = "transformer_blocks.layers." + std::to_string(l);
        model.m_attention[l]     = load.attention(prefix + ".0", ModelDim);
        model.m_feedForward[l]   = load.feedForward(prefix + ".1", ModelDim);
    }
    model.m_finalNorm   = load.norm("transformer_blocks.norm.gamma", ModelDim);
    model.m_head        = load.linear("task_heads.beat_downbeat_lin", ModelDim, 2, true);
    model.m_rotaryFreqs = load.get("rotary_embed.freqs", {static_cast<int64_t>(RotaryPairs)});

    if(!load.error().empty()) {
        return std::unexpected{load.error()};
    }
    return model;
}

std::span<const std::byte> Model::embeddedBytes()
{
    return std::as_bytes(std::span{EmbeddedWeights});
}

const Model* Model::embedded()
{
    static const std::optional<Model> model = []() -> std::optional<Model> {
        const auto bytes = embeddedBytes();
        const QByteArray digest
            = QCryptographicHash::hash(QByteArrayView{reinterpret_cast<const char*>(bytes.data()),
                                                      static_cast<qsizetype>(bytes.size())},
                                       QCryptographicHash::Sha256)
                  .toHex();
        if(digest != QByteArrayView{EmbeddedSha256}) {
            return {};
        }
        auto tensors = readOnnxInitializers(bytes);
        if(!tensors) {
            return {};
        }
        auto loaded = fromTensors(std::move(*tensors));
        return loaded ? std::optional<Model>{std::move(*loaded)} : std::nullopt;
    }();
    return model ? &*model : nullptr;
}

std::vector<float> Model::run(std::span<const float> spectrogram, std::size_t frames,
                              const std::function<bool()>& cancelled) const
{
    const auto stop = [&cancelled] { return cancelled && cancelled(); };
    if(frames == 0 || spectrogram.size() < frames * MelBands) {
        return {};
    }
    const Rotary rotary = makeRotary(m_rotaryFreqs, std::max(frames, StemBins));

    // ---- Stem: BatchNorm1d, Conv2d (4, 3) stride (4, 1), BatchNorm2d, GELU ----
    // [bins][frames][1] after the input norm.
    std::vector<float> input(MelBands * frames);
    for(std::size_t t{0}; t < frames; ++t) {
        for(std::size_t f{0}; f < MelBands; ++f) {
            input[f * frames + t] = spectrogram[t * MelBands + f] * m_inputScale[f] + m_inputShift[f];
        }
    }
    std::vector<float> x = convolve(m_stem, input.data(), MelBands, frames, 1, 4); // [32][frames][32]

    // ---- Frontend blocks ----
    std::size_t bins{StemBins};
    std::size_t channels{StemChannels};
    for(const Block& block : m_blocks) {
        if(stop()) {
            return {};
        }
        partial(block, x, bins, frames, rotary, stop);
        if(stop()) {
            return {};
        }
        x = convolve(block.conv, x.data(), bins, frames, channels, 2);
        bins /= 2;
        channels *= 2;
    }

    // ---- "b c f t -> b t (c f)", Linear to 128 ----
    std::vector<float> flat(frames * channels * bins);
    for(std::size_t f{0}; f < bins; ++f) {
        for(std::size_t t{0}; t < frames; ++t) {
            const float* src = x.data() + (f * frames + t) * channels;
            float* dst       = flat.data() + t * channels * bins + f;
            for(std::size_t c{0}; c < channels; ++c) {
                dst[c * bins] = src[c];
            }
        }
    }
    std::vector<float> h(frames * ModelDim);
    apply(m_project, flat.data(), channels * bins, frames, h.data(), ModelDim);

    // ---- Transformer ----
    for(std::size_t l{0}; l < Layers; ++l) {
        if(stop()) {
            return {};
        }
        attention(m_attention[l], h.data(), 1, frames, rotary);
        feedForward(m_feedForward[l], h.data(), frames);
    }
    std::vector<float> normed(frames * ModelDim);
    rmsNorm(h.data(), frames, ModelDim, m_finalNorm.data(), normed.data());

    // ---- SumHead ----
    std::vector<float> head(frames * m_head.ld);
    apply(m_head, normed.data(), ModelDim, frames, head.data(), m_head.ld);
    std::vector<float> logits(2 * frames);
    for(std::size_t t{0}; t < frames; ++t) {
        const float beat      = head[t * m_head.ld];
        const float downbeat  = head[t * m_head.ld + 1];
        logits[t]             = beat + downbeat;
        logits[frames + t]    = downbeat;
    }
    return logits;
}

std::optional<std::vector<float>> Model::logits(std::span<const float> spectrogram, std::size_t frames,
                                                const std::function<bool()>& cancelled) const
{
    if(spectrogram.size() < frames * MelBands) {
        return {};
    }
    // Frames no chunk predicts keep -1000, as aggregate_prediction().
    std::vector<float> result(2 * frames, -1000.0F);
    const auto starts = chunkStarts(frames);
    const auto length = static_cast<std::ptrdiff_t>(frames);
    const auto border = static_cast<std::ptrdiff_t>(BorderFrames);
    const auto chunk  = static_cast<std::ptrdiff_t>(ChunkFrames);

    // keep_first: later chunks first, so earlier ones overwrite the overlap.
    for(auto it = starts.rbegin(); it != starts.rend(); ++it) {
        if(cancelled && cancelled()) {
            return {};
        }
        const std::ptrdiff_t start = *it;
        const std::ptrdiff_t lo    = std::max<std::ptrdiff_t>(start, 0);
        const std::ptrdiff_t hi    = std::min(start + chunk, length);
        const std::ptrdiff_t left  = std::max<std::ptrdiff_t>(0, -start);
        const std::ptrdiff_t right = std::max<std::ptrdiff_t>(0, std::min(border, start + chunk - length));
        const auto size            = static_cast<std::size_t>(left + (hi - lo) + right);

        std::vector<float> padded(size * MelBands, 0.0F);
        std::copy(spectrogram.begin() + lo * static_cast<std::ptrdiff_t>(MelBands),
                  spectrogram.begin() + hi * static_cast<std::ptrdiff_t>(MelBands),
                  padded.begin() + left * static_cast<std::ptrdiff_t>(MelBands));
        const auto out = run(padded, size, cancelled);
        if(out.empty()) {
            return {}; // cancelled
        }
        if(size <= 2 * BorderFrames) {
            continue;
        }

        // pred[border : -border] → piece[start + border : start + chunk - border].
        const std::size_t predicted = size - 2 * BorderFrames;
        const std::ptrdiff_t first  = start + border;
        const std::ptrdiff_t last   = std::min(start + chunk - border, length);
        const auto count            = std::min<std::size_t>(predicted, static_cast<std::size_t>(last - first));
        for(std::size_t i{0}; i < count; ++i) {
            const auto target            = static_cast<std::size_t>(first) + i;
            result[target]               = out[BorderFrames + i];
            result[frames + target]      = out[size + BorderFrames + i];
        }
    }
    return result;
}

std::vector<float> Model::mainAttention(std::size_t layer, std::span<const float> input, std::size_t n) const
{
    if(layer >= Layers || input.size() < n * ModelDim) {
        return {};
    }
    const Rotary rotary = makeRotary(m_rotaryFreqs, n);
    std::vector<float> x(input.begin(), input.begin() + static_cast<std::ptrdiff_t>(n * ModelDim));
    std::vector<float> out(n * ModelDim);
    attention(m_attention[layer], x.data(), 1, n, rotary, false, out.data());
    return out;
}

std::vector<float> Model::frontendPartial(std::size_t block, std::span<const float> input, std::size_t bins,
                                          std::size_t frames) const
{
    if(block >= m_blocks.size()) {
        return {};
    }
    const std::size_t channels = m_blocks[block].attnF.dim;
    if(input.size() < channels * bins * frames) {
        return {};
    }
    // (channels, bins, frames) → [bins][frames][channels] and back.
    std::vector<float> x(bins * frames * channels);
    for(std::size_t c{0}; c < channels; ++c) {
        for(std::size_t f{0}; f < bins; ++f) {
            for(std::size_t t{0}; t < frames; ++t) {
                x[(f * frames + t) * channels + c] = input[(c * bins + f) * frames + t];
            }
        }
    }
    const Rotary rotary = makeRotary(m_rotaryFreqs, std::max(bins, frames));
    partial(m_blocks[block], x, bins, frames, rotary);
    std::vector<float> out(channels * bins * frames);
    for(std::size_t c{0}; c < channels; ++c) {
        for(std::size_t f{0}; f < bins; ++f) {
            for(std::size_t t{0}; t < frames; ++t) {
                out[(c * bins + f) * frames + t] = x[(f * frames + t) * channels + c];
            }
        }
    }
    return out;
}

} // namespace Fooyin::BpmAnalyzer::BeatThis
