#include "java_graphics_bridge.h"
#include "graphics_bridge.h"

#include <bit>

namespace megler::arm64 {
namespace {

float fp32(Address bits) { return std::bit_cast<float>(static_cast<std::uint32_t>(bits)); }
int integer(Address bits) { return static_cast<std::int32_t>(bits); }
std::uint64_t floatBits(float value) { return std::bit_cast<std::uint32_t>(value); }

std::size_t pixelsBytes(int width, int height, int stride) {
    if (width <= 0 || width > 16384 || height <= 0 || height > 16384 || stride < width * 4)
        throw std::runtime_error("invalid Java graphic dimensions");
    return static_cast<std::size_t>(stride) * (height - 1) + width * 4;
}

} // namespace

Address JavaGraphicsBridge::remember(Handles& handles, void* pointer) {
    if (!pointer)
        return 0;
    const Address token = next_handle++;
    handles.emplace(token, pointer);
    return token;
}

void* JavaGraphicsBridge::lookup(const Handles& handles, Address token) {
    if (!token)
        return nullptr;
    const auto it = handles.find(token);
    if (it == handles.end())
        throw std::runtime_error("invalid Java graphic handle");
    return it->second;
}

const void* JavaGraphicsBridge::input(Address address, std::uint64_t size) const {
    const auto* bytes = memory.view(address, size);
    if (!bytes)
        throw std::runtime_error("unreadable Java graphic buffer");
    return bytes;
}

void* JavaGraphicsBridge::output(Address address, std::uint64_t size) {
    auto* bytes = memory.writable(address, size);
    if (!bytes)
        throw std::runtime_error("unwritable Java graphic buffer");
    return bytes;
}

megler_gfx_image JavaGraphicsBridge::image(Address address) const {
    auto data = memory.read<megler_gfx_image>(address);
    if (!data)
        throw std::runtime_error("unreadable Java bitmap");
    const Address pixels = reinterpret_cast<Address>(data->pixels);
    data->pixels = pixels ? input(pixels, pixelsBytes(data->width, data->height, data->stride)) : nullptr;
    return *data;
}

JavaGraphicsBridge::~JavaGraphicsBridge() {
    for (const auto& [token, canvas] : canvases)
        if (host.canvas_discard)
            host.canvas_discard(host.user, canvas);
    for (const auto& [token, shader] : shaders)
        if (host.shader_free)
            host.shader_free(host.user, shader);
}

JavaGraphicsBridge::JavaGraphicsBridge(GuestMemory& memory, GuestImports& imports, const megler_gfx_host& host,
                                       const GraphicsBridge* graphics, const std::function<bool()>& can_present)
    : memory(memory), host(host) {
    auto bind = [&](auto& slot, auto callback, const char* name, HostRegisterFunction fn, bool returns_float = false) {
        if (callback) {
            const auto address = imports.resolve(name);
            static_assert(sizeof(slot) == sizeof(address));
            std::memcpy(&slot, &address, sizeof(address));
            imports.bindRegisters(name, std::move(fn), returns_float);
        }
    };
#define GFX(name, ...) bind(guest.name, host.name, "@java_gfx_" #name, __VA_ARGS__)
    const auto paint = [this](Address at) {
        const auto p = this->memory.read<megler_gfx_paint>(at);
        if (!p)
            throw std::runtime_error("unreadable Java paint");
        return *p;
    };
    const auto text = [this](Address at, int count) -> const std::uint16_t* {
        if (count < 0)
            throw std::runtime_error("invalid Java text length");
        return count ? static_cast<const std::uint16_t*>(input(at, std::uint64_t(count) * sizeof(std::uint16_t))) : nullptr;
    };
    const auto floats = [this](Address at, int count) -> const float* {
        if (count < 0)
            throw std::runtime_error("invalid Java float array length");
        return at && count ? static_cast<const float*>(input(at, std::uint64_t(count) * sizeof(float))) : nullptr;
    };
    GFX(canvas_new, [this](const auto& a, const auto&) {
        const int width = integer(a[2]), height = integer(a[3]), stride = integer(a[4]);
        return remember(canvases, this->host.canvas_new(this->host.user,
            output(a[1], pixelsBytes(width, height, stride)), width, height, stride));
    });
    const auto canvas_call = [this, &bind](auto member, const char* name, bool releases = false) {
        const auto fn = this->host.*member;
        bind(guest.*member, fn, name, [this, fn, releases](const auto& a, const auto&) {
            fn(this->host.user, lookup(canvases, a[1]));
            if (releases) canvases.erase(a[1]);
            return 0;
        });
    };
    canvas_call(&megler_gfx_host::canvas_free, "@java_gfx_canvas_free", true);
    canvas_call(&megler_gfx_host::canvas_discard, "@java_gfx_canvas_discard", true);
    canvas_call(&megler_gfx_host::flush, "@java_gfx_flush");
    canvas_call(&megler_gfx_host::touched, "@java_gfx_touched");
    canvas_call(&megler_gfx_host::save, "@java_gfx_save");
    canvas_call(&megler_gfx_host::restore, "@java_gfx_restore");
    GFX(save_layer, [this, floats](const auto& a, const auto&) {
        this->host.save_layer(this->host.user, lookup(canvases, a[1]), floats(a[2], 4), integer(a[3]), integer(a[4]));
        return 0;
    });
    GFX(save_layer_blur, [this, floats](const auto& a, const auto& f) {
        this->host.save_layer_blur(this->host.user, lookup(canvases, a[1]), floats(a[2], 4), integer(a[3]),
                                   fp32(f[0]), fp32(f[1]), (a[4] & 0xff) != 0);
        return 0;
    });
    GFX(set_matrix, [this, floats](const auto& a, const auto&) {
        this->host.set_matrix(this->host.user, lookup(canvases, a[1]), floats(a[2], 9));
        return 0;
    });
    GFX(clip_rect, [this](const auto& a, const auto& f) {
        this->host.clip_rect(this->host.user, lookup(canvases, a[1]), fp32(f[0]), fp32(f[1]), fp32(f[2]), fp32(f[3]), integer(a[2]));
        return 0;
    });
    GFX(clip_path, [this, floats](const auto& a, const auto&) {
        this->host.clip_path(this->host.user, lookup(canvases, a[1]), floats(a[2], integer(a[3])),
                             integer(a[3]), integer(a[4]), integer(a[5]));
        return 0;
    });
    GFX(draw_color, [this](const auto& a, const auto&) {
        this->host.draw_color(this->host.user, lookup(canvases, a[1]), static_cast<std::uint32_t>(a[2]), integer(a[3]));
        return 0;
    });
    const auto shape = [this, &bind, paint](auto member, const char* name) {
        const auto fn = this->host.*member;
        bind(guest.*member, fn, name, [this, fn, paint](const auto& a, const auto& f) {
            const auto p = paint(a[2]);
            fn(this->host.user, lookup(canvases, a[1]), fp32(f[0]), fp32(f[1]), fp32(f[2]), fp32(f[3]), &p, lookup(shaders, a[3]));
            return 0;
        });
    };
    shape(&megler_gfx_host::draw_rect, "@java_gfx_draw_rect");
    shape(&megler_gfx_host::draw_oval, "@java_gfx_draw_oval");
    GFX(draw_round_rect, [this, paint](const auto& a, const auto& f) {
        const auto p = paint(a[2]);
        this->host.draw_round_rect(this->host.user, lookup(canvases, a[1]), fp32(f[0]), fp32(f[1]), fp32(f[2]), fp32(f[3]),
                                   fp32(f[4]), fp32(f[5]), &p, lookup(shaders, a[3]));
        return 0;
    });
    GFX(draw_path, [this, paint, floats](const auto& a, const auto&) {
        const auto p = paint(a[5]);
        this->host.draw_path(this->host.user, lookup(canvases, a[1]), floats(a[2], integer(a[3])),
                             integer(a[3]), integer(a[4]), &p, lookup(shaders, a[6]));
        return 0;
    });
    GFX(draw_bitmap, [this, paint, floats](const auto& a, const auto&) {
        const auto bitmap = image(a[2]);
        const auto p = paint(a[5]);
        this->host.draw_bitmap(this->host.user, lookup(canvases, a[1]), &bitmap, floats(a[3], 4), floats(a[4], 4), &p);
        return 0;
    });
    GFX(draw_text, [this, text, paint](const auto& a, const auto& f) {
        const auto p = paint(a[4]);
        this->host.draw_text(this->host.user, lookup(canvases, a[1]), text(a[2], integer(a[3])), integer(a[3]),
                             fp32(f[0]), fp32(f[1]), &p, lookup(faces, a[5]), lookup(shaders, a[6]));
        return 0;
    });
    GFX(text_measure, [this, text, paint](const auto& a, const auto&) {
        const auto p = paint(a[3]);
        return floatBits(this->host.text_measure(this->host.user, text(a[1], integer(a[2])), integer(a[2]), &p, lookup(faces, a[4])));
    }, true);
    GFX(text_metrics, [this, paint](const auto& a, const auto&) {
        const auto p = paint(a[1]);
        return floatBits(this->host.text_metrics(this->host.user, &p, lookup(faces, a[2]),
                                                static_cast<float*>(output(a[3], 5 * sizeof(float)))));
    }, true);
    GFX(text_bounds, [this, text, paint](const auto& a, const auto&) {
        const auto p = paint(a[3]);
        this->host.text_bounds(this->host.user, text(a[1], integer(a[2])), integer(a[2]), &p,
                               lookup(faces, a[4]), static_cast<float*>(output(a[5], 4 * sizeof(float))));
        return 0;
    });
    GFX(text_break, [this, text, paint](const auto& a, const auto& f) {
        const auto p = paint(a[3]);
        return static_cast<std::uint32_t>(this->host.text_break(this->host.user, text(a[1], integer(a[2])), integer(a[2]),
                                          fp32(f[0]), &p, lookup(faces, a[4]), (a[5] & 0xff) != 0));
    });
    GFX(text_widths, [this, text, paint](const auto& a, const auto&) {
        const int count = integer(a[2]);
        const auto p = paint(a[3]);
        const auto* units = text(a[1], count);
        this->host.text_widths(this->host.user, units, count, &p, lookup(faces, a[4]),
                               count ? static_cast<float*>(output(a[5], std::uint64_t(count) * sizeof(float))) : nullptr);
        return 0;
    });
    GFX(typeface_create, [this](const auto& a, const auto&) {
        std::string name;
        if (a[1]) {
            for (Address i = 0; i < 4096; ++i) {
                const auto ch = this->memory.read<char>(a[1] + i);
                if (!ch) throw std::runtime_error("unreadable Java font name");
                if (!*ch) break;
                name.push_back(*ch);
            }
        }
        return remember(faces, this->host.typeface_create(this->host.user, a[1] ? name.c_str() : nullptr,
                         integer(a[2]), integer(a[3]), (a[4] & 0xff) != 0));
    });
    GFX(typeface_derive, [this](const auto& a, const auto&) {
        return remember(faces, this->host.typeface_derive(this->host.user, lookup(faces, a[1]),
                         integer(a[2]), (a[3] & 0xff) != 0));
    });
    GFX(typeface_from_data, [this](const auto& a, const auto&) {
        return remember(faces, this->host.typeface_from_data(this->host.user, input(a[1], a[2]), a[2]));
    });
    const auto colors = [this](Address at, int count) -> const std::uint32_t* {
        if (count <= 0)
            throw std::runtime_error("invalid Java shader color count");
        return static_cast<const std::uint32_t*>(input(at, std::uint64_t(count) * sizeof(std::uint32_t)));
    };
    GFX(shader_linear, [this, colors, floats](const auto& a, const auto& f) {
        const int count = integer(a[3]);
        return remember(shaders, this->host.shader_linear(this->host.user, fp32(f[0]), fp32(f[1]), fp32(f[2]), fp32(f[3]),
                         colors(a[1], count), floats(a[2], count), count, integer(a[4])));
    });
    GFX(shader_radial, [this, colors, floats](const auto& a, const auto& f) {
        const int count = integer(a[3]);
        return remember(shaders, this->host.shader_radial(this->host.user, fp32(f[0]), fp32(f[1]), fp32(f[2]),
                         colors(a[1], count), floats(a[2], count), count, integer(a[4])));
    });
    GFX(shader_sweep, [this, colors, floats](const auto& a, const auto& f) {
        const int count = integer(a[3]);
        return remember(shaders, this->host.shader_sweep(this->host.user, fp32(f[0]), fp32(f[1]),
                         colors(a[1], count), floats(a[2], count), count));
    });
    GFX(shader_bitmap, [this](const auto& a, const auto&) {
        const auto bitmap = image(a[1]);
        return remember(shaders, this->host.shader_bitmap(this->host.user, &bitmap, integer(a[2])));
    });
    GFX(shader_matrix, [this, floats](const auto& a, const auto&) {
        this->host.shader_matrix(this->host.user, lookup(shaders, a[1]), floats(a[2], 9));
        return 0;
    });
    GFX(shader_free, [this](const auto& a, const auto&) {
        this->host.shader_free(this->host.user, lookup(shaders, a[1]));
        shaders.erase(a[1]);
        return 0;
    });
    GFX(image_size, [this](const auto& a, const auto&) {
        return this->host.image_size(this->host.user, input(a[1], a[2]), a[2],
            a[3] ? static_cast<int*>(output(a[3], sizeof(int))) : nullptr,
            a[4] ? static_cast<int*>(output(a[4], sizeof(int))) : nullptr);
    });
    GFX(image_decode, [this](const auto& a, const auto&) {
        const int width = integer(a[4]), height = integer(a[5]), stride = integer(a[6]);
        return this->host.image_decode(this->host.user, input(a[1], a[2]), a[2],
            output(a[3], pixelsBytes(width, height, stride)), width, height, stride);
    });
    GFX(present, [this, can_present](const auto& a, const auto&) {
        if (!can_present()) return false;
        return this->host.present(this->host.user, lookup(canvases, a[1]), integer(a[2]), integer(a[3]),
                                  integer(a[4]), integer(a[5]));
    });
    if (graphics && host.present && host.gl_frame && host.gl_place) {
        GFX(gl_frame, [this, graphics, can_present](const auto& a, const auto&) {
            if (!can_present()) return false;
            // The guest still needs to take ANGLE's keyed mutex back after this call.
            return this->host.gl_frame(this->host.user, integer(a[1]), graphics->sharedTexture(a[2]),
                                       integer(a[3]), integer(a[4]));
        });
        GFX(gl_place, [this, can_present](const auto& a, const auto&) {
            if (can_present())
                this->host.gl_place(this->host.user, integer(a[1]), integer(a[2]), integer(a[3]),
                                    integer(a[4]), integer(a[5]), integer(a[6]));
            return 0;
        });
        GFX(gl_content, [this, can_present](const auto& a, const auto&) {
            if (can_present())
                this->host.gl_content(this->host.user, integer(a[1]), integer(a[2]), integer(a[3]));
            return 0;
        });
    }
    GFX(draw_texture, [this](const auto& a, const auto& f) {
        this->host.draw_texture(this->host.user, lookup(canvases, a[1]), integer(a[2]),
                                fp32(f[0]), fp32(f[1]), fp32(f[2]), fp32(f[3]), integer(a[3]));
        return 0;
    });
    if (graphics && host.draw_texture)
        GFX(texture_frame, [this, graphics, can_present](const auto& a, const auto&) {
            return can_present() && this->host.texture_frame(this->host.user, integer(a[1]),
                graphics->sharedTexture(a[2]), integer(a[3]), integer(a[4]));
        });
    GFX(bitmap_gone, [this](const auto& a, const auto&) {
        this->host.bitmap_gone(this->host.user, static_cast<std::uint32_t>(a[1]));
        return 0;
    });
#undef GFX
}

} // namespace megler::arm64
