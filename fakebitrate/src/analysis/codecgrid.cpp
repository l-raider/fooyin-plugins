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

#include "codecgrid.h"

#include "analysis/mp3tables.h"

#include <algorithm>
#include <array>
#include <bit>
#include <map>
#include <cmath>
#include <numbers>
#include <numeric>
#include <ranges>

namespace Fooyin::FakeBitrate::Grid {

namespace {

// ---- Shared hole test (FLAC_Detective rule 13 calibration) ----
constexpr double HoleDepthDb         = 40.0;
constexpr int ReferenceSize          = 33;
constexpr double EnergeticReference  = 1e-7;
constexpr double MinBaselineFraction = 0.001;  // below this the ratio is noise

// ---- MDCT long block (AAC / Vorbis) ----
constexpr int BlockLength     = 2048;
constexpr int Hop             = BlockLength / 2;
constexpr double BandLowHz    = 2000.0;
constexpr double BandHighHz   = 16000.0;
constexpr int CoarseFrames    = 3;
constexpr int CoarseRefSize   = 9;
constexpr int FineFrames      = 24;
constexpr int Candidates      = 24;
constexpr int BaselineOffsets = 64;
constexpr int CandidateGuard  = 4;

// ---- MP3 granule grid ----
constexpr int Subbands      = 32;
constexpr int GranuleLines  = 576;
constexpr int GranuleSlots  = 18;  // subband samples per granule
constexpr int MdctInputs    = 36;  // long block: two granules of subband samples
constexpr int Granules      = 48;
constexpr int PolyphaseTaps = 512;

constexpr double Pi = std::numbers::pi;

double median(std::vector<double> values)
{
    if(values.empty()) {
        return 0.0;
    }
    const auto mid = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::ranges::nth_element(values, mid);
    if(values.size() % 2 == 1) {
        return *mid;
    }
    const double upper = *mid;
    const double lower = *std::ranges::max_element(values.begin(), mid);
    return (lower + upper) / 2.0;
}

// ---- MDCT alignment ----

struct AlignmentCurve
{
    std::vector<double> holeFraction;  // NaN where no energetic frame was seen
};

AlignmentCurve mdctCurve(std::span<const float> x, Mdct& mdct, std::span<const int> offsets, int frames, int refSize)
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    AlignmentCurve curve{std::vector<double>(offsets.size(), nan)};
    if(offsets.empty()) {
        return curve;
    }

    const int maxOffset = std::ranges::max(offsets);
    const auto usable   = static_cast<int64_t>(x.size()) - BlockLength - maxOffset;
    if(usable <= 0) {
        return curve;
    }
    // Spread frames over the whole excerpt: one loud chorus must not decide.
    const int64_t stride = std::max<int64_t>(Hop, (usable / std::max(1, frames)) / Hop * Hop);

    std::vector<double> holes(offsets.size(), 0.0);
    std::vector<int> used(offsets.size(), 0);
    std::vector<float> mags(static_cast<std::size_t>(mdct.binCount()));

    for(int frame{0}; frame < frames; ++frame) {
        const int64_t frameStart = frame * stride;
        if(frameStart + maxOffset + BlockLength > static_cast<int64_t>(x.size())) {
            break;
        }
        for(std::size_t i{0}; i < offsets.size(); ++i) {
            const auto start = static_cast<std::size_t>(frameStart + offsets[i]);
            mdct.magnitudes(x.subspan(start, BlockLength), mags);
            const HoleCount count = holeFraction(mags, refSize, HoleDepthDb);
            if(count.energetic) {
                holes[i] += count.fraction;
                ++used[i];
            }
        }
    }

    for(std::size_t i{0}; i < offsets.size(); ++i) {
        if(used[i] > 0) {
            curve.holeFraction[i] = holes[i] / used[i];
        }
    }
    return curve;
}

// ---- MP3 hybrid filterbank ----

using SubbandSlot = std::array<float, Subbands>;

struct Mp3Bank
{
    std::array<float, PolyphaseTaps> window{};
    std::array<std::array<float, 64>, Subbands> matrix{};
    std::array<std::array<float, MdctInputs>, GranuleSlots> mdct{};  // includes the sine window
    SubbandSlot inversion{};  // -1 on odd subbands (applied to odd samples)
    std::array<float, 8> cs{};
    std::array<float, 8> ca{};

