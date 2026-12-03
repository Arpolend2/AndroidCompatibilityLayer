#include "../codec_audio.h"
#include "../codec_mpp_abi.h"
#include "../codec_mpp_gpu.h"

#include <sys/ioctl.h>
#include <cstdarg>
#include <cstdio>
#include <dlfcn.h>
#include <initializer_list>
#include <cerrno>
#include <cstring>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

static int syncCalls;
static bool syncFail;
extern "C" int ioctl(int fd, unsigned long request, ...)
{
    va_list args;
    va_start(args, request);
    const uint64_t *flags = va_arg(args, const uint64_t *);
    va_end(args);
    if (fd != 123 || request != _IOW('b', 0, uint64_t) || !flags ||
        *flags != (syncCalls % 2 ? 5u : 1u)) return -1;
    ++syncCalls;
    if (syncFail) { errno = EIO; return -1; }
    return 0;
}

struct FakeGpuPicture : MppGpuPicture {
    explicit FakeGpuPicture(const MppGpuBuffer &input, int *destroyed, bool corrupt, bool fail = false)
        : buffer(input), destroyed(destroyed), corrupt(corrupt), fail(fail) {}
    ~FakeGpuPicture() override { ++*destroyed; }
    bool read(megler_codec_picture *out) override
    {
        if (fail && reads++) return false;
        const int rv = buffer.matrix == MEGLER_CODEC_BT709 ? 459 : 409;
        const int gu = buffer.matrix == MEGLER_CODEC_BT709 ? 55 : 100;
        const int gv = buffer.matrix == MEGLER_CODEC_BT709 ? 136 : 208;
        const int bu = buffer.matrix == MEGLER_CODEC_BT709 ? 541 : 516;
        for (int y = 0; y < buffer.height; ++y) {
            for (int x = 0; x < buffer.width; ++x) {
                const int l = 298 * (y * 8 + x - 16) + 128;
                const int u = 32 + (y / 2) * 8 + (x / 2) * 2 - 128;
                const int v = u + 1;
                const int components[] = {(l + bu * u) >> 8, (l - gu * u - gv * v) >> 8,
                                          (l + rv * v) >> 8};
                for (int c = 0; c < 3; ++c)
                    pixels[(y * buffer.width + x) * 4 + c] =
                        static_cast<uint8_t>(components[c] < 0 ? 0 : components[c] > 255 ? 255 : components[c]);
                pixels[(y * buffer.width + x) * 4 + 3] = 255;
            }
        }
        if (corrupt) pixels[0] = 255 - pixels[0];
        *out = {};
        out->format = MEGLER_CODEC_BGRA;
        out->width = buffer.width;
        out->height = buffer.height;
        out->stride = buffer.width * 4;
        out->time_us = buffer.timeUs;
        out->data = pixels;
        return true;
    }
    int show(int id) override { return id == 91 ? 1 : 0; }
    MppGpuBuffer buffer;
    int *destroyed;
    bool corrupt;
    bool fail;
    int reads = 0;
    uint8_t pixels[48] = {};
};

struct FakeGpuProvider : MppGpuProvider {
    bool reject = false;
    bool corrupt = false;
    bool unsafe = false;
    bool readFail = false;
    int captures = 0;
    int destroyed = 0;
    MppGpuBuffer last{};
    std::shared_ptr<MppGpuPicture> capture(const MppGpuBuffer &input, bool *unsafe) override
    {
        *unsafe = this->unsafe;
        ++captures;
        last = input;
        return (reject || *unsafe) ? std::shared_ptr<MppGpuPicture>()
                      : std::make_shared<FakeGpuPicture>(input, &destroyed, corrupt, readFail);
    }
};

