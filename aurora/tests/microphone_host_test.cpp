#include "../microphone_format.h"
#include "../microphone_host.h"

#include <QCoreApplication>
#include <QDebug>
#include <cstdio>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

extern "C" void megler_microphone_push(const int16_t *, int) {}

static QAudioFormat format(int rate, int channels, int bits, QAudioFormat::SampleType type,
                           QAudioFormat::Endian order = QAudioFormat::LittleEndian)
{
    QAudioFormat result = audioInputFormat(rate);
    result.setChannelCount(channels);
    result.setSampleSize(bits);
    result.setSampleType(type);
    result.setByteOrder(order);
    return result;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QAudioFormat stereo = format(48000, 2, 16, QAudioFormat::SignedInt);
    const char data[] = {0, 0x40, 0, 0x20, 0, char(0x80), 0, 0x40};
    std::vector<int16_t> result;
    MicrophoneConverter converter(stereo, 48000, 1);
    const auto push = [&result](const int16_t *samples, int frames) {
        result.insert(result.end(), samples, samples + frames);
    };
    for (char byte : data) converter.write(&byte, 1, push);
    CHECK((result == std::vector<int16_t>{12288, -8192}));

    result.clear();
    MicrophoneConverter mono(format(8000, 1, 8, QAudioFormat::UnSignedInt), 16000, 2);
    const char samples[] = {0, char(128), char(255)};
    mono.write(samples, sizeof(samples), [&result](const int16_t *p, int frames) {
        result.insert(result.end(), p, p + frames * 2);
    });
    CHECK((result == std::vector<int16_t>{-32768, -32768, -32768, -32768, 0, 0, 0, 0,
                                          32512, 32512, 32512, 32512}));

    result.clear();
    MicrophoneConverter big(format(16000, 1, 24, QAudioFormat::SignedInt, QAudioFormat::BigEndian), 8000, 1);
    const char be[] = {char(0x7f), char(0xff), char(0xff), char(0x80), 0, 0};
    big.write(be, sizeof(be), push);
    CHECK((result == std::vector<int16_t>{-32768}));

    result.clear();
    MicrophoneConverter floating(format(8000, 1, 32, QAudioFormat::Float), 8000, 1);
    const char floats[] = {0, 0, char(0x80), 0x3f, 0, 0, char(0xc0), 0x7f,
                           0, 0, char(0x80), char(0xbf)};
    floating.write(floats, sizeof(floats), push);
    CHECK((result == std::vector<int16_t>{32767, 0, -32768}));

    megler_microphone_host host = auroraMicrophoneHost();
    CHECK(host.start && host.stop);
    CHECK(!host.start(host.user, 0, 1));
    CHECK(!host.start(host.user, 8000, 3));
    host.start(host.user, 8000, 1);
    host.stop(host.user);
    host.start(host.user, 16000, 2);
    host.stop(host.user);
    auroraMicrophoneShutdown();
    CHECK(!host.start(host.user, 8000, 1));
    auroraMicrophoneShutdown();
    return 0;
}
