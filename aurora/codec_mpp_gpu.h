#ifndef ANDROID_COMPATIBILITY_LAYER_CODEC_MPP_GPU_H
#define ANDROID_COMPATIBILITY_LAYER_CODEC_MPP_GPU_H

#include "../core/include/megler.h"

#include <algorithm>
#include <memory>
#include <mutex>
#include <vector>

struct MppGpuBuffer {
    int fd;
    size_t size;
    int width, height, stride, storageHeight, x, y;
    int matrix;
    bool fullRange;
    int64_t timeUs;
};

class MppGpuPicture
{
public:
    virtual ~MppGpuPicture() = default;
    virtual bool read(megler_codec_picture *picture) = 0;
    virtual int show(int textureId) = 0;
};

class MppGpuProvider
{
public:
    virtual ~MppGpuProvider() = default;
    // On success, the picture no longer depends on the MPP buffer.
    virtual std::shared_ptr<MppGpuPicture> capture(const MppGpuBuffer &buffer, bool *unsafe) = 0;
};

struct MppGpuRegistry {
    std::mutex mutex;
    std::vector<std::weak_ptr<MppGpuProvider>> providers;
    bool disabled = false;
};

inline MppGpuRegistry &mppGpuRegistry()
{
    static MppGpuRegistry registry;
    return registry;
}

inline void mppGpuRegister(const std::shared_ptr<MppGpuProvider> &provider)
{
    if (!provider) return;
    MppGpuRegistry &registry = mppGpuRegistry();
    std::lock_guard<std::mutex> lock(registry.mutex);
    registry.providers.erase(std::remove_if(registry.providers.begin(), registry.providers.end(),
        [](const std::weak_ptr<MppGpuProvider> &p) { return p.expired(); }), registry.providers.end());
    for (const auto &p : registry.providers)
        if (p.lock() == provider) return;
    registry.providers.push_back(provider);
}

/* Returns whether this call disabled it. */
inline bool mppGpuDisable()
{
    std::lock_guard<std::mutex> lock(mppGpuRegistry().mutex);
    const bool was = !mppGpuRegistry().disabled;
    mppGpuRegistry().disabled = true;
    return was;
}

inline bool mppGpuDisabled()
{
    std::lock_guard<std::mutex> lock(mppGpuRegistry().mutex);
    return mppGpuRegistry().disabled;
}

inline std::shared_ptr<MppGpuPicture> mppGpuCapture(const MppGpuBuffer &buffer, bool *unsafe)
{
    *unsafe = false;
    std::shared_ptr<MppGpuProvider> selected;
    {
        MppGpuRegistry &registry = mppGpuRegistry();
        std::lock_guard<std::mutex> lock(registry.mutex);
        registry.providers.erase(std::remove_if(registry.providers.begin(), registry.providers.end(),
            [](const std::weak_ptr<MppGpuProvider> &p) { return p.expired(); }), registry.providers.end());
        if (registry.disabled || registry.providers.size() != 1) return {};
        selected = registry.providers.front().lock();
    }
    auto picture = selected ? selected->capture(buffer, unsafe) : std::shared_ptr<MppGpuPicture>();
    if (*unsafe) mppGpuDisable();
    return picture;
}

#endif