    Mp3Bank()
    {
        constexpr double Scale = 1.0 / (1 << 21);
        for(std::size_t i{0}; i < Mp3Tables::AnalysisWindowHalf.size(); ++i) {
            const auto value = static_cast<float>(Mp3Tables::AnalysisWindowHalf[i] * Scale);
            window[i]        = value;
            if(i > 0) {
                window[PolyphaseTaps - i] = (i & 63U) != 0 ? -value : value;
            }
        }
        for(int k{0}; k < Subbands; ++k) {
            for(int i{0}; i < 64; ++i) {
                matrix[k][i] = static_cast<float>(std::cos((2 * k + 1) * (i - 16) * Pi / 64.0));
            }
            inversion[k] = (k & 1) != 0 ? -1.0F : 1.0F;
        }
        for(int m{0}; m < GranuleSlots; ++m) {
            for(int n{0}; n < MdctInputs; ++n) {
                const double sine = std::sin(Pi / MdctInputs * (n + 0.5));
                mdct[m][n] = static_cast<float>(sine * std::cos(Pi / 72.0 * (2 * n + 1 + 18) * (2 * m + 1)));
            }
        }
        constexpr std::array<double, 8> Ci{-0.6, -0.535, -0.33, -0.185, -0.095, -0.041, -0.0142, -0.0037};
        for(std::size_t i{0}; i < Ci.size(); ++i) {
            const double norm = std::sqrt(1.0 + Ci[i] * Ci[i]);
            cs[i]             = static_cast<float>(1.0 / norm);
            ca[i]             = static_cast<float>(Ci[i] / norm);
        }
    }

    //! Subband samples for slot t at polyphase phase; newest input sample is phase + 32t + 31.
    void polyphase(std::span<const float> x, int phase, int64_t t, SubbandSlot& out) const
    {
        std::array<float, 64> folded{};
        // Granules start at slot 18, so the 512-tap window never reaches
        // before the excerpt (newest >= 18·32 + 31).
        const float* sample = x.data() + (phase + 31 + 32 * t);  // walks backwards
        for(int r{0}; r < PolyphaseTaps / 64; ++r) {
            for(int i{0}; i < 64; ++i) {
                folded[i] += sample[-(64 * r + i)] * window[64 * r + i];
            }
        }
        for(int k{0}; k < Subbands; ++k) {
            float sum{0.0F};
            for(int i{0}; i < 64; ++i) {
                sum += matrix[k][i] * folded[i];
            }
            out[k] = sum;
        }
    }

    //! 36 slots × 32 subbands → 576 alias-reduced lines (magnitudes), line index = 18·subband + m.
    void granule(std::span<const SubbandSlot> slots, std::span<float, GranuleLines> out) const
    {
        std::array<SubbandSlot, GranuleSlots> acc{};
        for(int n{0}; n < MdctInputs; ++n) {
            SubbandSlot input = slots[n];
            if((n & 1) != 0) {
                // The encoder's frequency inversion: odd subbands, odd samples.
                for(int k{0}; k < Subbands; ++k) {
                    input[k] *= inversion[k];
                }
            }
            for(int m{0}; m < GranuleSlots; ++m) {
                const float coefficient = mdct[m][n];
                for(int k{0}; k < Subbands; ++k) {
                    acc[m][k] += coefficient * input[k];
                }
            }
        }
        std::array<float, GranuleLines> lines{};
        for(int k{0}; k < Subbands; ++k) {
            for(int m{0}; m < GranuleSlots; ++m) {
                lines[k * GranuleSlots + m] = acc[m][k];
            }
        }
        for(int sb{1}; sb < Subbands; ++sb) {
            for(int i{0}; i < 8; ++i) {
                const int a    = GranuleSlots * sb - 1 - i;
                const int b    = GranuleSlots * sb + i;
                const float up = lines[a];
                const float dn = lines[b];
                lines[a]       = up * cs[i] - dn * ca[i];
                lines[b]       = dn * cs[i] + up * ca[i];
            }
        }
        std::ranges::transform(lines, out.begin(), [](float v) { return std::abs(v); });
    }
};

const Mp3Bank& mp3Bank()
{
    static const Mp3Bank bank;
    return bank;
}

} // namespace

// ---- ComplexFft ----

