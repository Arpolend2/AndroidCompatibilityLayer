#pragma once

#include "guest_imports.h"
#include "megler.h"

namespace megler::arm64 {

class CoreBridge;

class MediaBridge {
public:
    MediaBridge(GuestMemory& memory, GuestImports& imports, const CoreBridge& core,
                const megler_codec_host* codec, const megler_media_host* media, const std::function<bool()>& allowed);
    ~MediaBridge();

    megler_codec_host codecCallbacks() const { return guest_codec; }
    megler_media_host mediaCallbacks() const { return guest_media; }

private:
    struct Decoder { void* native; Address samples = 0; };
    struct Picture { void* native; megler_codec_picture guest{}; };
    struct Film { void* native; megler_media_info format; };

    GuestMemory& memory;
    const CoreBridge& core;
    const megler_codec_host* codec;
    const megler_media_host* media;
    megler_codec_host guest_codec{};
    megler_media_host guest_media{};
    Address next_handle = 1;
    std::unordered_map<Address, Decoder> decoders;
    std::unordered_map<Address, Picture> pictures;
    std::unordered_map<Address, Film> films;

    Address borrow(const void* data, std::uint64_t bytes);
    bool putPicture(Picture& record, const megler_codec_picture& info, Address out);
    void unmapPicture(Picture& record);
    void unmapSound(Decoder& record);
};

} // namespace megler::arm64

