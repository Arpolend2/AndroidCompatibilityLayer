#include "pch.h"

#include "player/SpeechHost.h"

#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.SpeechSynthesis.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace megler::app {
namespace {

using winrt::Windows::Foundation::AsyncStatus;
using winrt::Windows::Foundation::IAsyncOperation;
using winrt::Windows::Media::SpeechSynthesis::SpeechSynthesisStream;
using winrt::Windows::Media::SpeechSynthesis::SpeechSynthesizer;
using winrt::Windows::Media::SpeechSynthesis::VoiceGender;
using winrt::Windows::Media::SpeechSynthesis::VoiceInformation;
using winrt::Windows::Storage::Streams::Buffer;
using winrt::Windows::Storage::Streams::InputStreamOptions;

/// How long a call of the core's waits for this host's thread at most: the voices, and an utterance being made (a long one
/// on a slow phone takes seconds; the framework asks for a sentence or so at a time).
constexpr std::chrono::seconds voicesLimit{15}, speakLimit{120};
/// The largest stream read: half an hour of 22 kHz mono, far more than a piece of an utterance makes.
constexpr uint64_t streamLimit = 80ull << 20;

/// A thread of the multithreaded apartment that runs what is posted to it, in order.
class Worker {
public:
    Worker() : thread_([this] { loop(); }) {}
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    /// `f` run on this thread, the caller waiting for it up to `limit`: false when it had not ended by then (it still runs,
    /// and what it fills must be the caller's to share: a shared_ptr's).
    bool run(std::function<void()> f, std::chrono::seconds limit) {
        struct Done {
            std::mutex mutex;
            std::condition_variable cv;
            bool done = false;
        };
        auto done = std::make_shared<Done>();
        post([f = std::move(f), done] {
            f();
            std::lock_guard<std::mutex> l(done->mutex);
            done->done = true;
            done->cv.notify_all();
        });
        std::unique_lock<std::mutex> lock(done->mutex);
        return done->cv.wait_for(lock, limit, [&done] { return done->done; });
    }

    /// `f` run on this thread, no one waiting.
    void post(std::function<void()> f) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            queue_.push_back([f = std::move(f)] {
                try {
                    f();
                } catch (const winrt::hresult_error& e) {
                    shellLog::write(format("speech: an error of Windows' (0x%08X): %s", unsigned(e.code()), narrow(e.message()).c_str()));
                } catch (...) {
                    shellLog::write("speech: an unexpected exception");
                }
            });
        }
        wake_.notify_one();
    }

private:
    void loop() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        for (;;) {
            std::function<void()> work;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [this] { return !queue_.empty(); });
                work = std::move(queue_.front());
                queue_.pop_front();
            }
            work();
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> queue_;
    std::thread thread_;
};

/// Where synthesis runs, and where a stop cancels it (a thread of its own: the first is busy with what it stops).
Worker& worker() {
    // Never destroyed: an app's thread may be in a call when the process ends.
    static Worker* const w = new Worker();
    return *w;
}
Worker& stopper() {
    static Worker* const w = new Worker();
    return *w;
}

// The synthesis that runs, under gMutex: whether one does (from the core's call to its return), whether it was asked to
// stop, and Windows' operation while there is one.
std::mutex gMutex;
bool gSpeaking = false, gStopAsked = false;
IAsyncOperation<SpeechSynthesisStream> gRunning{nullptr};
/// The synthesizer, on the worker's thread alone.
SpeechSynthesizer gSynth{nullptr};
/// The voices as the log last said them.
std::string gVoicesSaid;

std::vector<megler_speech_voice> voicesNow() {
    std::vector<megler_speech_voice> out;
    winrt::hstring defaultId;
    try {
        if (const VoiceInformation d = SpeechSynthesizer::DefaultVoice()) defaultId = d.Id();
    } catch (const winrt::hresult_error&) {
        // (no voice at all: there is no default either)
    }
    std::string said;
    for (const VoiceInformation& v : SpeechSynthesizer::AllVoices()) {
        megler_speech_voice o = {};
        snprintf(o.id, sizeof(o.id), "%s", narrow(v.Id()).c_str());
        snprintf(o.name, sizeof(o.name), "%s", narrow(v.DisplayName()).c_str());
        snprintf(o.language, sizeof(o.language), "%s", narrow(v.Language()).c_str());
        o.gender = v.Gender() == VoiceGender::Female ? MEGLER_SPEECH_FEMALE : v.Gender() == VoiceGender::Male ? MEGLER_SPEECH_MALE : MEGLER_SPEECH_UNKNOWN;
        o.is_default = !defaultId.empty() && v.Id() == defaultId;
        said += format("%s%s (%s%s)", said.empty() ? "" : ", ", o.name, o.language, o.is_default ? ", default" : "");
        out.push_back(o);
    }
    if (said != gVoicesSaid) {
        gVoicesSaid = said;
        shellLog::write(out.empty() ? std::string("speech: Windows has no voice installed (its speech settings add them)") : "speech: Windows' voices: " + said);
    }
    return out;
}

