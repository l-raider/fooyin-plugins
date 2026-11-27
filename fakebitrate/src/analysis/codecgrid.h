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

#include "analysis/analysistypes.h"

#include <complex>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

/*!
 * Codec frame-grid detection ("inverse decoder").
 *
 * A transform codec quantises many coefficients to exactly zero. Decoding
 * hides them, but re-analysing the decoded audio with the same transform at
 * the same sample alignment brings them back as deep holes in the spectrum;
 * at any other alignment they smear away. The statistic is the hole fraction
 * at the best alignment divided by the median over other alignments: genuine
 * audio has no preferred alignment and reads ≈ 1.2-1.4.
 *
 * Unlike the wall detector this does not depend on a lowpass, so it catches
 * encoders that keep the whole band (LAME V0, Vorbis q6+, FFmpeg AAC 256k+).
 * Resampling after decoding destroys the grid, and Opus (CELT de-emphasis) is
 * not covered.
 *
 * Method and calibration follow FLAC_Detective's rules 13 and 16 (MIT,
 * Guillain d'Erceville), after Herre & Schug, "Analysis of Decompressed Audio
 * - The Inverse Decoder" (AES 109, 2000).
 */
namespace Fooyin::FakeBitrate::Grid {

//! In-place radix-2 forward FFT (e^{-2πi nk/N}) for power-of-two sizes.
class ComplexFft
{
public:
    explicit ComplexFft(int size);

    [[nodiscard]] int size() const
    {
        return m_size;
    }
    void transform(std::span<std::complex<float>> data) const;

private:
    int m_size;
    std::vector<uint32_t> m_bitReverse;
    std::vector<std::complex<float>> m_twiddles;
};

//! Kaiser-Bessel-derived window (AAC long block uses alpha = 4).
[[nodiscard]] std::vector<float> kbdWindow(int length, double alpha = 4.0);
//! Vorbis power-complementary window sin(π/2 · sin²(π/N · (n + 0.5))).
[[nodiscard]] std::vector<float> vorbisWindow(int length);
//! Sine window sin(π/N · (n + 0.5)) (AAC's other long-block shape).
[[nodiscard]] std::vector<float> sineWindow(int length);

/*!
 * Windowed MDCT of length N (N/2 coefficients), restricted to bins
 * [firstBin, lastBin). Computed through one N-point complex FFT.
 * X[k] = Σ x[n]·w[n]·cos(π/(N/2) · (n + 0.5 + N/4) · (k + 0.5)).
 */
class Mdct
{
public:
    Mdct(std::vector<float> window, int firstBin, int lastBin);