ComplexFft::ComplexFft(int size)
    : m_size{size}
{
    const auto n    = static_cast<uint32_t>(size);
    const int bits  = std::countr_zero(n);
    m_bitReverse.resize(n);
    for(uint32_t i{0}; i < n; ++i) {
        uint32_t reversed{0};
        for(int b{0}; b < bits; ++b) {
            reversed |= ((i >> b) & 1U) << (bits - 1 - b);
        }
        m_bitReverse[i] = reversed;
    }
    m_twiddles.resize(n / 2);
    for(uint32_t k{0}; k < n / 2; ++k) {
        const double angle = -2.0 * Pi * k / size;
        m_twiddles[k]      = {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))};
    }
}

void ComplexFft::transform(std::span<std::complex<float>> data) const
{
    const auto n = static_cast<std::size_t>(m_size);
    for(std::size_t i{0}; i < n; ++i) {
        const std::size_t j = m_bitReverse[i];
        if(i < j) {
            std::swap(data[i], data[j]);
        }
    }
    for(std::size_t len{2}; len <= n; len <<= 1) {
        const std::size_t half = len / 2;
        const std::size_t step = n / len;
        for(std::size_t start{0}; start < n; start += len) {
            for(std::size_t k{0}; k < half; ++k) {
                const std::complex<float> t = m_twiddles[k * step] * data[start + k + half];
                data[start + k + half]      = data[start + k] - t;
                data[start + k] += t;
            }
        }
    }
}

// ---- Windows ----

std::vector<float> kbdWindow(int length, double alpha)
{
    const int half = length / 2;
    // Kaiser window of half + 1 points (numpy.kaiser(M, beta) with beta = π·alpha).
    const double beta    = Pi * alpha;
    const auto besselI0 = [](double x) {
        double sum{1.0};
        double term{1.0};
        for(int k{1}; k < 50; ++k) {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    };
    std::vector<double> cumulative(static_cast<std::size_t>(half) + 1);
    double running{0.0};
    for(int n{0}; n <= half; ++n) {
        const double r = 2.0 * n / half - 1.0;
        running += besselI0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / besselI0(beta);
        cumulative[static_cast<std::size_t>(n)] = running;
    }
    std::vector<float> window(static_cast<std::size_t>(length));
    for(int n{0}; n < half; ++n) {
        const auto value = static_cast<float>(std::sqrt(cumulative[static_cast<std::size_t>(n)] / running));
        window[static_cast<std::size_t>(n)]              = value;
        window[static_cast<std::size_t>(length - 1 - n)] = value;
    }
    return window;
}

std::vector<float> vorbisWindow(int length)
{
    std::vector<float> window(static_cast<std::size_t>(length));
    for(int n{0}; n < length; ++n) {
        const double inner                  = std::sin(Pi / length * (n + 0.5));
        window[static_cast<std::size_t>(n)] = static_cast<float>(std::sin(Pi / 2.0 * inner * inner));
    }
    return window;
}

// ---- Mdct ----

Mdct::Mdct(std::vector<float> window, int firstBin, int lastBin)
    : m_window{std::move(window)}
    , m_firstBin{firstBin}
    , m_lastBin{lastBin}
    , m_fft{static_cast<int>(m_window.size())}
{
    // X[k] = Re(e^{-iπ·n0·(k+0.5)/N2} · FFT_N(y[n]·e^{-iπn/N})[k]), n0 = 0.5 + N2/2.
    const auto n      = static_cast<int>(m_window.size());
    const double half = n / 2.0;
    const double n0   = 0.5 + half / 2.0;
    m_preTwiddle.resize(static_cast<std::size_t>(n));
    for(int i{0}; i < n; ++i) {
        const double angle                     = -Pi * i / n;
        m_preTwiddle[static_cast<std::size_t>(i)] = {static_cast<float>(std::cos(angle)),
                                                     static_cast<float>(std::sin(angle))};
    }
    m_postTwiddle.resize(static_cast<std::size_t>(binCount()));
    for(int k{firstBin}; k < lastBin; ++k) {
        const double angle = -Pi * n0 * (k + 0.5) / half;
        m_postTwiddle[static_cast<std::size_t>(k - firstBin)]
            = {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))};
    }
    m_work.resize(static_cast<std::size_t>(n));
}

