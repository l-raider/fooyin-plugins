/*
 * Fooyin Genre Tagger Plugin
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

// A minimal fooyin decoder for tests: files contain a 16-byte header
// ("FBRW", sample rate, channels, SampleFormat) followed by interleaved PCM.
//
//   *.fbraw    seekable, as are *.flac and *.mp3 for tests that depend on the format
//   *.fbrawns  not seekable
//   *.fberr    returns a decode error after the first buffer
//   *.wma      ends with the error "End of file", as fooyin's FFmpeg decoder does for WMA
//   *.block blocks every read until the decoder is aborted

#include <core/engine/audiobuffer.h>
#include <core/engine/audioformat.h>
#include <core/engine/audioinput.h>
#include <core/engine/audioloader.h>
#include <core/track.h>

#include <QFile>
#include <QFileInfo>
#include <QIODevice>

#include <atomic>
#include <chrono>
#include <thread>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

namespace Fooyin::GenreTagger::TestSupport {

using namespace Qt::StringLiterals;

constexpr qint64 RawHeaderBytes = 16;

class RawTestDecoder : public AudioDecoder
{
public:
    static inline std::atomic<int> instances{0};
    static inline std::atomic<int> seeks{0};
    static inline std::atomic<int> blockedReads{0};

    RawTestDecoder()
    {
        ++instances;
    }
    ~RawTestDecoder() override
    {
        --instances;
    }

    [[nodiscard]] QStringList extensions() const override
    {
        return {u"fbraw"_s, u"fbrawns"_s, u"fberr"_s, u"wma"_s, u"block"_s, u"flac"_s, u"mp3"_s};
    }
    [[nodiscard]] bool isSeekable() const override
    {
        return m_seekable;
    }

    std::optional<AudioFormat> init(const AudioSource& source, const Track& /*track*/, DecoderOptions /*options*/) override
    {
        m_device = source.device;
        if(!m_device || !m_device->isOpen()) {
            return {};
        }
        const QByteArray header = m_device->read(RawHeaderBytes);
        if(header.size() != RawHeaderBytes || !header.startsWith("FBRW")) {
            return {};
        }
        uint32_t fields[3];
        std::memcpy(fields, header.constData() + 4, sizeof(fields));
        m_format = AudioFormat{static_cast<SampleFormat>(fields[2]), static_cast<int>(fields[0]),
                               static_cast<int>(fields[1])};
        const QString suffix = QFileInfo{source.filepath}.suffix();
        m_seekable           = suffix != u"fbrawns"_s;
        m_failAfterFirst     = suffix == u"fberr"_s;
        m_endsWithError      = suffix == u"wma"_s;
        m_block              = suffix == u"block"_s;
        return m_format;
    }

    void stop() override { }

    void seek(uint64_t pos) override
    {
        ++seeks;
        const auto frame = static_cast<qint64>(m_format.framesForDuration(pos));
        m_device->seek(RawHeaderBytes + frame * m_format.bytesPerFrame());
        m_position = pos;
    }

    ReadResult readAudio(size_t bytes) override
    {
        if(m_block) {
            ++blockedReads;
            while(!abortToken().stop_requested()) {
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
            }
            return ReadResult::errorResult(u"Aborted"_s);
        }
        if(m_failAfterFirst && m_buffersRead > 0) {
            return ReadResult::errorResult(u"Simulated decoder failure"_s);
        }
        ReadResult result = AudioDecoder::readAudio(bytes);
        if(m_endsWithError && result.status == ReadStatus::EndOfStream) {
            return ReadResult::errorResult(u"End of file"_s);
        }
        return result;
    }

    AudioBuffer readBuffer(size_t bytes) override
    {
        const qint64 frameBytes = m_format.bytesPerFrame();
        const qint64 wanted     = static_cast<qint64>(bytes) / frameBytes * frameBytes;
        const QByteArray data   = m_device->read(std::max(frameBytes, wanted));
        const qint64 usable     = data.size() / frameBytes * frameBytes;
        if(usable <= 0) {
            return {};
        }
        ++m_buffersRead;
        AudioBuffer buffer{reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(usable), m_format,
                           m_position};
        m_position += m_format.durationForFrames(static_cast<int>(usable / frameBytes));
        return buffer;
    }

private:
    QIODevice* m_device{nullptr};
    AudioFormat m_format;
    bool m_seekable{true};
    bool m_failAfterFirst{false};
    bool m_endsWithError{false};
    bool m_block{false};
    uint64_t m_position{0};
    int m_buffersRead{0};
};

//! AudioLoader with only the raw test decoder registered.
inline std::shared_ptr<AudioLoader> makeTestLoader()
{
    auto loader = std::make_shared<AudioLoader>();
    loader->addDecoder(u"RawTestDecoder"_s, []() { return std::make_unique<RawTestDecoder>(); });
    return loader;
}

//! Reader that claims metadata writing, so results are writable.
class WritableTestReader : public AudioReader
{
public:
    [[nodiscard]] QStringList extensions() const override
    {
        return {u"fbraw"_s, u"fbrawns"_s, u"fberr"_s, u"wma"_s, u"block"_s, u"flac"_s, u"mp3"_s};
    }
    [[nodiscard]] bool canReadCover() const override
    {
        return false;
    }
    [[nodiscard]] bool canWriteMetaData() const override
    {
        return true;
    }
    [[nodiscard]] bool readTrack(const AudioSource& /*source*/, Track& /*track*/) override
    {
        return true;
    }
};

//! makeTestLoader() plus a reader that can write tags, so results are savable.
inline std::shared_ptr<AudioLoader> makeWritableTestLoader()
{
    auto loader = makeTestLoader();
    loader->addReader(u"WritableTestReader"_s, []() { return std::make_unique<WritableTestReader>(); });
    return loader;
}

template <typename Sample>
bool writeRawFile(const QString& path, int sampleRate, int channels, SampleFormat format, std::span<const Sample> pcm)
{
    QFile file{path};
    if(!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    const uint32_t fields[3]{static_cast<uint32_t>(sampleRate), static_cast<uint32_t>(channels),
                             static_cast<uint32_t>(format)};
    file.write("FBRW", 4);
    file.write(reinterpret_cast<const char*>(fields), sizeof(fields));
    file.write(reinterpret_cast<const char*>(pcm.data()), static_cast<qint64>(pcm.size_bytes()));
    return true;
}

//! Float samples → interleaved S16.
inline std::vector<int16_t> toS16(std::span<const float> samples)
{
    std::vector<int16_t> out(samples.size());
    std::ranges::transform(samples, out.begin(), [](float s) {
        return static_cast<int16_t>(std::clamp(std::lround(s * 32767.0F), -32768L, 32767L));
    });
    return out;
}

//! A Track for a raw test file with lossless CD metadata.
inline Track makeTrack(const QString& path, uint64_t durationMs, const QString& codec = u"FLAC"_s, int bitDepth = 16,
                       bool lossless = true, int bitrate = 0)
{
    Track track{path};
    track.setCodec(codec);
    track.setEncoding(lossless ? u"Lossless"_s : u"Lossy"_s);
    track.setBitDepth(bitDepth);
    track.setBitrate(bitrate);
    track.setDuration(durationMs);
    return track;
}

} // namespace Fooyin::GenreTagger::TestSupport
