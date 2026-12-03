#include "../codec_audio.h"

#include <cstdio>
#include <dlfcn.h>
#include <sys/ioctl.h>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

extern "C" int ioctl(int fd, unsigned long, ...) { return fd == 123 ? 0 : -1; }

struct FakeDecoder { bool hardware; };
static int hardwareMarker;
static bool failDroid;
static int droidOpens, softwareOpens;
static std::vector<int64_t> droidPackets, softwarePackets;

static bool MEGLER_CB supports(void *, int kind) { return kind == MEGLER_CODEC_H264; }
static void *MEGLER_CB open(void *user, int, const megler_codec_format *)
{
    const bool hardware = user != nullptr;
    if (hardware) ++droidOpens;
    else ++softwareOpens;
    return new FakeDecoder{hardware};
}
static bool MEGLER_CB push(void *, void *handle, const uint8_t *, size_t, int64_t pts)
{
    const bool hardware = static_cast<FakeDecoder *>(handle)->hardware;
    if (hardware && failDroid) return false;
    (hardware ? droidPackets : softwarePackets).push_back(pts);
    return true;
}
static void MEGLER_CB close(void *, void *handle) { delete static_cast<FakeDecoder *>(handle); }
static megler_codec_host callbacks(void *user)
{
    megler_codec_host host = {};
    host.user = user;
    host.supports = supports;
    host.open = open;
    host.push = push;
    host.close = close;
    return host;
}
megler_codec_host auroraAudioCodec8Callbacks() { return callbacks(nullptr); }
megler_codec_host auroraDroidMediaCodecCallbacks() { return callbacks(&hardwareMarker); }
megler_codec_host auroraMp3CodecCallbacks() { return {}; }
bool auroraAudioCodec8DrainChecked(void *) { return true; }

int main()
{
    void *lib = dlopen("librockchip_mpp.so.1", RTLD_NOW | RTLD_LOCAL);
    CHECK(lib);
    auto setMode = reinterpret_cast<void (*)(int)>(dlsym(lib, "fake_mpp_mode"));
    CHECK(setMode);
    megler_codec_host host = auroraMediaCodecCallbacks();
    megler_codec_format format = {};
    const uint8_t bytes[] = {0, 0, 1, 0x65};

    setMode(1);
    void *d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && !droidOpens);
    CHECK(host.push(host.user, d, bytes, sizeof(bytes), 42));
    CHECK(droidOpens == 1 && !softwareOpens && droidPackets == std::vector<int64_t>{42});
    host.close(host.user, d);

    setMode(2);
    failDroid = true;
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && host.push(host.user, d, bytes, sizeof(bytes), 87));
    CHECK(softwareOpens == 1 && softwarePackets == std::vector<int64_t>{87});
    host.close(host.user, d);
    setMode(3);
    failDroid = false;
    droidPackets.clear();
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && host.push(host.user, d, bytes, sizeof(bytes), 99));
    CHECK(auroraMediaCodecDrainChecked(host.user, d));
    CHECK(droidPackets == std::vector<int64_t>{99});
    host.close(host.user, d);

    auto failPut = reinterpret_cast<void (*)(int)>(dlsym(lib, "fake_mpp_fail_put"));
    CHECK(failPut);
    const uint8_t later[] = {0, 0, 1, 0x41};
    setMode(0);
    droidOpens = softwareOpens = 0;
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    megler_codec_picture picture = {};
    std::vector<int64_t> shown;
    for (int64_t pts : {10, 20, 30}) {
        if (pts == 30) failPut(1);
        CHECK(d && host.push(host.user, d, pts == 10 ? bytes : later, sizeof(bytes), pts));
        while (void *p = host.pull_picture(host.user, d, &picture)) {
            shown.push_back(picture.time_us);
            host.release_picture(host.user, p);
        }
    }
    CHECK(shown == (std::vector<int64_t>{10, 20, 30}) && !droidOpens && !softwareOpens);
    CHECK(host.push(host.user, d, later, sizeof(later), 40));
    void *p = host.pull_picture(host.user, d, &picture);
    CHECK(p && picture.time_us == 40);
    host.release_picture(host.user, p);
    host.close(host.user, d);

    setMode(0);
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    shown.clear();
    for (int64_t pts : {10, 20, 30, 40, 50}) {
        if (pts == 30) failPut(1);
        CHECK(d && host.push(host.user, d, pts == 50 ? bytes : later, sizeof(bytes), pts));
        while (void *q = host.pull_picture(host.user, d, &picture)) {
            shown.push_back(picture.time_us);
            host.release_picture(host.user, q);
        }
    }
    CHECK(shown == (std::vector<int64_t>{10, 20, 50}) && !droidOpens && !softwareOpens);
    host.close(host.user, d);
    std::puts("MPP routed fallback: OK");
    return 0;
}