void Mdct::magnitudes(std::span<const float> input, std::span<float> magnitudes)
{
    for(std::size_t i{0}; i < m_work.size(); ++i) {
        m_work[i] = m_preTwiddle[i] * (input[i] * m_window[i]);
    }
    m_fft.transform(m_work);
    for(int k{m_firstBin}; k < m_lastBin; ++k) {
        const auto index      = static_cast<std::size_t>(k - m_firstBin);
        magnitudes[index]     = std::abs((m_postTwiddle[index] * m_work[static_cast<std::size_t>(k)]).real());
    }
}

// ---- Hole test ----

HoleCount holeFraction(std::span<const float> magnitudes, int refSize, double depthDb)
{
    const auto count = static_cast<int>(magnitudes.size());
    if(count == 0) {
        return {};
    }
    const int radius     = refSize / 2;
    const int windowSize = 2 * radius + 1;
    const auto scale     = static_cast<float>(std::pow(10.0, depthDb / 20.0));

    // Edge values replicate outwards ("nearest", like scipy's median_filter).
    thread_local std::vector<float> padded;
    padded.resize(static_cast<std::size_t>(count + 2 * radius));
    std::fill_n(padded.begin(), radius, magnitudes.front());
    std::ranges::copy(magnitudes, padded.begin() + radius);
    std::fill_n(padded.end() - radius, radius, magnitudes.back());

    // A bin is a hole when it lies depthDb below the median of its window,
    // i.e. when more than half of the window exceeds magnitude × 10^(depth/20).
    // Counting is exact and, unlike a sorted sliding window, vectorises.
    int holes{0};
    for(int i{0}; i < count; ++i) {
        const float level   = magnitudes[static_cast<std::size_t>(i)] * scale;
        const float* window = padded.data() + i;
        int above{0};
        for(int j{0}; j < windowSize; ++j) {
            above += window[j] > level ? 1 : 0;
        }
        holes += above > radius ? 1 : 0;
    }

    // Near-silent frames carry no information and would read as all holes.
    // The frame is energetic when its (upper) median exceeds the reference,
    // i.e. when at least count - count/2 bins do.
    const auto loud = std::ranges::count_if(magnitudes, [](float v) { return v > EnergeticReference; });

    return {.fraction = static_cast<double>(holes) / count, .energetic = loud >= count - count / 2};
}

// ---- MDCT alignment ----

std::optional<Reading> mdctAlignment(std::span<const float> mono, int sampleRate, MdctWindowShape shape)
{
    if(sampleRate <= 0) {
        return {};
    }
    const double nyquist = sampleRate / 2.0;
    const int firstBin   = std::max(1, static_cast<int>(BandLowHz / nyquist * Hop));
    const int lastBin    = std::min(Hop, static_cast<int>(BandHighHz / nyquist * Hop));
    if(lastBin - firstBin < ReferenceSize) {
        return {};
    }

    Mdct mdct{shape == MdctWindowShape::Kbd ? kbdWindow(BlockLength) : vorbisWindow(BlockLength), firstBin, lastBin};

    // Stage 1: three frames at every alignment to find candidates.
    std::vector<int> all(Hop);
    std::iota(all.begin(), all.end(), 0);
    const AlignmentCurve coarse = mdctCurve(mono, mdct, all, CoarseFrames, CoarseRefSize);
    if(std::ranges::none_of(coarse.holeFraction, [](double v) { return std::isfinite(v); })) {
        return {};
    }

    std::vector<int> ranked = all;
    const auto score        = [&coarse](int offset) {
        const double v = coarse.holeFraction[static_cast<std::size_t>(offset)];
        return std::isfinite(v) ? v : -1.0;
    };
    std::ranges::stable_sort(ranked, [&](int a, int b) { return score(a) > score(b); });
    std::vector<int> candidates(ranked.begin(), ranked.begin() + Candidates);
    std::ranges::sort(candidates);

    // Baseline: a spread of alignments away from every candidate, so the peak
    // never contributes to its own denominator.
    std::vector<int> baseline;
    for(int i{0}; i < 2 * BaselineOffsets; ++i) {
        const int offset = static_cast<int>(static_cast<double>(i) * (Hop - 1) / (2 * BaselineOffsets - 1));
        const bool clear = std::ranges::all_of(
            candidates, [offset](int c) { return std::abs(offset - c) > CandidateGuard; });
        if(clear && (baseline.empty() || baseline.back() != offset)) {
            baseline.push_back(offset);
        }
    }
    // 24 candidates with a ±4 guard cover at most 216 of the 1024 offsets,
    // so the baseline is never empty.
    if(baseline.size() > BaselineOffsets) {
        baseline.resize(BaselineOffsets);
    }

    // Stage 2: full precision on the candidates and the baseline.
    std::vector<int> offsets = candidates;
    offsets.insert(offsets.end(), baseline.begin(), baseline.end());
    const AlignmentCurve fine = mdctCurve(mono, mdct, offsets, FineFrames, ReferenceSize);

    std::vector<double> base;
    for(std::size_t i{candidates.size()}; i < offsets.size(); ++i) {
        if(std::isfinite(fine.holeFraction[i])) {
            base.push_back(fine.holeFraction[i]);
        }
    }
    std::optional<Reading> best;
    double peak{-1.0};
    for(std::size_t i{0}; i < candidates.size(); ++i) {
        if(std::isfinite(fine.holeFraction[i]) && fine.holeFraction[i] > peak) {
            peak = fine.holeFraction[i];
            best = Reading{.ratio = 0.0, .offset = candidates[i]};
        }
    }
    if(!best || base.empty()) {
        return {};
    }
    const double medianBase = median(std::move(base));
    if(medianBase < MinBaselineFraction) {
        return {};
    }
    best->ratio = peak / medianBase;
    return best;
}

