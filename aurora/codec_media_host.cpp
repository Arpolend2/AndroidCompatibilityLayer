#include "codec_audio.h"

#include "audio_mp3_codec.h"

#include <cstdio>
#include <deque>
#include <limits>
#include <memory>
#include <new>
#include <vector>

namespace {

struct RoutedPicture {
    const megler_codec_host *host;
    void *picture;
};

struct RoutedDecoder {
    struct Packet {
        std::vector<uint8_t> data;
        int64_t time;
        bool key;
    };
    struct Pending {
        RoutedPicture picture;
        megler_codec_picture value;
    };
    const megler_codec_host *host;
    void *decoder;
    int kind;
    int index;
    megler_codec_format format;
    std::vector<uint8_t> config;
    std::vector<Packet> replay;
    size_t replayBytes = 0;
    bool hardware;
    bool emitted = false;
    /* replay starts at a key frame, so a decoder lost after output can be rebuilt from it. */
    bool resumable = false;
    int64_t lastTime = std::numeric_limits<int64_t>::min();
    std::deque<Pending> pending;
    /* Restarted without a replay: input before the next key frame cannot be decoded. */
    bool awaitKey = false;
    int skipped = 0;
    int restarts = 0;
    int losses = 0;

    RoutedDecoder(const megler_codec_host *callbacks, void *instance, int codecKind,
                  const megler_codec_format &codecFormat, int hostIndex, bool isHardware)
        : host(callbacks), decoder(instance), kind(codecKind), index(hostIndex), format(codecFormat), hardware(isHardware)
    {
        if (format.config_size)
            config.assign(format.config, format.config + format.config_size);
        format.config = config.empty() ? nullptr : config.data();
    }
};

const megler_codec_host &ffmpeg8Host()
{
    static const megler_codec_host host = auroraAudioCodec8Callbacks();
    return host;
}

const megler_codec_host &droidMediaHost()
{
    static const megler_codec_host host = auroraDroidMediaCodecCallbacks();
    return host;
}

const megler_codec_host &mppHost()
{
    static const megler_codec_host host = auroraMppCodecCallbacks();
    return host;
}

bool isHardware(const megler_codec_host *host)
{
    return host == &mppHost() || host == &droidMediaHost();
}

#ifdef ACL_WITH_FFMPEG7_BACKEND
const megler_codec_host &ffmpeg7Host()
{
    static const megler_codec_host host = auroraAudioCodec7Callbacks();
    return host;
}
#endif

const megler_codec_host &mp3Host()
{
    static const megler_codec_host host = auroraMp3CodecCallbacks();
    return host;
}

const megler_codec_host *hostFor(int kind, int index)
{
    if (kind == MEGLER_CODEC_MP3) return index == 0 ? &mp3Host() : nullptr;
    if (kind == MEGLER_CODEC_AAC || kind == MEGLER_CODEC_H264 || kind == MEGLER_CODEC_H265) {
        if (kind != MEGLER_CODEC_AAC) {
            if (index == 0) return &mppHost();
            if (index == 1) return &droidMediaHost();
            index -= 2;
        }
        if (index == 0) return &ffmpeg8Host();
#ifdef ACL_WITH_FFMPEG7_BACKEND
        if (index == 1) return &ffmpeg7Host();
#endif
    }
    return nullptr;
}

bool MEGLER_CB supports(void *, int kind)
{
    for (int i = 0; const megler_codec_host *host = hostFor(kind, i); ++i)
        if (host->supports && host->supports(host->user, kind)) return true;
    return false;
}

void *MEGLER_CB open(void *, int kind, const megler_codec_format *format)
{
    if (!format || (format->config_size && !format->config)) return nullptr;
    for (int i = 0; const megler_codec_host *host = hostFor(kind, i); ++i) {
        if (!host->supports || !host->supports(host->user, kind) || !host->open) {
            if (host == &droidMediaHost())
                std::fprintf(stderr, "ACL codec: droidmedia decoder or FFmpeg 8 unavailable\n");
            continue;
        }
        void *decoder = host->open(host->user, kind, format);
        if (!decoder) continue;
        std::unique_ptr<RoutedDecoder> routed(new (std::nothrow)
            RoutedDecoder(host, decoder, kind, *format, i, isHardware(host)));
        if (!routed) {
            if (host->close) host->close(host->user, decoder);
            return nullptr;
        }
        if ((kind == MEGLER_CODEC_H264 || kind == MEGLER_CODEC_H265) && !routed->hardware)
            std::fprintf(stderr, "ACL codec: video software decoder selected\n");
        return routed.release();
    }
    return nullptr;
}

RoutedDecoder *routed(void *decoder) { return static_cast<RoutedDecoder *>(decoder); }

/* Annex B access unit: decided by its first slice NAL unit. */
bool keyFrame(int kind, const uint8_t *data, size_t size)
{
    for (size_t i = 0; i + 3 < size; ++i) {
        if (data[i] || data[i + 1] || data[i + 2] != 1) continue;
        const uint8_t header = data[i + 3];
        if (kind == MEGLER_CODEC_H264) {
            const int type = header & 0x1f;
            if (type >= 1 && type <= 5) return type == 5;
        } else if (kind == MEGLER_CODEC_H265) {
            const int type = (header >> 1) & 0x3f;
            if (type < 32) return type >= 16 && type <= 21;
        }
        i += 2;
    }
    return false;
}

void clearReplay(RoutedDecoder &d)
{
    d.replay.clear();
    d.replayBytes = 0;
    d.resumable = false;
}

void releasePending(RoutedDecoder &d)
{
    for (const RoutedDecoder::Pending &p : d.pending)
        if (p.picture.host->release_picture) p.picture.host->release_picture(p.picture.host->user, p.picture.picture);
    d.pending.clear();
}

/* After output only the packets from the newest key frame not yet shown onwards are needed. */
void keepForResume(RoutedDecoder &d, const uint8_t *data, size_t size, int64_t time, bool key)
{
    constexpr size_t maxPackets = 900, maxBytes = 48 * 1024 * 1024;
    if (key && !d.resumable) clearReplay(d), d.resumable = true;
    if (!d.resumable) return;
    /* A key frame may start the window once every picture queued before it was shown. */
    size_t start = 0;
    int64_t before = std::numeric_limits<int64_t>::min();
    for (size_t i = 0; i < d.replay.size() && before <= d.lastTime; ++i) {
        if (i && d.replay[i].key) start = i;
        if (d.replay[i].time > before) before = d.replay[i].time;
    }
    for (size_t i = 0; i < start; ++i) d.replayBytes -= d.replay[i].data.size();
    d.replay.erase(d.replay.begin(), d.replay.begin() + start);
    if (d.replay.size() >= maxPackets || size > maxBytes - d.replayBytes) {
        std::fprintf(stderr, "ACL codec: hardware resume window exceeded until next key frame\n");
        clearReplay(d);
        return;
    }
    d.replay.push_back(RoutedDecoder::Packet{std::vector<uint8_t>(data, data + size), time, key});
    d.replayBytes += size;
}

bool fallback(RoutedDecoder &d, bool softwareOnly = false)
{
    if (!d.hardware || d.emitted) return false;
    if (d.host->close) d.host->close(d.host->user, d.decoder);
    d.decoder = nullptr;
    for (int i = d.index + 1; const megler_codec_host *host = hostFor(d.kind, i); ++i) {
        if (softwareOnly && isHardware(host)) continue;
        if (!host->supports || !host->supports(host->user, d.kind) || !host->open) continue;
        d.decoder = host->open(host->user, d.kind, &d.format);
        if (!d.decoder) continue;
        bool ok = true;
        for (const RoutedDecoder::Packet &packet : d.replay) {
            if (!host->push || !host->push(host->user, d.decoder, packet.data.data(),
                                           packet.data.size(), packet.time)) {
                ok = false;
                break;
            }
        }
        if (!ok) {
            if (host->close) host->close(host->user, d.decoder);
            d.decoder = nullptr;
            continue;
        }
        d.host = host;
        d.index = i;
        d.hardware = isHardware(host);
        if (!d.hardware) {
            clearReplay(d);
            std::fprintf(stderr, "ACL codec: video software fallback active\n");
        } else {
            std::fprintf(stderr, "ACL codec: droidmedia hardware fallback active\n");
        }
        return true;
    }
    return false;
}

/*
 * MPP lost after pictures were shown (it may stop after an uncertain GPU completion): rebuild the
 * decoder from the last key frame, drop what was already shown and keep the rest, so the app sees
 * neither an error nor a gap.
 */
bool resume(RoutedDecoder &d)
{
    if (!d.hardware || !d.emitted || !d.resumable || d.replay.empty() || d.host != &mppHost() ||
        !auroraMppCodecFailed(d.decoder)) return false;
    std::fprintf(stderr, "ACL codec: hardware decoder lost after output; resuming from key frame\n");
    if (d.host->close) d.host->close(d.host->user, d.decoder);
    d.decoder = nullptr;
    for (int i = d.index; const megler_codec_host *host = hostFor(d.kind, i); ++i) {
        if (!host->supports || !host->supports(host->user, d.kind) || !host->open || !host->push ||
            !host->pull_picture) continue;
        void *decoder = host->open(host->user, d.kind, &d.format);
        if (!decoder) continue;
        std::deque<RoutedDecoder::Pending> fresh;
        bool ok = true, through = false;
        for (const RoutedDecoder::Packet &packet : d.replay) {
            if (!host->push(host->user, decoder, packet.data.data(), packet.data.size(), packet.time)) {
                ok = false;
                break;
            }
            megler_codec_picture value{};
            while (void *picture = host->pull_picture(host->user, decoder, &value)) {
                if (!through && value.time_us <= d.lastTime) {
                    if (host->release_picture) host->release_picture(host->user, picture);
                    continue;
                }
                through = true;
                fresh.push_back(RoutedDecoder::Pending{RoutedPicture{host, picture}, value});
            }
        }
        if (!ok) {
            for (const RoutedDecoder::Pending &p : fresh)
                if (host->release_picture) host->release_picture(host->user, p.picture.picture);
            if (host->close) host->close(host->user, decoder);
            continue;
        }
        d.host = host;
        d.decoder = decoder;
        d.index = i;
        d.hardware = isHardware(host);
        for (RoutedDecoder::Pending &p : fresh) d.pending.push_back(p);
        if (!d.hardware) clearReplay(d);
        std::fprintf(stderr, "ACL codec: resumed after %zu packets\n", d.replay.size());
        return true;
    }
    return false;
}

/*
 * Nothing to rebuild the lost decoder from: a fresh one from the next key frame, a short jump
 * rather than a stopped video. Bounded, so a decoder failing on every packet still ends in an error.
 */
bool restart(RoutedDecoder &d)
{
    if (d.restarts >= 3) return false;
    ++d.restarts;
    if (d.decoder && d.host->close) d.host->close(d.host->user, d.decoder);
    d.decoder = nullptr;
    clearReplay(d);
    /* A host lost once may be tried again (MPP returns without the GPU path); lost again, it is skipped. */
    const int first = d.index + (d.losses++ ? 1 : 0);
    for (int i = first; const megler_codec_host *host = hostFor(d.kind, i); ++i) {
        if (!host->supports || !host->supports(host->user, d.kind) || !host->open || !host->push) continue;
        void *decoder = host->open(host->user, d.kind, &d.format);
        if (!decoder) continue;
        d.host = host;
        d.decoder = decoder;
        d.index = i;
        d.hardware = isHardware(host);
        d.awaitKey = true;
        d.skipped = 0;
        std::fprintf(stderr, "ACL codec: decoder restarted; waiting for a key frame\n");
        return true;
    }
    std::fprintf(stderr, "ACL codec: no decoder could restart\n");
    return false;
}

bool MEGLER_CB push(void *, void *decoder, const uint8_t *data, size_t size, int64_t time)
{
    RoutedDecoder *d = routed(decoder);
    if (!d || !d->decoder || !d->host->push || !data || !size) return false;
    if (d->awaitKey) {
        /* Not every stream marks key frames recognisably: give up waiting after a while. */
        if (!keyFrame(d->kind, data, size) && ++d->skipped < 300) return true;
        d->awaitKey = false;
    }
    const bool key = d->hardware && keyFrame(d->kind, data, size);
    if (d->hardware && !d->emitted) {
        if (d->replay.size() >= 64 || size > 8 * 1024 * 1024 - d->replayBytes) {
            std::fprintf(stderr, "ACL codec: hardware replay limit reached\n");
            if (!fallback(*d, true)) return false;
            return d->host->push(d->host->user, d->decoder, data, size, time);
        }
        if (d->replay.empty()) d->resumable = key;
        d->replay.push_back(RoutedDecoder::Packet{std::vector<uint8_t>(data, data + size), time, key});
        d->replayBytes += size;
    } else if (d->hardware) {
        keepForResume(*d, data, size, time, key);
    }
    if (d->host->push(d->host->user, d->decoder, data, size, time)) return true;
    if (d->hardware && !d->emitted) return fallback(*d);
    if (resume(*d)) return true;
    return restart(*d) && push(nullptr, decoder, data, size, time);
}

bool drainChecked(RoutedDecoder &d)
{
    if (!d.decoder) return false;
    bool ok;
    if (d.host == &mppHost())
        ok = auroraMppCodecDrainChecked(d.decoder);
    else if (d.host == &droidMediaHost() || d.host == &ffmpeg8Host())
        ok = auroraAudioCodec8DrainChecked(d.decoder);
#ifdef ACL_WITH_FFMPEG7_BACKEND
    else if (d.host == &ffmpeg7Host())
        ok = auroraAudioCodec7DrainChecked(d.decoder);
#endif
    else {
        if (d.host->drain) d.host->drain(d.host->user, d.decoder);
        ok = true;
    }
    if (ok) return true;
    if (d.hardware && !d.emitted) return fallback(d) && drainChecked(d);
    if (resume(d)) return drainChecked(d);
    (void)restart(d);
    return false;
}

void MEGLER_CB drain(void *, void *decoder)
{
    RoutedDecoder *d = routed(decoder);
    if (d) (void)drainChecked(*d);
}

void *MEGLER_CB pullPicture(void *, void *decoder, megler_codec_picture *picture)
{
    RoutedDecoder *d = routed(decoder);
    if (!d || !picture) return nullptr;
    RoutedPicture taken{d->host, nullptr};
    if (!d->pending.empty()) {
        taken = d->pending.front().picture;
        *picture = d->pending.front().value;
        d->pending.pop_front();
    } else {
        if (!d->decoder || !d->host->pull_picture) return nullptr;
        taken.picture = d->host->pull_picture(d->host->user, d->decoder, picture);
        if (!taken.picture && d->host == &mppHost() && auroraMppCodecFailed(d->decoder) && d->hardware) {
            if (!d->emitted ? fallback(*d) : resume(*d) || restart(*d))
                return pullPicture(nullptr, decoder, picture);
            return nullptr;
        }
        if (!taken.picture) return nullptr;
    }
    RoutedPicture *result = new (std::nothrow) RoutedPicture(taken);
    if (!result) {
        if (taken.host->release_picture) taken.host->release_picture(taken.host->user, taken.picture);
        return nullptr;
    }
    if (d->host == &mppHost() && !d->emitted)
        std::fprintf(stderr, "ACL codec: rockchip mpp first picture\n");
    if (d->hardware && !d->emitted)
        std::fprintf(stderr, "ACL codec: first hardware picture\n");
    d->emitted = true;
    d->restarts = 0;
    if (picture->time_us > d->lastTime) d->lastTime = picture->time_us;
    if (!d->hardware) clearReplay(*d);
    return result;
}

void MEGLER_CB releasePicture(void *, void *picture)
{
    std::unique_ptr<RoutedPicture> p(static_cast<RoutedPicture *>(picture));
    if (p && p->host->release_picture) p->host->release_picture(p->host->user, p->picture);
}

bool MEGLER_CB pullSound(void *, void *decoder, megler_codec_sound *sound)
{
    RoutedDecoder *d = routed(decoder);
    return d && d->decoder && d->host->pull_sound && d->host->pull_sound(d->host->user, d->decoder, sound);
}

void MEGLER_CB flush(void *, void *decoder)
{
    RoutedDecoder *d = routed(decoder);
    if (d && d->decoder && d->host->flush) d->host->flush(d->host->user, d->decoder);
    if (d) {
        releasePending(*d);
        d->emitted = false;
        d->lastTime = std::numeric_limits<int64_t>::min();
        clearReplay(*d);
        d->restarts = 0;
        /* A decoder lost for good is opened again for the new position. */
        if (!d->decoder) (void)restart(*d);
    }
}

void MEGLER_CB close(void *, void *decoder)
{
    std::unique_ptr<RoutedDecoder> d(routed(decoder));
    if (d) releasePending(*d);
    if (d && d->decoder && d->host->close) d->host->close(d->host->user, d->decoder);
}

bool MEGLER_CB readPicture(void *, void *picture, megler_codec_picture *out)
{
    RoutedPicture *p = static_cast<RoutedPicture *>(picture);
    return p && p->host->read_picture && p->host->read_picture(p->host->user, p->picture, out);
}

int MEGLER_CB showPicture(void *, void *picture, int texture)
{
    RoutedPicture *p = static_cast<RoutedPicture *>(picture);
    return p && p->host->show_picture ? p->host->show_picture(p->host->user, p->picture, texture) : 0;
}

}

megler_codec_host auroraMediaCodecCallbacks()
{
    megler_codec_host host = {};
    host.reorder = 0;
    host.supports = supports;
    host.open = open;
    host.push = push;
    host.drain = drain;
    host.pull_picture = pullPicture;
    host.release_picture = releasePicture;
    host.pull_sound = pullSound;
    host.flush = flush;
    host.close = close;
    host.read_picture = readPicture;
    host.show_picture = showPicture;
    return host;
}

bool MEGLER_CB auroraMediaCodecDrainChecked(void *, void *decoder)
{
    RoutedDecoder *d = routed(decoder);
    return d && drainChecked(*d);
}