int MEGLER_CB voicesThunk(void*, megler_speech_voice* out, int max) {
    auto r = std::make_shared<std::vector<megler_speech_voice>>();
    if (!worker().run([r] { *r = voicesNow(); }, voicesLimit)) {
        shellLog::write("speech: Windows did not list its voices in time");
        return 0;
    }
    const int n = std::min(int(r->size()), std::max(max, 0));
    for (int i = 0; i < n; i++) out[i] = (*r)[size_t(i)];
    return n;
}

/// What a synthesis made: its samples, their format, each mark's name and frame, and how it ended.
struct Made {
    std::vector<int16_t> pcm;
    int rate = 0, channels = 0;
    std::vector<std::pair<std::string, long long>> marks;
    int status = MEGLER_SPEECH_FAILED;
};

uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

/// The WAV's sound as 16-bit samples, from 16-bit, 8-bit or float PCM (WAVE_FORMAT_EXTENSIBLE's too): false where it is none of them.
bool readWav(const uint8_t* p, size_t n, Made& m) {
    if (n < 12 || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4)) return false;
    int tag = 0, bits = 0;
    const uint8_t* data = nullptr;
    size_t size = 0, at = 12;
    while (at + 8 <= n) {
        const uint32_t chunk = le32(p + at + 4);
        const uint8_t* body = p + at + 8;
        const size_t avail = n - (at + 8);
        if (!memcmp(p + at, "fmt ", 4) && chunk >= 16 && avail >= 16) {
            tag = le16(body);
            m.channels = le16(body + 2);
            m.rate = int(le32(body + 4));
            bits = le16(body + 14);
            if (tag == 0xFFFE && chunk >= 26 && avail >= 26) tag = le16(body + 24); // (the extensible form's sub-format)
        } else if (!memcmp(p + at, "data", 4)) {
            data = body;
            // (a size of 0 or more than there is: a stream's header written before its end; the rest of it is the sound)
            size = chunk == 0 || chunk > avail ? avail : chunk;
            break;
        }
        if (chunk > n) break;
        at += 8 + size_t(chunk) + (chunk & 1);
    }
    if (!data || m.rate <= 0 || m.channels <= 0 || m.channels > 8) return false;
    if (tag == 1 && bits == 16) {
        m.pcm.resize(size / 2);
        if (!m.pcm.empty()) memcpy(m.pcm.data(), data, m.pcm.size() * 2);
    } else if (tag == 1 && bits == 8) {
        m.pcm.resize(size);
        for (size_t i = 0; i < size; i++) m.pcm[i] = int16_t((int(data[i]) - 128) << 8);
    } else if (tag == 3 && bits == 32) {
        m.pcm.resize(size / 4);
        for (size_t i = 0; i < m.pcm.size(); i++) {
            float f;
            memcpy(&f, data + i * 4, 4);
            f = std::max(-1.0f, std::min(1.0f, f));
            m.pcm[i] = int16_t(f * 32767.0f);
        }
    } else {
        shellLog::write(format("speech: Windows made sound of a form this cannot read (format %d, %d bits)", tag, bits));
        return false;
    }
    m.pcm.resize(m.pcm.size() / size_t(m.channels) * size_t(m.channels));
    return true;
}

bool stopAsked() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gStopAsked;
}

