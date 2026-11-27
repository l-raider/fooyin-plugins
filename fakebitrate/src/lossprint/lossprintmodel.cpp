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

#include "lossprintmodel.h"

#include "floatmath.h"
#include "lossprintfrontend.h"

#include <QByteArrayView>
#include <QCryptographicHash>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>

namespace Fooyin::FakeBitrate::Lossprint {

namespace {

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wc++26-extensions"
#endif
alignas(64) constexpr unsigned char EmbeddedModel[] = {
#embed "../../models/lossprint/model.onnx"
};
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

//! The digest lossprint 1.1 pins for this model (build.rs).
constexpr auto EmbeddedSha256 = "ca86c67b4035485a9c1a3b3120b4a555cb7af87b4dd28837c46b297f82c48e7d";

constexpr int Hidden      = 128;
constexpr int Gates       = 4 * Hidden;
constexpr int ConvOut     = 128;
constexpr int ConvRowsOut = 4;  // 1024 / 4^4
constexpr int Features    = ConvOut * ConvRowsOut;
constexpr int Pooled      = 2 * 2 * Hidden;  // mean ‖ max of the bidirectional output
constexpr int FcUnits     = 256;

// ---- Matrix kernel ----

//! Columns per kernel tile; B and C rows are padded to a multiple of this.
constexpr int TileColumns = 24;
constexpr int TileRows    = 4;

[[nodiscard]] std::size_t padColumns(std::size_t columns)
{
    return (columns + TileColumns - 1) / TileColumns * TileColumns;
}

#if defined(__GNUC__)
using V8 = float __attribute__((vector_size(32)));

// Unaligned 8-float load/store, expanded inside each kernel clone (helper
// functions taking V8 by value would use the baseline ABI).
#define LOSSPRINT_LOAD8(dst, p) std::memcpy(&(dst), (p), sizeof(V8))
#define LOSSPRINT_STORE8(p, src) std::memcpy((p), &(src), sizeof(V8))

#if defined(__x86_64__) && !defined(__clang__)
#define LOSSPRINT_KERNEL __attribute__((target_clones("arch=x86-64-v3", "default")))
#else
#define LOSSPRINT_KERNEL
#endif

/*!
 * C[o][n] = bias[o] + Σ_k A[o·depth + k] · B[k·ldb + n] for o < rows (a
 * multiple of 4) and n < columns (a multiple of 24).
 */
LOSSPRINT_KERNEL void gemm(const float* a, const float* bias, int rows, int depth, const float* b, std::size_t ldb,
                           std::size_t columns, float* c, std::size_t ldc)
{
    for(int o{0}; o < rows; o += TileRows) {
        for(std::size_t n{0}; n < columns; n += TileColumns) {
            V8 acc[TileRows][3];
            for(int i{0}; i < TileRows; ++i) {
                const V8 start = V8{} + bias[o + i];
                acc[i][0]      = start;
                acc[i][1]      = start;
                acc[i][2]      = start;
            }
            const float* rowA = a + static_cast<std::size_t>(o) * static_cast<std::size_t>(depth);
            for(int k{0}; k < depth; ++k) {
                const float* bk = b + static_cast<std::size_t>(k) * ldb + n;
                V8 b0;
                V8 b1;
                V8 b2;
                LOSSPRINT_LOAD8(b0, bk);
                LOSSPRINT_LOAD8(b1, bk + 8);
                LOSSPRINT_LOAD8(b2, bk + 16);
                for(int i{0}; i < TileRows; ++i) {
                    const float weight = rowA[static_cast<std::size_t>(i) * static_cast<std::size_t>(depth)
                                              + static_cast<std::size_t>(k)];
                    acc[i][0] += weight * b0;
                    acc[i][1] += weight * b1;
                    acc[i][2] += weight * b2;
                }
            }
            for(int i{0}; i < TileRows; ++i) {
                float* out = c + static_cast<std::size_t>(o + i) * ldc + n;
                LOSSPRINT_STORE8(out, acc[i][0]);
                LOSSPRINT_STORE8(out + 8, acc[i][1]);
                LOSSPRINT_STORE8(out + 16, acc[i][2]);
            }
        }
    }
}
#else
void gemm(const float* a, const float* bias, int rows, int depth, const float* b, std::size_t ldb,
          std::size_t columns, float* c, std::size_t ldc)
{
    for(int o{0}; o < rows; ++o) {
        float* out = c + static_cast<std::size_t>(o) * ldc;
        std::fill_n(out, columns, bias[o]);
        for(int k{0}; k < depth; ++k) {
            const float weight = a[static_cast<std::size_t>(o) * static_cast<std::size_t>(depth) + k];
            const float* bk    = b + static_cast<std::size_t>(k) * ldb;
            for(std::size_t n{0}; n < columns; ++n) {
                out[n] += weight * bk[n];
            }
        }
    }
}
#endif

// ---- Layers ----

struct Tensor3
{
    int channels{0};
    int rows{0};
    std::size_t columns{0};
    std::vector<float> values;