int main()
{
    void *lib = dlopen("librockchip_mpp.so.1", RTLD_NOW | RTLD_LOCAL);
    CHECK(lib);
    auto setMode = reinterpret_cast<void (*)(int)>(dlsym(lib, "fake_mpp_mode"));
    auto freed = reinterpret_cast<int (*)()>(dlsym(lib, "fake_mpp_freed"));
    auto info = reinterpret_cast<int (*)()>(dlsym(lib, "fake_mpp_info_ready"));
    auto resets = reinterpret_cast<int (*)()>(dlsym(lib, "fake_mpp_resets"));
    auto coding = reinterpret_cast<int (*)()>(dlsym(lib, "fake_mpp_coding"));
    auto nonblockingGets = reinterpret_cast<int (*)()>(dlsym(lib, "fake_mpp_nonblocking_gets"));
    auto timedGets = reinterpret_cast<int (*)()>(dlsym(lib, "fake_mpp_timed_gets"));
    auto nonblockingControls = reinterpret_cast<int (*)()>(dlsym(lib, "fake_mpp_nonblocking_controls"));
    auto deliverDelayed = reinterpret_cast<int (*)()>(dlsym(lib, "fake_mpp_deliver_delayed"));
    const bool hasColorSpace = dlsym(lib, "mpp_frame_get_colorspace") != nullptr;
    const bool hasCapabilityCheck = dlsym(lib, "mpp_check_support_format") != nullptr;
    CHECK(setMode && freed && info && resets && coding && nonblockingGets && timedGets && nonblockingControls && deliverDelayed);
    megler_codec_host host = auroraMppCodecCallbacks();
    megler_codec_format format = {};
    const uint8_t input[] = {0, 0, 1, 0x65};
    CHECK(host.supports(host.user, MEGLER_CODEC_H264));
    CHECK(host.supports(host.user, MEGLER_CODEC_H265));
    CHECK(!host.supports(host.user, MEGLER_CODEC_AAC));
    setMode(11);
    CHECK(host.supports(host.user, MEGLER_CODEC_H264) == !hasCapabilityCheck);

    setMode(0);
    void *d = host.open(host.user, MEGLER_CODEC_H265, &format);
    CHECK(d && coding() == ACL_MPP_HEVC);
    CHECK(host.push(host.user, d, input, sizeof(input), 123456));
    CHECK(info() == 1 && freed() == 2 && syncCalls == 2);
    megler_codec_picture picture = {};
    void *p = host.pull_picture(host.user, d, &picture);
    CHECK(p && picture.format == MEGLER_CODEC_NV12 && picture.width == 4 && picture.height == 3);
    CHECK(picture.stride == 4 && picture.chroma_stride == 4 && picture.time_us == 123456);
    CHECK(picture.data[0] == 0 && picture.data[4] == 8 && picture.chroma[0] == 32 && picture.chroma[4] == 40);
    CHECK(picture.matrix == (hasColorSpace ? MEGLER_CODEC_BT709 : MEGLER_CODEC_BT601) && !picture.full_range);
    CHECK(!host.pull_picture(host.user, d, &picture) && nonblockingGets() == 1 && timedGets() == 3);
    CHECK(!host.pull_picture(host.user, d, &picture) && timedGets() == 4);
    CHECK(auroraMppCodecDrainChecked(d) && freed() == 3 && resets() == 1);
    host.flush(host.user, d);
    CHECK(resets() == 2);
    host.close(host.user, d);
    CHECK(picture.data[4] == 8 && picture.chroma[4] == 40);
    host.release_picture(host.user, p);

    const struct {
        int mode, width;
        uint8_t luma[12], chroma[8];
    } layouts[] = {
        {15, 4, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}, {16, 17, 18, 19, 20, 21, 22, 23}},
        {16, 4, {2, 3, 4, 5, 10, 11, 12, 13, 18, 19, 20, 21}, {34, 35, 36, 37, 42, 43, 44, 45}},
        {17, 3, {0, 1, 2, 8, 9, 10, 16, 17, 18}, {32, 33, 34, 35, 40, 41, 42, 43}},
        {18, 4, {8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19}, {28, 29, 30, 31, 32, 33, 34, 35}}
    };
    for (const auto &layout : layouts) {
        setMode(layout.mode);
        syncCalls = 0;
        d = host.open(host.user, MEGLER_CODEC_H264, &format);
        CHECK(d && host.push(host.user, d, input, sizeof(input), 42));
        p = host.pull_picture(host.user, d, &picture);
        CHECK(p && picture.width == layout.width && picture.height == 3 && picture.stride == layout.width &&
              picture.chroma_stride == 4 && std::memcmp(picture.data, layout.luma, layout.width * 3) == 0 &&
              std::memcmp(picture.chroma, layout.chroma, sizeof(layout.chroma)) == 0);
        host.close(host.user, d);
        CHECK(std::memcmp(picture.data, layout.luma, layout.width * 3) == 0 &&
              std::memcmp(picture.chroma, layout.chroma, sizeof(layout.chroma)) == 0);
        host.release_picture(host.user, p);
    }

    setMode(12);
    syncCalls = 0;
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && host.push(host.user, d, input, sizeof(input), 11));
    CHECK(deliverDelayed());
    p = host.pull_picture(host.user, d, &picture);
    CHECK(p && picture.time_us == 11 && nonblockingGets() == 2 && timedGets() == 2);
    host.release_picture(host.user, p);
    CHECK(!host.pull_picture(host.user, d, &picture) && timedGets() == 3);
    host.close(host.user, d);

    setMode(12);
    syncCalls = 0;
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && host.push(host.user, d, input, sizeof(input), 12));
    CHECK(!host.pull_picture(host.user, d, &picture) && nonblockingGets() == 1);
    CHECK(deliverDelayed());
    p = host.pull_picture(host.user, d, &picture);
    CHECK(p && picture.time_us == 12 && timedGets() == 4);
    host.release_picture(host.user, p);
    host.close(host.user, d);

    setMode(12);
    syncCalls = 0;
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && host.push(host.user, d, input, sizeof(input), 13));
    CHECK(auroraMppCodecDrainChecked(d));
    p = host.pull_picture(host.user, d, &picture);
    CHECK(p && picture.time_us == 13);
    host.release_picture(host.user, p);
    CHECK(!host.pull_picture(host.user, d, &picture));
    host.close(host.user, d);

    setMode(12);
    syncCalls = 0;
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && host.push(host.user, d, input, sizeof(input), 17));
    host.flush(host.user, d);
    CHECK(!deliverDelayed());
    CHECK(!host.pull_picture(host.user, d, &picture) && nonblockingGets() == 0 && timedGets() == 3);
    host.close(host.user, d);

    setMode(13);
    syncCalls = 0;
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && host.push(host.user, d, input, sizeof(input), 14));
    p = host.pull_picture(host.user, d, &picture);
    CHECK(p); host.release_picture(host.user, p);
    CHECK(!host.pull_picture(host.user, d, &picture) && !auroraMppCodecFailed(d) && nonblockingControls() == 1);
    CHECK(host.push(host.user, d, input, sizeof(input), 15));
    p = host.pull_picture(host.user, d, &picture);
    CHECK(p); host.release_picture(host.user, p);
    CHECK(!host.pull_picture(host.user, d, &picture) && nonblockingControls() == 1 && nonblockingGets() == 0);
    host.close(host.user, d);

    setMode(14);
    syncCalls = 0;
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && host.push(host.user, d, input, sizeof(input), 16));
    p = host.pull_picture(host.user, d, &picture);
    CHECK(p); host.release_picture(host.user, p);
    CHECK(!host.pull_picture(host.user, d, &picture) && auroraMppCodecFailed(d));
    host.close(host.user, d);

    setMode(0);
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && auroraMppCodecDrainChecked(d) && freed() == 1);
    host.close(host.user, d);

    for (int mode : {1, 2, 4, 6, 9}) {
        setMode(mode);
        syncCalls = 0;
        d = host.open(host.user, MEGLER_CODEC_H264, &format);
        CHECK(d && coding() == ACL_MPP_AVC);
        CHECK(!host.push(host.user, d, input, sizeof(input), 1));
        CHECK(auroraMppCodecFailed(d));
        if (mode != 1) CHECK(freed() >= 1);
        host.close(host.user, d);
    }
    setMode(3);
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && host.push(host.user, d, input, sizeof(input), 1));
    CHECK(!host.pull_picture(host.user, d, &picture) && freed() == 2);
    CHECK(!auroraMppCodecDrainChecked(d) && auroraMppCodecFailed(d));
    host.close(host.user, d);

    setMode(5);
    CHECK(!host.open(host.user, MEGLER_CODEC_H264, &format));
    setMode(7);
    syncCalls = 0;
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && host.push(host.user, d, input, sizeof(input), 2));
    p = host.pull_picture(host.user, d, &picture);
    CHECK(p && picture.time_us == 2);
    host.release_picture(host.user, p);
    host.close(host.user, d);
    setMode(8);
    syncCalls = 0;
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && host.push(host.user, d, input, sizeof(input), 2));
    CHECK(!auroraMppCodecDrainChecked(d) && auroraMppCodecFailed(d));
    host.close(host.user, d);
    {
        auto gpu = std::make_shared<FakeGpuProvider>();
        mppGpuRegister(gpu);
        mppGpuRegister(gpu);
        setMode(0);
        syncCalls = 0;
        d = host.open(host.user, MEGLER_CODEC_H264, &format);
        CHECK(d && host.push(host.user, d, input, sizeof(input), 321));
        CHECK(gpu->captures == 1 && syncCalls == 2 && freed() == 2);
        CHECK(gpu->last.fd == 123 && gpu->last.size == 48 &&
              gpu->last.width == 4 && gpu->last.height == 3 &&
              gpu->last.stride == 8 && gpu->last.storageHeight == 4 &&
              gpu->last.x == 0 && gpu->last.y == 0 && gpu->last.timeUs == 321);
        p = host.pull_picture(host.user, d, &picture);
        CHECK(p && picture.format == MEGLER_CODEC_GPU && !picture.data && !picture.chroma);
        CHECK(host.show_picture(host.user, p, 91) == 1 && host.show_picture(host.user, p, 92) == 0);
        host.flush(host.user, d);
        host.close(host.user, d);
        CHECK(gpu->destroyed == 0 && host.read_picture(host.user, p, &picture));
        CHECK(picture.format == MEGLER_CODEC_BGRA && picture.data && picture.time_us == 321);
        host.release_picture(host.user, p);
        CHECK(gpu->destroyed == 1);
        gpu->corrupt = true;
        setMode(0);
        syncCalls = 0;
        d = host.open(host.user, MEGLER_CODEC_H264, &format);
        CHECK(d && host.push(host.user, d, input, sizeof(input), 324));
        p = host.pull_picture(host.user, d, &picture);
        CHECK(p && picture.format == MEGLER_CODEC_NV12 && syncCalls == 4 && gpu->captures == 2);
        host.release_picture(host.user, p);
        CHECK(host.push(host.user, d, input, sizeof(input), 325) && gpu->captures == 2);
        p = host.pull_picture(host.user, d, &picture);
        CHECK(p && picture.format == MEGLER_CODEC_NV12 && syncCalls == 6);
        host.release_picture(host.user, p);
        host.close(host.user, d);
        gpu->corrupt = false;
        gpu->reject = true;
        setMode(0);
        syncCalls = 0;
        d = host.open(host.user, MEGLER_CODEC_H264, &format);
        CHECK(d && host.push(host.user, d, input, sizeof(input), 322));
        p = host.pull_picture(host.user, d, &picture);
        CHECK(p && picture.format == MEGLER_CODEC_NV12 && syncCalls == 2 && gpu->captures == 3);
        host.release_picture(host.user, p);
        host.close(host.user, d);
        auto other = std::make_shared<FakeGpuProvider>();
        mppGpuRegister(other);
        setMode(0);
        syncCalls = 0;
        d = host.open(host.user, MEGLER_CODEC_H264, &format);
        CHECK(d && host.push(host.user, d, input, sizeof(input), 323));
        p = host.pull_picture(host.user, d, &picture);
        CHECK(p && picture.format == MEGLER_CODEC_NV12 && syncCalls == 2);
        CHECK(gpu->captures == 3 && other->captures == 0);
        host.release_picture(host.user, p);
        host.close(host.user, d);
    }
    {
        auto gpu = std::make_shared<FakeGpuProvider>();
        gpu->readFail = true;
        mppGpuRegister(gpu);
        setMode(0);
        syncCalls = 0;
        d = host.open(host.user, MEGLER_CODEC_H264, &format);
        CHECK(d && host.push(host.user, d, input, sizeof(input), 401));
        p = host.pull_picture(host.user, d, &picture);
        CHECK(p && picture.format == MEGLER_CODEC_GPU && gpu->captures == 1);
        CHECK(!host.show_picture(host.user, p, 92) && !host.read_picture(host.user, p, &picture));
        host.release_picture(host.user, p);
        CHECK(host.push(host.user, d, input, sizeof(input), 402));
        p = host.pull_picture(host.user, d, &picture);
        CHECK(p && picture.format == MEGLER_CODEC_NV12 && picture.time_us == 402 && gpu->captures == 1);
        host.release_picture(host.user, p);
        host.close(host.user, d);
        std::lock_guard<std::mutex> lock(mppGpuRegistry().mutex);
        CHECK(mppGpuRegistry().disabled);
        mppGpuRegistry().disabled = false;
    }
    setMode(0);
    syncCalls = 0;
    syncFail = true;
    d = host.open(host.user, MEGLER_CODEC_H264, &format);
    CHECK(d && !host.push(host.user, d, input, sizeof(input), 1) && freed() == 2);
    host.close(host.user, d);
    syncFail = false;
    {
        auto gpu = std::make_shared<FakeGpuProvider>();
        gpu->unsafe = true;
        mppGpuRegister(gpu);
        setMode(0);
        syncCalls = 0;
        d = host.open(host.user, MEGLER_CODEC_H264, &format);
        CHECK(d && !host.push(host.user, d, input, sizeof(input), 1));
        CHECK(freed() == 1 && syncCalls == 0 && auroraMppCodecFailed(d));
        host.flush(host.user, d);
        CHECK(auroraMppCodecFailed(d));
        host.close(host.user, d);
        CHECK(freed() == 1);
        setMode(0);
        d = host.open(host.user, MEGLER_CODEC_H264, &format);
        CHECK(d && host.push(host.user, d, input, sizeof(input), 2));
        p = host.pull_picture(host.user, d, &picture);
        CHECK(p && picture.format == MEGLER_CODEC_NV12 && gpu->captures == 1);
        host.release_picture(host.user, p);
        host.close(host.user, d);
    }
    std::puts("MPP dynamic ABI and frame handling: OK");
    return 0;
}