void speakNow(const std::wstring& voiceId, const std::wstring& ssml, Made& m) {
    if (!gSynth) gSynth = SpeechSynthesizer();
    VoiceInformation chosen{nullptr};
    if (!voiceId.empty())
        for (const VoiceInformation& v : SpeechSynthesizer::AllVoices())
            if (v.Id() == voiceId) {
                chosen = v;
                break;
            }
    if (!chosen) chosen = SpeechSynthesizer::DefaultVoice();
    if (chosen) gSynth.Voice(chosen);
    IAsyncOperation<SpeechSynthesisStream> op = gSynth.SynthesizeSsmlToStreamAsync(ssml);
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gRunning = op;
        if (gStopAsked) op.Cancel();
    }
    SpeechSynthesisStream stream{nullptr};
    try {
        stream = op.get();
    } catch (const winrt::hresult_error& e) {
        {
            std::lock_guard<std::mutex> lock(gMutex);
            gRunning = nullptr;
        }
        if (op.Status() == AsyncStatus::Canceled || stopAsked()) {
            m.status = MEGLER_SPEECH_STOPPED;
            return;
        }
        shellLog::write(format("speech: Windows did not speak it (0x%08X): %s", unsigned(e.code()), narrow(e.message()).c_str()));
        return;
    }
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gRunning = nullptr;
    }
    if (stopAsked()) {
        stream.Close();
        m.status = MEGLER_SPEECH_STOPPED;
        return;
    }
    const uint64_t size = stream.Size();
    if (size > streamLimit) {
        shellLog::write(format("speech: Windows made %llu bytes of sound, more than is read", (unsigned long long)size));
        stream.Close();
        return;
    }
    Buffer buffer(uint32_t(size ? size : 1));
    const auto read = stream.ReadAsync(buffer, uint32_t(size), InputStreamOptions::None).get();
    if (!readWav(read.data(), read.Length(), m)) {
        stream.Close();
        return;
    }
    for (const auto& marker : stream.Markers())
        m.marks.emplace_back(narrow(marker.Text()), (long long)(marker.Time().count() * m.rate / 10000000));
    stream.Close();
    m.status = MEGLER_SPEECH_DONE;
}

int MEGLER_CB speakThunk(void*, const char* voice, const char* ssml, const megler_speech_sink* sink) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gSpeaking = true;
        gStopAsked = false;
    }
    auto m = std::make_shared<Made>();
    const std::wstring id = widen(voice ? voice : ""), text = widen(ssml ? ssml : "");
    const bool ended = worker().run([m, id, text] { speakNow(id, text, *m); }, speakLimit);
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gSpeaking = false;
    }
    if (!ended) {
        shellLog::write("speech: Windows had not spoken it after two minutes");
        return MEGLER_SPEECH_FAILED;
    }
    if (m->status != MEGLER_SPEECH_DONE) return m->status;
    // (handed over here, on the caller's thread, as the core's sink asks of no thread in particular)
    sink->format(sink->user, m->rate, m->channels);
    const int frames = int(m->pcm.size() / size_t(m->channels)), chunk = 8192;
    for (int at = 0; at < frames; at += chunk) sink->audio(sink->user, m->pcm.data() + size_t(at) * size_t(m->channels), std::min(chunk, frames - at));
    for (const auto& mark : m->marks) sink->mark(sink->user, mark.first.c_str(), mark.second);
    return MEGLER_SPEECH_DONE;
}

void MEGLER_CB stopThunk(void*) {
    IAsyncOperation<SpeechSynthesisStream> op{nullptr};
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (!gSpeaking) return;
        gStopAsked = true;
        op = gRunning;
    }
    if (op) stopper().post([op] { op.Cancel(); });
}

} // namespace

SpeechHost& SpeechHost::shared() {
    // Never destroyed: an app's threads may still be in a call when the process ends.
    static SpeechHost* const host = new SpeechHost();
    return *host;
}

megler_speech_host SpeechHost::callbacks() {
    megler_speech_host host = {};
    host.user = this;
    host.voices = &voicesThunk;
    host.speak = &speakThunk;
    host.stop = &stopThunk;
    return host;
}

std::string SpeechHost::summary() {
    megler_speech_voice v[64];
    const int n = voicesThunk(nullptr, v, 64);
    std::string out = format("%d voices", n);
    for (int i = 0; i < n; i++) out += format("%s%s (%s, %s%s)", i ? ", " : ": ", v[i].name, v[i].language,
                                              v[i].gender == MEGLER_SPEECH_FEMALE ? "female" : v[i].gender == MEGLER_SPEECH_MALE ? "male" : "?",
                                              v[i].is_default ? ", default" : "");
    return out;
}

} // namespace megler::app