    [[nodiscard]] int length() const
    {
        return static_cast<int>(m_window.size());
    }
    [[nodiscard]] int binCount() const
    {
        return m_lastBin - m_firstBin;
    }
    //! @p input holds length() samples; @p magnitudes receives binCount() values |X[k]|.
    void magnitudes(std::span<const float> input, std::span<float> magnitudes);
    //! The same, signed: X[k].
    void coefficients(std::span<const float> input, std::span<float> coefficients);

private:
    std::vector<float> m_window;
    int m_firstBin;
    int m_lastBin;
    ComplexFft m_fft;
    std::vector<std::complex<float>> m_preTwiddle;
    std::vector<std::complex<float>> m_postTwiddle;
    std::vector<std::complex<float>> m_work;
};

//! Hole fraction of one spectrum, or nullopt when it is (nearly) silent.
struct HoleCount
{
    double fraction{0.0};
    bool energetic{false};
};

/*!
 * Fraction of bins more than @p depthDb below the running median of their
 * ±refSize/2 neighbourhood (edges replicate the end values). The frame is
 * "energetic" (worth counting) when its median magnitude exceeds 1e-7.
 */
[[nodiscard]] HoleCount holeFraction(std::span<const float> magnitudes, int refSize, double depthDb);

struct Reading
{
    double ratio{0.0};
    int offset{-1};
};

enum class MdctWindowShape : uint8_t
{
    Kbd = 0,  ///< AAC (FFmpeg, FDK)
    Vorbis,
    Sine,     ///< AAC (other encoders)
};

/*!
 * Peak/median hole-fraction ratio over the 1024 alignments of a 2048-sample
 * MDCT (the AAC and Vorbis long block) on a mono excerpt. nullopt when the
 * excerpt is too short or the 2-16 kHz band is nearly empty.
 */
[[nodiscard]] std::optional<Reading> mdctAlignment(std::span<const float> mono, int sampleRate,
                                                   MdctWindowShape shape);

/*!
 * Same statistic over the 576 granule alignments of the MPEG-1 Layer III
 * hybrid analysis filterbank (polyphase bank + 18-point MDCT + alias
 * reduction). nullopt when the excerpt is too short or silent.
 */
[[nodiscard]] std::optional<Reading> mp3GranuleAlignment(std::span<const float> mono);

/*!
 * Quantizer-step test (Derrien, "Detection of Genuine Lossless Audio Files",
 * JAES 2019). AAC and MP3 decoders rebuild every coefficient as
 * q^(4/3) · 2^(sf/4) with integer q, one scalefactor per band. At the codec's
 * alignment, |X|^(3/4) of each band therefore sits on an evenly spaced grid.
 * Unlike the hole test this survives a limiter or a gain change, which fill
 * holes but barely move the larger steps.
 *
 * A band "hits" when, for one of the scales n / max(|X|^(3/4)) with
 * n = 1..12, its rounding-error energy falls 3 standard deviations below that
 * of uniform error (K/12 ± √(K/180) for K lines). Returns nullopt for a band
 * whose largest magnitude is below the silence floor.
 */
[[nodiscard]] std::optional<bool> stepsHit(std::span<const float> magnitudes, std::span<const int> lines);

struct StepsReading
{
    double fraction{0.0};  ///< Bands on the step grid at the best alignment (best channel)
    double baseline{0.0};  ///< Median of the same over other alignments
    int offset{-1};
};

/*!
 * Quantizer-step fraction over the 1024 alignments of the AAC long block
 * (scalefactor bands 22-45, about 3.4-19 kHz), scoring the best channel.
 * Two channels are taken as left and right and read as mid, side, left and
 * right (joint stereo keeps the steps in M/S, L/R stereo in L and R); any
 * other count is read channel by channel. 44.1 and 48 kHz only.
 */
[[nodiscard]] std::optional<StepsReading> aacStepsAlignment(std::span<const std::span<const float>> channels,
                                                            int sampleRate, MdctWindowShape shape);

/*!
 * The same over the 576 MP3 granule alignments (scalefactor bands 12-21).
 * Lines 0-2 and 15-17 of each subband are skipped: the polyphase bank's
 * overlap leaks between neighbouring subbands there. 32, 44.1 and 48 kHz.
 */
[[nodiscard]] std::optional<StepsReading> mp3StepsAlignment(std::span<const std::span<const float>> channels,
                                                            int sampleRate);

//! Audio the grid is read from: the channel average, plus left/right for stereo.
struct Excerpt
{
    std::vector<float> mono;
    std::vector<float> left;   ///< Empty unless the stream is stereo
    std::vector<float> right;  ///< Empty unless the stream is stereo
};

//! Every reading on one excerpt.
[[nodiscard]] CodecGridAnalysis analyse(const Excerpt& excerpt, int sampleRate);
//! Mono only: the hole readings and single-channel step readings.
[[nodiscard]] CodecGridAnalysis analyse(std::span<const float> mono, int sampleRate);

/*!
 * Builds the excerpt the grid is read from, avoiding clipped audio.
 *
 * Decoded lossy audio often overshoots full scale; written to integer PCM it
 * clips, and every clipped sample spreads energy over all coefficients of
 * its frame, filling the holes the grid is made of. So instead of one fixed
 * stretch, the stream is cut into chunks of ChunkFrames (a multiple of 9216,
 * the least common multiple of the MP3 granule and the AAC/Vorbis hop) and
 * the chunks with the fewest clipped samples (then the loudest) are kept.
 * Because every chunk starts on a multiple of 9216 frames, concatenating
 * them keeps the encoder's frame alignment.
 *
 * A discontinuity (sampled reading) starts a new run with its own
 * alignment; the excerpt only uses chunks from one run, the one with the
 * most chunks.
 */
class ExcerptCollector
{
public:
    static constexpr uint64_t ChunkFrames = 4 * 9216;
    static constexpr float ClipLevel      = 0.9999F;

    ExcerptCollector(int channels, uint64_t maxFrames, uint64_t minFrames);

    void add(std::span<const float> interleaved);
    void markDiscontinuity();

    //! The selected chunks in stream order, or empty when fewer than the minimum frames were seen.
    [[nodiscard]] Excerpt excerpt() const;

private:
    struct Chunk
    {
        int run{0};
        uint64_t index{0};
        uint32_t clipped{0};
        double energy{0.0};
        std::vector<float> mono;
        std::vector<float> left;   // stereo only
        std::vector<float> right;  // stereo only
    };

    void finishChunk();
    void reserveCurrent();

    int m_channels;
    std::size_t m_maxChunks;
    uint64_t m_minFrames;
    int m_run{0};
    uint64_t m_runChunks{0};
    Chunk m_current;
    std::vector<Chunk> m_kept;
};

} // namespace Fooyin::FakeBitrate::Grid
