#include "microphone_host.h"
#include "microphone_format.h"

#include <QAudioDeviceInfo>
#include <QAudioInput>
#include <QDebug>
#include <QIODevice>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>

namespace {

class MicrophoneSink : public QIODevice
{
public:
    MicrophoneSink(const QAudioFormat &format, int rate, int channels)
        : m_converter(format, rate, channels) { open(QIODevice::WriteOnly); }
    bool isSequential() const override { return true; }
    void disable()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_enabled = false;
    }

protected:
    qint64 readData(char *, qint64) override { return -1; }
    qint64 writeData(const char *data, qint64 size) override
    {
        if (!data || size <= 0) return 0;
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_enabled) return size;
        m_converter.write(data, static_cast<std::size_t>(size), [this](const int16_t *samples, int frames) {
            if (!m_reported) {
                m_reported = true;
                qInfo("ACL microphone: first PCM");
            }
            megler_microphone_push(samples, frames);
        });
        return size;
    }

private:
    std::mutex m_mutex;
    MicrophoneConverter m_converter;
    bool m_enabled = true;
    bool m_reported = false;
};

class MicrophoneThread : public QThread
{
public:
    MicrophoneThread(int rate, int channels) : m_rate(rate), m_channels(channels) {}

    bool waitForStart()
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_ready.wait(lock, [this] { return m_done; });
        return m_ok;
    }
    void stop() { m_stopping.store(true); quit(); }

protected:
    void run() override
    {
        const QAudioDeviceInfo device = QAudioDeviceInfo::defaultInputDevice();
        QAudioFormat requested = audioInputFormat(m_rate);
        requested.setChannelCount(m_channels);
        QAudioFormat format;
        if (!device.isNull()) {
            format = audioChooseFormat(requested, device.nearestFormat(requested), device.preferredFormat(),
                                       device.supportedSampleRates(),
                                       [&device](const QAudioFormat &candidate) {
                return device.isFormatSupported(candidate);
            });
        }
        std::unique_ptr<MicrophoneSink> sink;
        std::unique_ptr<QAudioInput> input;
        bool ok = false;
        if (!m_stopping.load() && format.isValid()) {
            sink.reset(new MicrophoneSink(format, m_rate, m_channels));
            input.reset(new QAudioInput(device, format));
            QAudioInput *audio = input.get();
            QObject::connect(audio, &QAudioInput::stateChanged, audio, [this, audio](QAudio::State state) {
                if (state == QAudio::StoppedState && !m_stopping.load() && audio->error() != QAudio::NoError)
                    qWarning("ACL microphone: input stopped");
            });
            input->start(sink.get());
            ok = input->error() == QAudio::NoError && input->state() != QAudio::StoppedState;
        }
        if (ok) {
            qInfo("ACL microphone: started");
            qInfo() << "ACL microphone: input format" << format << "requested rate" << m_rate
                    << "channels" << m_channels;
        } else {
            qWarning("ACL microphone: start failed");
            if (input) qWarning() << "ACL microphone: Qt input error" << input->error();
        }
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_ok = ok;
            m_done = true;
        }
        m_ready.notify_all();
        QTimer stopTimer;
        QObject::connect(&stopTimer, &QTimer::timeout, &stopTimer, [this] {
            if (m_stopping.load()) quit();
        });
        stopTimer.start(20);
        if (ok && !m_stopping.load()) exec();
        if (sink) sink->disable();
        if (input) input->stop();
    }

private:
    int m_rate;
    int m_channels;
    std::atomic<bool> m_stopping{false};
    std::mutex m_mutex;
    std::condition_variable m_ready;
    bool m_done = false;
    bool m_ok = false;
};

struct Host {
    std::mutex mutex;
    std::unique_ptr<MicrophoneThread> thread;
    bool shutdown = false;

    void stop()
    {
        if (!thread) return;
        thread->stop();
        thread->wait();
        thread.reset();
        qInfo("ACL microphone: stopped");
    }
};

Host &host()
{
    static Host *value = new Host;
    return *value;
}

bool MEGLER_CB start(void *, int rate, int channels)
{
    Host &h = host();
    std::lock_guard<std::mutex> lock(h.mutex);
    h.stop();
    if (h.shutdown || rate < 4000 || rate > 192000 || (channels != 1 && channels != 2)) {
        qWarning("ACL microphone: start failed");
        return false;
    }
    h.thread.reset(new MicrophoneThread(rate, channels));
    h.thread->start();
    if (h.thread->waitForStart()) return true;
    h.stop();
    return false;
}

void MEGLER_CB stop(void *) { auroraMicrophoneStop(); }

}

megler_microphone_host auroraMicrophoneHost()
{
    megler_microphone_host callbacks = {};
    callbacks.start = start;
    callbacks.stop = stop;
    return callbacks;
}

void auroraMicrophoneStop()
{
    Host &h = host();
    std::lock_guard<std::mutex> lock(h.mutex);
    h.stop();
}

void auroraMicrophoneShutdown()
{
    Host &h = host();
    std::lock_guard<std::mutex> lock(h.mutex);
    h.shutdown = true;
    h.stop();
}