// ---- MP3 granule alignment ----

std::optional<Reading> mp3GranuleAlignment(std::span<const float> mono)
{
    const Mp3Bank& bank = mp3Bank();

    const int64_t totalSlots = static_cast<int64_t>(mono.size()) / Subbands - 16;
    const int64_t usable     = totalSlots / GranuleSlots - 3;
    if(usable < 2) {
        return {};
    }
    const int64_t stride = std::max<int64_t>(1, usable / Granules);
    // usable >= 2 guarantees at least the first granule fits.
    std::vector<int64_t> starts;
    for(int g{0}; g < Granules; ++g) {
        const int64_t start = GranuleSlots + GranuleSlots * stride * g;
        if(start + GranuleSlots + MdctInputs <= totalSlots) {
            starts.push_back(start);
        }
    }

    // Subband slots needed by any granule at any of the 18 slot shifts.
    std::vector<int64_t> needed;
    for(const int64_t start : starts) {
        for(int64_t t{start}; t < start + GranuleSlots + MdctInputs; ++t) {
            needed.push_back(t);
        }
    }
    std::ranges::sort(needed);
    const auto [first, last] = std::ranges::unique(needed);
    needed.erase(first, last);
    const auto rowOf = [&needed](int64_t t) {
        return static_cast<std::size_t>(std::ranges::lower_bound(needed, t) - needed.begin());
    };

    const double nan = std::numeric_limits<double>::quiet_NaN();
    std::vector<double> curve(GranuleLines, nan);
    std::vector<SubbandSlot> slots(needed.size());
    std::array<float, GranuleLines> lines{};

    for(int phase{0}; phase < Subbands; ++phase) {
        for(std::size_t row{0}; row < needed.size(); ++row) {
            bank.polyphase(mono, phase, needed[row], slots[row]);
        }
        for(int shift{0}; shift < GranuleSlots; ++shift) {
            double sum{0.0};
            int energetic{0};
            for(const int64_t start : starts) {
                const std::size_t row = rowOf(start + shift);
                bank.granule(std::span{slots}.subspan(row, MdctInputs), lines);
                const HoleCount count = holeFraction(lines, ReferenceSize, HoleDepthDb);
                if(count.energetic) {
                    sum += count.fraction;
                    ++energetic;
                }
            }
            if(energetic > 0) {
                curve[static_cast<std::size_t>(phase + Subbands * shift)] = sum / energetic;
            }
        }
    }

    std::vector<double> good;
    Reading best;
    double peak{-1.0};
    for(int i{0}; i < GranuleLines; ++i) {
        const double v = curve[static_cast<std::size_t>(i)];
        if(std::isfinite(v)) {
            good.push_back(v);
            if(v > peak) {
                peak        = v;
                best.offset = i;
            }
        }
    }
    if(static_cast<int>(good.size()) < GranuleLines / 2) {
        return {};
    }
    const double med = median(std::move(good));
    if(med <= 0.0) {
        return {};
    }
    best.ratio = peak / med;
    return best;
}

