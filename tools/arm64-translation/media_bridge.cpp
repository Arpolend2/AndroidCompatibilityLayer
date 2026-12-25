#include "media_bridge.h"
#include "core_bridge.h"

namespace megler::arm64 {
namespace {

int integer(Address bits) { return static_cast<std::int32_t>(bits); }

constexpr int max_dimension = 8192;
constexpr Address max_packet = 64 * 1024 * 1024;
constexpr Address max_audio_frames = 1024 * 1024;

bool dimensions(int width, int height) {
    return width > 0 && width <= max_dimension && height > 0 && height <= max_dimension;
}

template<class T> Address borrowAddress(T* pointer) {
    return reinterpret_cast<Address>(pointer);
}

template<class T> T* guestAddress(Address address) {
    return reinterpret_cast<T*>(address);
}

} // namespace

Address MediaBridge::borrow(const void* data, std::uint64_t bytes) {
    if (!data || !bytes) return 0;
    return memory.mapExternal({const_cast<std::byte*>(static_cast<const std::byte*>(data)),
                               static_cast<std::size_t>(bytes)}, PF_R);
}

void MediaBridge::unmapSound(Decoder& record) {
    if (record.samples) {
        memory.unmapExternal(record.samples);
        record.samples = 0;
    }
}

void MediaBridge::unmapPicture(Picture& record) {
    if (record.guest.data) memory.unmapExternal(borrowAddress(record.guest.data));
    if (record.guest.chroma) memory.unmapExternal(borrowAddress(record.guest.chroma));
    record.guest.data = record.guest.chroma = nullptr;
}

bool MediaBridge::putPicture(Picture& record, const megler_codec_picture& info, Address out) {
    if (!memory.writable(out, sizeof(info)) || !dimensions(info.width, info.height))
        return false;
    auto mapped = info;
    mapped.data = mapped.chroma = nullptr;
    if (info.format != MEGLER_CODEC_GPU) {
        const bool nv12 = info.format == MEGLER_CODEC_NV12;
        if (!nv12 && info.format != MEGLER_CODEC_BGRA && info.format != MEGLER_CODEC_RGBA)
            return false;

        const int row = info.width * (nv12 ? 1 : 4);
        const int chroma_row = (info.width + 1) & ~1;
        if (!info.data || info.stride < row || info.stride > max_dimension * 8 ||
            (nv12 && (!info.chroma || info.chroma_stride < chroma_row || info.chroma_stride > max_dimension * 8)))
            return false;
        mapped.data = guestAddress<const uint8_t>(borrow(info.data, Address(info.height - 1) * info.stride + row));
        if (!mapped.data)
            return false;
        if (nv12) {
            const int rows = (info.height + 1) / 2;
            try {
                mapped.chroma = guestAddress<const uint8_t>(
                    borrow(info.chroma, Address(rows - 1) * info.chroma_stride + chroma_row));
            } catch (...) {
                memory.unmapExternal(borrowAddress(mapped.data));
                throw;
            }
            if (!mapped.chroma) {
                memory.unmapExternal(borrowAddress(mapped.data));
                return false;
            }
        }
    }
    unmapPicture(record);
    record.guest = mapped;
    return memory.write(out, mapped);
}

MediaBridge::~MediaBridge() {
    for (auto& [id, picture] : pictures) {
        unmapPicture(picture);
        codec->release_picture(codec->user, picture.native);
    }
    for (auto& [id, decoder] : decoders) {
        unmapSound(decoder);
        codec->close(codec->user, decoder.native);
    }
    for (auto& [id, film] : films)
        media->close(media->user, film.native);
}

MediaBridge::MediaBridge(GuestMemory& memory, GuestImports& imports, const CoreBridge& core,
                         const megler_codec_host* codec, const megler_media_host* media,
                         const std::function<bool()>& allowed)
    : memory(memory), core(core), codec(codec), media(media) {
    const auto bind = [&](auto& slot, const char* name, HostFunction fn, Address failure = 0) {
        const auto thunk = imports.resolve(name);
        static_assert(sizeof(slot) == sizeof(thunk));
        std::memcpy(&slot, &thunk, sizeof(thunk));
        imports.bind(name, [allowed, fn = std::move(fn), failure](const auto& a) {
            return allowed() ? fn(a) : failure;
        });
    };
    if (codec && codec->open && codec->close && codec->push) {
        guest_codec.reorder = codec->reorder;
        if (codec->supports)
            bind(guest_codec.supports, "@codec_supports", [this](const auto& a) {
                return this->codec->supports(this->codec->user, integer(a[1]));
            });
        bind(guest_codec.open, "@codec_open", [this](const auto& a) -> Address {
            auto format = this->memory.read<megler_codec_format>(a[2]);
            if (!format || format->config_size > max_packet) return 0;
            if (format->config_size) {
                const auto* bytes = this->memory.view(borrowAddress(format->config), format->config_size);
                if (!bytes) return 0;
                format->config = reinterpret_cast<const uint8_t*>(bytes);
            } else {
                format->config = nullptr;
            }
            void* decoder = this->codec->open(this->codec->user, integer(a[1]), &*format);
            if (!decoder) return 0;
            const auto handle = next_handle++;
            try { decoders.emplace(handle, Decoder{decoder}); }
            catch (...) { this->codec->close(this->codec->user, decoder); throw; }
            return handle;
        });
        bind(guest_codec.push, "@codec_push", [this](const auto& a) {
            const auto it = decoders.find(a[1]);
            if (it == decoders.end() || a[3] > max_packet) return false;
            const auto* data = a[3] ? this->memory.view(a[2], a[3]) : nullptr;
            if (a[3] && !data) return false;
            unmapSound(it->second);
            return this->codec->push(this->codec->user, it->second.native, reinterpret_cast<const uint8_t*>(data),
                                     a[3], static_cast<std::int64_t>(a[4]));
        });
        const auto decoder_action = [this, &bind](auto& slot, auto callback, const char* name) {
            if (!callback) return;
            bind(slot, name, [this, callback](const auto& a) {
                if (const auto it = decoders.find(a[1]); it != decoders.end()) {
                    unmapSound(it->second);
                    callback(this->codec->user, it->second.native);
                }
                return 0;
            });
        };
        decoder_action(guest_codec.drain, codec->drain, "@codec_drain");
        decoder_action(guest_codec.flush, codec->flush, "@codec_flush");
        bind(guest_codec.close, "@codec_close", [this](const auto& a) {
            if (const auto it = decoders.find(a[1]); it != decoders.end()) {
                unmapSound(it->second);
                this->codec->close(this->codec->user, it->second.native);
                decoders.erase(it);
            }
            return 0;
        });
        if (codec->pull_picture && codec->release_picture) {
            bind(guest_codec.pull_picture, "@codec_pull_picture", [this](const auto& a) -> Address {
                const auto decoder = decoders.find(a[1]);
                if (decoder == decoders.end() || !this->memory.writable(a[2], sizeof(megler_codec_picture))) return 0;
                megler_codec_picture info{};
                unmapSound(decoder->second);
                void* picture = this->codec->pull_picture(this->codec->user, decoder->second.native, &info);
                if (!picture) return 0;
                Picture record{picture};
                try {
                    if (putPicture(record, info, a[2])) {
                        const auto id = next_handle++;
                        pictures.emplace(id, record);
                        return id;
                    }
                } catch (...) {
                    unmapPicture(record);
                    this->codec->release_picture(this->codec->user, picture);
                    throw;
                }
                unmapPicture(record);
                this->codec->release_picture(this->codec->user, picture);
                return 0;
            });
            bind(guest_codec.release_picture, "@codec_release_picture", [this](const auto& a) {
                if (const auto it = pictures.find(a[1]); it != pictures.end()) {
                    unmapPicture(it->second);
                    this->codec->release_picture(this->codec->user, it->second.native);
                    pictures.erase(it);
                }
                return 0;
            });
            if (codec->read_picture && codec->show_picture) {
                bind(guest_codec.read_picture, "@codec_read_picture", [this](const auto& a) {
                    const auto it = pictures.find(a[1]);
                    if (it == pictures.end() || !this->memory.writable(a[2], sizeof(megler_codec_picture))) return false;
                    if (it->second.guest.format != MEGLER_CODEC_GPU)
                        return this->memory.write(a[2], it->second.guest);
                    megler_codec_picture info{};
                    return this->codec->read_picture(this->codec->user, it->second.native, &info) &&
                           info.format != MEGLER_CODEC_GPU && putPicture(it->second, info, a[2]);
                });
                bind(guest_codec.show_picture, "@codec_show_picture", [this](const auto& a) {
                    const auto it = pictures.find(a[1]);
                    return it != pictures.end() ? this->codec->show_picture(this->codec->user, it->second.native, integer(a[2])) : 0;
                });
            }
        }
        if (codec->pull_sound)
            bind(guest_codec.pull_sound, "@codec_pull_sound", [this](const auto& a) {
                const auto it = decoders.find(a[1]);
                if (it == decoders.end() || !this->memory.writable(a[2], sizeof(megler_codec_sound))) return false;
                unmapSound(it->second);
                megler_codec_sound sound{};
                if (!this->codec->pull_sound(this->codec->user, it->second.native, &sound) ||
                    sound.frames <= 0 || Address(sound.frames) > max_audio_frames || sound.channels <= 0 || sound.channels > 2)
                    return false;
                it->second.samples = borrow(sound.samples, Address(sound.frames) * sound.channels * sizeof(std::int16_t));
                if (!it->second.samples) return false;
                sound.samples = guestAddress<const std::int16_t>(it->second.samples);
                return this->memory.write(a[2], sound);
            });
    }

    if (media && media->open && media->close) {
        bind(guest_media.open, "@media_open", [this](const auto& a) -> Address {
            if (!this->memory.writable(a[2], sizeof(megler_media_info))) return 0;
            std::u8string path;
            try { path = this->core.readOnlyHostPath(a[1]).u8string(); }
            catch (const std::runtime_error&) { return 0; }
            megler_media_info info{};
            void* film = this->media->open(this->media->user, reinterpret_cast<const char*>(path.c_str()), &info);
            if (!film) return 0;
            const auto handle = next_handle++;
            try { films.emplace(handle, Film{film, info}); }
            catch (...) { this->media->close(this->media->user, film); throw; }
            this->memory.write(a[2], info);
            return handle;
        });
        if (media->read_video)
            bind(guest_media.read_video, "@media_read_video", [this](const auto& a) {
                const auto it = films.find(a[1]);
                if (it == films.end() || !dimensions(it->second.format.width, it->second.format.height))
                    return -1;
                const auto& format = it->second.format;
                auto* out = this->memory.writable(a[2], Address(format.width) * format.height * 4);
                if (!out || (a[3] && !this->memory.writable(a[3], sizeof(std::int64_t)))) return -1;
                std::int64_t time = 0;
                const int status = this->media->read_video(this->media->user, it->second.native,
                                                          reinterpret_cast<uint8_t*>(out), &time);
                if (status > 0 && a[3]) this->memory.write(a[3], time);
                return status;
            }, static_cast<Address>(-1));
        if (media->read_audio)
            bind(guest_media.read_audio, "@media_read_audio", [this](const auto& a) {
                const auto it = films.find(a[1]);
                const auto frames = integer(a[3]);
                if (it == films.end() || frames <= 0 || Address(frames) > max_audio_frames ||
                    it->second.format.channels <= 0 || it->second.format.channels > 32)
                    return -1;
                auto* out = this->memory.writable(a[2], Address(frames) * it->second.format.channels * sizeof(std::int16_t));
                if (!out || a[2] % alignof(std::int16_t) ||
                    (a[4] && !this->memory.writable(a[4], sizeof(std::int64_t)))) return -1;
                std::int64_t time = 0;
                const int status = this->media->read_audio(this->media->user, it->second.native,
                    reinterpret_cast<std::int16_t*>(out), frames, &time);
                if (status > 0 && a[4]) this->memory.write(a[4], time);
                return status;
            }, static_cast<Address>(-1));
        if (media->seek)
            bind(guest_media.seek, "@media_seek", [this](const auto& a) {
                const auto it = films.find(a[1]);
                return it != films.end() && this->media->seek(this->media->user, it->second.native, static_cast<std::int64_t>(a[2]));
            });
        bind(guest_media.close, "@media_close", [this](const auto& a) {
            if (const auto it = films.find(a[1]); it != films.end()) {
                this->media->close(this->media->user, it->second.native);
                films.erase(it);
            }
            return 0;
        });
    }
}

} // namespace megler::arm64

