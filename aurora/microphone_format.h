#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_MICROPHONE_FORMAT_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_MICROPHONE_FORMAT_H

#include "audio_format.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

class MicrophoneConverter
{
public:
    MicrophoneConverter(const QAudioFormat &format, int rate, int channels)
        : m_format(format), m_rate(rate), m_channels(channels) {}

    template <class Push>
    void write(const char *data, std::size_t size, Push push)
    {
        const std::size_t frameBytes = static_cast<std::size_t>(m_format.bytesPerFrame());
        std::vector<int16_t> output;
        output.reserve(512);
        while (size) {
            const std::size_t take = std::min(size, frameBytes - m_pending.size());
            m_pending.insert(m_pending.end(), data, data + take);
            data += take;
            size -= take;
            if (m_pending.size() != frameBytes) continue;

            const int bytes = m_format.sampleSize() / 8;
            const int left = sample(m_pending.data());
            const int right = m_format.channelCount() == 2 ? sample(m_pending.data() + bytes) : left;
            m_phase += m_rate;
            while (m_phase >= m_format.sampleRate()) {
                m_phase -= m_format.sampleRate();
                if (m_channels == 1) output.push_back(static_cast<int16_t>((left + right) / 2));
                else {
                    output.push_back(static_cast<int16_t>(left));
                    output.push_back(static_cast<int16_t>(right));
                }
                if (output.size() >= 512) {
                    push(output.data(), static_cast<int>(output.size() / m_channels));
                    output.clear();
                }
            }
            m_pending.clear();
        }
        if (!output.empty()) push(output.data(), static_cast<int>(output.size() / m_channels));
    }

private:
    int sample(const char *data) const
    {
        const int bits = m_format.sampleSize();
        const int bytes = bits / 8;
        uint64_t raw = 0;
        for (int i = 0; i < bytes; ++i) {
            const int index = m_format.byteOrder() == QAudioFormat::LittleEndian ? i : bytes - 1 - i;
            raw |= static_cast<uint64_t>(static_cast<unsigned char>(data[index])) << (8 * i);
        }
        if (m_format.sampleType() == QAudioFormat::Float) {
            double value;
            if (bits == 32) {
                const uint32_t word = static_cast<uint32_t>(raw);
                float f;
                std::memcpy(&f, &word, sizeof(f));
                value = f;
            } else {
                std::memcpy(&value, &raw, sizeof(value));
            }
            if (!std::isfinite(value)) return 0;
            value = std::max(-1.0, std::min(1.0, value));
            return std::max(-32768, std::min(32767, static_cast<int>(value * 32768.0)));
        }
        const int64_t midpoint = int64_t(1) << (bits - 1);
        const int64_t signedValue = m_format.sampleType() == QAudioFormat::UnSignedInt
            ? static_cast<int64_t>(raw) - midpoint
            : (raw & static_cast<uint64_t>(midpoint))
                ? static_cast<int64_t>(raw) - (int64_t(1) << bits)
                : static_cast<int64_t>(raw);
        return static_cast<int>(bits >= 16 ? signedValue / (int64_t(1) << (bits - 16))
                                           : signedValue * (int64_t(1) << (16 - bits)));
    }

    QAudioFormat m_format;
    int m_rate;
    int m_channels;
    int64_t m_phase = 0;
    std::vector<char> m_pending;
};

#endif