CodecGridAnalysis analyse(std::span<const float> mono, int sampleRate)
{
    CodecGridAnalysis result;
    if(mono.empty() || sampleRate <= 0) {
        return result;
    }
    result.measured       = true;
    result.excerptSeconds = static_cast<double>(mono.size()) / sampleRate;

    const auto ratioOf = [](const std::optional<Reading>& reading) -> std::optional<double> {
        return reading ? std::optional{reading->ratio} : std::nullopt;
    };
    result.aacRatio    = ratioOf(mdctAlignment(mono, sampleRate, MdctWindowShape::Kbd));
    result.vorbisRatio = ratioOf(mdctAlignment(mono, sampleRate, MdctWindowShape::Vorbis));
    result.mp3Ratio    = ratioOf(mp3GranuleAlignment(mono));
    return result;
}

// ---- ExcerptCollector ----

ExcerptCollector::ExcerptCollector(int channels, uint64_t maxFrames, uint64_t minFrames)
    : m_channels{std::max(1, channels)}
    , m_maxChunks{static_cast<std::size_t>(std::max<uint64_t>(1, (maxFrames + ChunkFrames - 1) / ChunkFrames))}
    , m_minFrames{minFrames}
{
    m_current.mono.reserve(ChunkFrames);
}

void ExcerptCollector::add(std::span<const float> interleaved)
{
    const auto channels      = static_cast<std::size_t>(m_channels);
    const std::size_t frames = interleaved.size() / channels;
    const float scale        = 1.0F / static_cast<float>(m_channels);

    for(std::size_t frame{0}; frame < frames; ++frame) {
        const auto samples = interleaved.subspan(frame * channels, channels);
        float sum{0.0F};
        for(const float sample : samples) {
            sum += sample;
            m_current.clipped += std::abs(sample) >= ClipLevel ? 1U : 0U;
        }
        const float mono = sum * scale;
        m_current.mono.push_back(mono);
        m_current.energy += static_cast<double>(mono) * mono;
        if(m_current.mono.size() == ChunkFrames) {
            finishChunk();
        }
    }
}

void ExcerptCollector::finishChunk()
{
    m_current.run   = m_run;
    m_current.index = m_runChunks++;
    m_kept.push_back(std::move(m_current));
    m_current = {};
    m_current.mono.reserve(ChunkFrames);

    // Keep the best chunks of this run: fewest clipped samples, then loudest.
    const auto inRun = [this](const Chunk& chunk) { return chunk.run == m_run; };
    if(static_cast<std::size_t>(std::ranges::count_if(m_kept, inRun)) > m_maxChunks) {
        const auto worse = [](const Chunk& a, const Chunk& b) {
            return a.clipped != b.clipped ? a.clipped < b.clipped : a.energy > b.energy;
        };
        auto worst = m_kept.end();
        for(auto it = m_kept.begin(); it != m_kept.end(); ++it) {
            if(inRun(*it) && (worst == m_kept.end() || worse(*worst, *it))) {
                worst = it;
            }
        }
        m_kept.erase(worst);
    }
}

void ExcerptCollector::markDiscontinuity()
{
    // A partial chunk cannot be aligned with the next run: drop it.
    m_current = {};
    m_current.mono.reserve(ChunkFrames);
    ++m_run;
    m_runChunks = 0;
}

std::vector<float> ExcerptCollector::excerpt() const
{
    // The run with the most kept chunks, then the fewest clipped samples.
    std::map<int, std::pair<std::size_t, uint64_t>> runs;
    for(const auto& chunk : m_kept) {
        auto& [count, clipped] = runs[chunk.run];
        ++count;
        clipped += chunk.clipped;
    }
    std::optional<int> best;
    for(const auto& [run, stats] : runs) {
        if(!best || stats.first > runs[*best].first
           || (stats.first == runs[*best].first && stats.second < runs[*best].second)) {
            best = run;
        }
    }
    if(!best || runs[*best].first * ChunkFrames < m_minFrames) {
        return {};
    }

    std::vector<const Chunk*> selected;
    for(const auto& chunk : m_kept) {
        if(chunk.run == *best) {
            selected.push_back(&chunk);
        }
    }
    std::ranges::sort(selected, {}, &Chunk::index);
    std::vector<float> mono;
    mono.reserve(selected.size() * ChunkFrames);
    for(const Chunk* chunk : selected) {
        mono.insert(mono.end(), chunk->mono.begin(), chunk->mono.end());
    }
    return mono;
}

} // namespace Fooyin::FakeBitrate::Grid