    [[nodiscard]] const float* row(int channel, int r) const
    {
        return values.data()
             + (static_cast<std::size_t>(channel) * static_cast<std::size_t>(rows) + static_cast<std::size_t>(r))
                   * columns;
    }
};

// tract's activations (tract-linalg 0.23 generic/sigmoid.rs, generic/tanh.rs):
// odd rational approximations, evaluated by Horner steps that its x86-64
// FMA kernels fuse. Matching them, rather than using exp/tanh, keeps the
// LSTM recurrences close to the reference.

//! x2·p + c as one rounding, like the FMA kernels.
inline float horner(float x2, float p, float c)
{
    return std::fma(x2, p, c);
}

float sigmoid(float x)
{
    x              = std::clamp(x, -18.6F, 18.6F);
    const float x2 = x * x;
    float p        = -4.433153405e-18F;
    p              = horner(x2, p, 1.169974371e-14F);
    p              = horner(x2, p, -1.875289645e-11F);
    p              = horner(x2, p, 4.257889523e-8F);
    p              = horner(x2, p, 0.00004811817576F);
    p              = horner(x2, p, 0.008163842030F);
    p              = horner(x2, p, 0.2499999971F);
    p *= x;
    float q = 3.922935744e-6F;
    q       = horner(x2, q, 0.001524872358F);
    q       = horner(x2, q, 0.1159886749F);
    q       = horner(x2, q, 1.0F);
    return p / q + 0.5F;
}

float tanhApprox(float x)
{
    x              = std::clamp(x, -8.9F, 8.9F);
    const float x2 = x * x;
    float p        = -8.488492677e-14F;
    p              = horner(x2, p, 5.277853000e-11F);
    p              = horner(x2, p, -2.022500419e-8F);
    p              = horner(x2, p, 0.00001115424833F);
    p              = horner(x2, p, 0.003103950131F);
    p              = horner(x2, p, 0.1308400453F);
    p              = horner(x2, p, 0.9999999934F);
    p *= x;
    float q = 0.0002546136580F;
    q       = horner(x2, q, 0.02449515379F);
    q       = horner(x2, q, 0.4641733162F);
    q       = horner(x2, q, 1.0F);
    return p / q;
}

} // namespace

// ---- Loading ----

std::expected<Model, std::string> Model::fromTensors(std::map<std::string, Tensor> tensors)
{
    const auto take = [&tensors](const std::string& name,
                                 std::initializer_list<int64_t> dims) -> std::expected<std::vector<float>, std::string> {
        const auto it = tensors.find(name);
        if(it == tensors.end()) {
            return std::unexpected{"missing tensor " + name};
        }
        if(!std::ranges::equal(it->second.dims, dims)) {
            return std::unexpected{"unexpected shape for " + name};
        }
        return std::move(it->second.values);
    };

    Model model;
    struct ConvSpec
    {
        const char* weight;
        const char* bias;
        int in;
        int out;
        int poolRows;
        int poolColumns;
    };
    constexpr std::array<ConvSpec, 4> Convs{{{"onnx::Conv_383", "onnx::Conv_384", 4, 32, 4, 2},
                                             {"onnx::Conv_386", "onnx::Conv_387", 32, 64, 4, 2},
                                             {"onnx::Conv_389", "onnx::Conv_390", 64, 128, 4, 2},
                                             {"onnx::Conv_392", "onnx::Conv_393", 128, 128, 4, 1}}};
    for(std::size_t i{0}; i < Convs.size(); ++i) {
        const auto& spec = Convs[i];
        auto weights     = take(spec.weight, {spec.out, spec.in, 3, 3});
        auto bias        = take(spec.bias, {spec.out});
        if(!weights || !bias) {
            return std::unexpected{weights ? bias.error() : weights.error()};
        }
        model.m_convs[i] = {.inChannels  = spec.in,
                            .outChannels = spec.out,
                            .poolRows    = spec.poolRows,
                            .poolColumns = spec.poolColumns,
                            .weights     = std::move(*weights),
                            .bias        = std::move(*bias)};
    }

    struct LstmSpec
    {
        const char* w;
        const char* r;
        const char* b;
        int input;
    };
    constexpr std::array<LstmSpec, 2> Lstms{{{"onnx::LSTM_437", "onnx::LSTM_438", "onnx::LSTM_436", Features},
                                             {"onnx::LSTM_480", "onnx::LSTM_481", "onnx::LSTM_479", 2 * Hidden}}};
    for(std::size_t i{0}; i < Lstms.size(); ++i) {
        const auto& spec = Lstms[i];
        auto w           = take(spec.w, {2, Gates, spec.input});
        auto r           = take(spec.r, {2, Gates, Hidden});
        auto b           = take(spec.b, {2, 2 * Gates});
        if(!w || !r || !b) {
            return std::unexpected{!w ? w.error() : !r ? r.error() : b.error()};
        }
        auto& layer = model.m_lstms[i];
        layer.input = spec.input;
        for(std::size_t d{0}; d < 2; ++d) {
            const auto wSize = static_cast<std::size_t>(Gates) * static_cast<std::size_t>(spec.input);
            const auto rSize = static_cast<std::size_t>(Gates) * Hidden;
            layer.w[d].assign(w->begin() + static_cast<std::ptrdiff_t>(d * wSize),
                              w->begin() + static_cast<std::ptrdiff_t>((d + 1) * wSize));
            layer.r[d].assign(r->begin() + static_cast<std::ptrdiff_t>(d * rSize),
                              r->begin() + static_cast<std::ptrdiff_t>((d + 1) * rSize));
            // ONNX B = [Wb, Rb]; both are added to every gate pre-activation.
            layer.bias[d].resize(Gates);
            const float* bias = b->data() + d * 2 * Gates;
            for(int g{0}; g < Gates; ++g) {
                layer.bias[d][static_cast<std::size_t>(g)] = bias[g] + bias[Gates + g];
            }
        }
    }

    auto fcW    = take("model.fc.0.weight", {FcUnits, Pooled});
    auto fcB    = take("model.fc.0.bias", {FcUnits});
    auto headP  = take("model.head_p.weight", {1, FcUnits});
    auto headPB = take("model.head_p.bias", {1});
    auto famW   = take("model.head_fam.weight", {FamilyCount, FcUnits});
    auto famB   = take("model.head_fam.bias", {FamilyCount});
    auto kbpsW  = take("model.head_kbps.weight", {1, FcUnits});
    auto kbpsB  = take("model.head_kbps.bias", {1});
    for(const auto* part : {&fcW, &fcB, &headP, &headPB, &famW, &famB, &kbpsW, &kbpsB}) {
        if(!*part) {
            return std::unexpected{part->error()};
        }
    }
    model.m_fcWeights      = std::move(*fcW);
    model.m_fcBias         = std::move(*fcB);
    model.m_headP          = std::move(*headP);
    model.m_headPBias      = headPB->front();
    model.m_headFamily     = std::move(*famW);
    model.m_headFamilyBias = std::move(*famB);
    model.m_headKbps       = std::move(*kbpsW);
    model.m_headKbpsBias   = kbpsB->front();
    return model;
}

std::span<const std::byte> Model::embeddedBytes()
{
    return std::as_bytes(std::span{EmbeddedModel});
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

// ---- Inference ----

WindowScore Model::run(std::span<const float> window, std::size_t frames) const
{
    // ---- Convolutions: conv → ReLU → max-pool, one pooled row at a time ----
    Tensor3 input{.channels = Channels, .rows = Bins, .columns = frames, .values = {}};
    input.values.assign(window.begin(), window.end());

    std::vector<float> im2col;
    std::vector<float> convRow;
    for(const auto& layer : m_convs) {
        const int rowsOut          = input.rows / layer.poolRows;
        const std::size_t colsOut  = input.columns / static_cast<std::size_t>(layer.poolColumns);
        const std::size_t colsConv = colsOut * static_cast<std::size_t>(layer.poolColumns);
        const std::size_t ld       = padColumns(std::max<std::size_t>(colsConv, 1));
        const int depth            = layer.inChannels * 9;

        Tensor3 output{.channels = layer.outChannels, .rows = rowsOut, .columns = colsOut, .values = {}};
        output.values.assign(static_cast<std::size_t>(layer.outChannels) * static_cast<std::size_t>(rowsOut) * colsOut,
                             0.0F);
        im2col.assign(static_cast<std::size_t>(depth) * ld, 0.0F);
        convRow.resize(static_cast<std::size_t>(layer.outChannels) * ld);

        for(int r{0}; r < rowsOut; ++r) {
            for(int dr{0}; dr < layer.poolRows; ++dr) {
                const int h = r * layer.poolRows + dr;
                // B[(c, kh, kw)][n] = input[c][h + kh - 1][n + kw - 1], zero outside.
                for(int c{0}; c < layer.inChannels; ++c) {
                    for(int kh{0}; kh < 3; ++kh) {
                        const int source = h + kh - 1;
                        for(int kw{0}; kw < 3; ++kw) {
                            float* dst = im2col.data() + static_cast<std::size_t>(c * 9 + kh * 3 + kw) * ld;
                            if(source < 0 || source >= input.rows) {
                                std::fill_n(dst, colsConv, 0.0F);
                                continue;
                            }
                            const float* src = input.row(c, source);
                            // dst[n] = src[n + kw - 1] for n < colsConv.
                            std::size_t n{0};
                            if(kw == 0) {
                                dst[0] = 0.0F;
                                n      = 1;
                            }
                            const std::size_t last
                                = std::max(n, std::min(colsConv, input.columns + 1 - static_cast<std::size_t>(kw)));
                            std::memcpy(dst + n, src + n + static_cast<std::size_t>(kw) - 1, (last - n) * sizeof(float));
                            std::fill(dst + last, dst + std::max(last, colsConv), 0.0F);
                        }
                    }
                }
                gemm(layer.weights.data(), layer.bias.data(), layer.outChannels, depth, im2col.data(), ld, ld,
                     convRow.data(), ld);
                // ReLU then max-pool: the pool starts at 0, so max(0, …) is the ReLU.
                for(int o{0}; o < layer.outChannels; ++o) {
                    const float* conv = convRow.data() + static_cast<std::size_t>(o) * ld;
                    float* pooled     = output.values.data()
                                  + (static_cast<std::size_t>(o) * static_cast<std::size_t>(rowsOut)
                                     + static_cast<std::size_t>(r))
                                        * colsOut;
                    for(std::size_t w{0}; w < colsOut; ++w) {
                        for(int j{0}; j < layer.poolColumns; ++j) {
                            pooled[w] = std::max(pooled[w], conv[w * static_cast<std::size_t>(layer.poolColumns)
                                                                 + static_cast<std::size_t>(j)]);
                        }
                    }
                }
            }
        }
        input = std::move(output);
    }

    // ---- [128, 4, T] → [T, 512], feature = channel·4 + row ----
    const std::size_t steps = input.columns;
    if(steps == 0) {
        return {};  // under ~0.1 s of audio; callers require two seconds
    }
    std::vector<float> sequence(steps * Features);
    for(int c{0}; c < ConvOut; ++c) {
        for(int h{0}; h < ConvRowsOut; ++h) {
            const float* src = input.row(c, h);
            for(std::size_t t{0}; t < steps; ++t) {
                sequence[t * Features + static_cast<std::size_t>(c * ConvRowsOut + h)] = src[t];
            }
        }
    }

    // ---- Bidirectional LSTMs ----
    const std::size_t ld = padColumns(std::max<std::size_t>(steps, 1));
    std::vector<float> transposed;
    std::vector<float> projected(static_cast<std::size_t>(Gates) * ld);
    for(const auto& layer : m_lstms) {
        const auto width = static_cast<std::size_t>(layer.input);
        // X^T [input][T] for the input projection.
        transposed.assign(width * ld, 0.0F);
        for(std::size_t t{0}; t < steps; ++t) {
            for(std::size_t i{0}; i < width; ++i) {
                transposed[i * ld + t] = sequence[t * width + i];
            }
        }
        std::vector<float> output(steps * 2 * Hidden);
        for(std::size_t d{0}; d < 2; ++d) {
            // G[g][t] = W[g]·x_t + Wb[g] + Rb[g]
            gemm(layer.w[d].data(), layer.bias[d].data(), Gates, layer.input, transposed.data(), ld, ld,
                 projected.data(), ld);
            std::array<float, Hidden> hidden{};
            std::array<float, Hidden> cell{};
            std::array<float, Gates> gates{};
            for(std::size_t step{0}; step < steps; ++step) {
                const std::size_t t = d == 0 ? step : steps - 1 - step;
                for(int g{0}; g < Gates; ++g) {
                    const float* rRow = layer.r[d].data() + static_cast<std::size_t>(g) * Hidden;
                    float sum{0.0F};
                    for(int m{0}; m < Hidden; ++m) {
                        sum += rRow[m] * hidden[static_cast<std::size_t>(m)];
                    }
                    gates[static_cast<std::size_t>(g)] = projected[static_cast<std::size_t>(g) * ld + t] + sum;
                }
                // ONNX gate order: input, output, forget, cell.
                for(int j{0}; j < Hidden; ++j) {
                    const auto u       = static_cast<std::size_t>(j);
                    const float in     = sigmoid(gates[u]);
                    const float out    = sigmoid(gates[Hidden + u]);
                    const float forget = sigmoid(gates[2 * Hidden + u]);
                    const float update = tanhApprox(gates[3 * Hidden + u]);
                    cell[u]            = forget * cell[u] + in * update;
                    hidden[u]          = out * tanhApprox(cell[u]);
                }
                std::ranges::copy(hidden, output.begin() + static_cast<std::ptrdiff_t>(t * 2 * Hidden + d * Hidden));
            }
        }
        sequence = std::move(output);
    }

    // ---- Mean ‖ max over time → dense → heads ----
    constexpr int Width = 2 * Hidden;
    std::array<float, Pooled> pooled{};
    for(int f{0}; f < Width; ++f) {
        float sum{0.0F};
        float peak{-std::numeric_limits<float>::infinity()};
        for(std::size_t t{0}; t < steps; ++t) {
            const float v = sequence[t * Width + static_cast<std::size_t>(f)];
            sum += v;
            peak = std::max(peak, v);
        }
        pooled[static_cast<std::size_t>(f)]         = sum / static_cast<float>(steps);
        pooled[static_cast<std::size_t>(Width + f)] = peak;
    }

    std::array<float, FcUnits> dense{};
    for(int j{0}; j < FcUnits; ++j) {
        const float* row = m_fcWeights.data() + static_cast<std::size_t>(j) * Pooled;
        float sum        = m_fcBias[static_cast<std::size_t>(j)];
        for(int i{0}; i < Pooled; ++i) {
            sum += row[i] * pooled[static_cast<std::size_t>(i)];
        }
        dense[static_cast<std::size_t>(j)] = std::max(0.0F, sum);
    }
    const auto head = [&dense](const float* weights, float bias) {
        float sum = bias;
        for(int i{0}; i < FcUnits; ++i) {
            sum += weights[i] * dense[static_cast<std::size_t>(i)];
        }
        return sum;
    };

    WindowScore score;
    score.transcodeProbability = sigmoid(head(m_headP.data(), m_headPBias));
    std::array<float, FamilyCount> logits{};
    for(int k{0}; k < FamilyCount; ++k) {
        logits[static_cast<std::size_t>(k)] = head(m_headFamily.data() + static_cast<std::size_t>(k) * FcUnits,
                                                   m_headFamilyBias[static_cast<std::size_t>(k)]);
    }
    const float top = std::ranges::max(logits);
    float total{0.0F};
    for(std::size_t k{0}; k < logits.size(); ++k) {
        score.familyProbabilities[k] = FloatMath::exp(logits[k] - top);
        total += score.familyProbabilities[k];
    }
    for(float& probability : score.familyProbabilities) {
        probability /= total;
    }
    score.bitrateKbps = FloatMath::exp2(head(m_headKbps.data(), m_headKbpsBias)) * 64.0F;
    return score;
}

} // namespace Fooyin::FakeBitrate::Lossprint
