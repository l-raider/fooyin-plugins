#pragma once

// A minimal raw PCM decoder and a writable metadata reader for tests.
// Files contain a 16-byte header ("ACRW", sample rate, channels, SampleFormat)
// followed by interleaved PCM. Extension: *.acraw (seekable).

#include <core/engine/audiobuffer.h>
#include <core/engine/audioformat.h>
#include <core/engine/audioinput.h>
#include <core/engine/audioloader.h>
#include <core/track.h>

#include <QFile>
#include <QIODevice>

#include <cstring>
#include <memory>
#include <span>

namespace Fooyin::AudioChecksum::TestSupport {

using namespace Qt::StringLiterals;

constexpr qint64 RawHeaderBytes = 16;

class RawTestDecoder : public AudioDecoder
{
public:
    [[nodiscard]] QStringList extensions() const override
    {
        return {u"acraw"_s};
    }
    [[nodiscard]] bool isSeekable() const override
    {
        return true;
    }

    std::optional<AudioFormat> init(const AudioSource& source, const Track& /*track*/,
                                    DecoderOptions /*options*/) override
    {
        m_device = source.device;
        if(!m_device || !m_device->isOpen()) {
            return {};
        }
        const QByteArray header = m_device->read(RawHeaderBytes);
        if(header.size() != RawHeaderBytes || !header.startsWith("ACRW")) {
            return {};
        }
        uint32_t fields[3];
        std::memcpy(fields, header.constData() + 4, sizeof(fields));
        m_format = AudioFormat{static_cast<SampleFormat>(fields[2]), static_cast<int>(fields[0]),
                               static_cast<int>(fields[1])};
        return m_format;
    }

    void stop() override { }

    void seek(uint64_t pos) override
    {
        const auto frame = static_cast<qint64>(m_format.framesForDuration(pos));
        m_device->seek(RawHeaderBytes + frame * m_format.bytesPerFrame());
        m_position = pos;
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
        AudioBuffer buffer{reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(usable),
                           m_format, m_position};
        m_position += m_format.durationForFrames(static_cast<int>(usable / frameBytes));
        return buffer;
    }

private:
    QIODevice* m_device{nullptr};
    AudioFormat m_format;
    uint64_t m_position{0};
};

//! Stands in for a tag library that can write the container (e.g. TagLib for M4B/WV).
class WritableTestReader : public AudioReader
{
public:
    [[nodiscard]] QStringList extensions() const override
    {
        return {u"acraw"_s};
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

inline std::shared_ptr<AudioLoader> makeTestLoader()
{
    auto loader = std::make_shared<AudioLoader>();
    loader->addDecoder(u"RawTestDecoder"_s, []() { return std::make_unique<RawTestDecoder>(); });
    loader->addReader(u"WritableTestReader"_s, []() { return std::make_unique<WritableTestReader>(); });
    return loader;
}

inline bool writeRawFile(const QString& path, int sampleRate, int channels, SampleFormat format,
                         std::span<const std::byte> pcm)
{
    QFile file{path};
    if(!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    const uint32_t fields[3]{static_cast<uint32_t>(sampleRate), static_cast<uint32_t>(channels),
                             static_cast<uint32_t>(format)};
    file.write("ACRW", 4);
    file.write(reinterpret_cast<const char*>(fields), sizeof(fields));
    file.write(reinterpret_cast<const char*>(pcm.data()), static_cast<qint64>(pcm.size()));
    return true;
}

} // namespace Fooyin::AudioChecksum::TestSupport
