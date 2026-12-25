#include "graphics_bridge.h"
#include "core_bridge.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d10_1.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>
#include <type_traits>

namespace megler::arm64 {
namespace {

constexpr Address egl = 1;
constexpr Address gles = 2;
constexpr Address first_object = 0x7e000000;
constexpr Address last_string = 0x100000;
constexpr int egl_success = 0x3000;
constexpr int egl_none = 0x3038;
constexpr int egl_device_ext = 0x322c;
constexpr int d3d11_device_angle = 0x33a1;
constexpr int dxgi_keyed_mutex_angle = 0x33a2;
constexpr unsigned d3d_texture_angle = 0x33a3;
constexpr int d3d_texture_share_handle_angle = 0x3200;
constexpr unsigned rgba = 0x1908;
constexpr unsigned bgra = 0x80e1;
constexpr unsigned unsigned_byte = 0x1401;
constexpr unsigned gl_pixel_pack_buffer = 0x88eb;
constexpr unsigned gl_pixel_unpack_buffer = 0x88ec;
constexpr unsigned gl_pack_alignment = 0x0d05;
constexpr unsigned gl_unpack_alignment = 0x0cf5;
constexpr unsigned gl_array_buffer_binding = 0x8894;
constexpr unsigned gl_element_array_buffer_binding = 0x8895;
constexpr unsigned gl_compute_work_group_size = 0x8267;
constexpr Address max_shader_source = 4 * 1024 * 1024;
constexpr Address max_log_size = 4 * 1024 * 1024;
constexpr Address max_buffer_upload = 256 * 1024 * 1024;

Address texelBytes(unsigned format, unsigned type) {
    if ((format == rgba && (type == 0x8033 || type == 0x8034)) ||
        (format == 0x1907 && type == 0x8363))
        return 2; // GL_UNSIGNED_SHORT_4_4_4_4, GL_UNSIGNED_SHORT_5_5_5_1 or GL_UNSIGNED_SHORT_5_6_5
    if ((format == rgba || format == 0x8d99) && type == 0x8368) return 4; // 2_10_10_10_REV
    if (format == 0x1907 && (type == 0x8c3b || type == 0x8c3e)) return 4; // 10F_11F_11F_REV, 5_9_9_9_REV
    if (format == 0x84f9) { // DEPTH_STENCIL
        if (type == 0x84fa) return 4; // UNSIGNED_INT_24_8
        if (type == 0x8dad) return 8; // FLOAT_32_UNSIGNED_INT_24_8_REV
        return 0;
    }
    unsigned channels;
    switch (format) {
    case 0x1902: case 0x1903: case 0x1906: case 0x1909: case 0x8d94: channels = 1; break;
    case 0x8227: case 0x8228: case 0x190a: channels = 2; break;
    case 0x1907: case 0x8d98: channels = 3; break;
    case rgba: case bgra: case 0x8d99: channels = 4; break;
    default: return 0;
    }
    switch (type) {
    case 0x1400: case unsigned_byte: return channels;
    case 0x1402: case 0x1403: case 0x140b: case 0x8d61: return channels * 2; // SHORT, UNSIGNED_SHORT, HALF_FLOAT (core and OES)
    case 0x1404: case 0x1405: case 0x1406: return channels * 4; // INT, UNSIGNED_INT, FLOAT
    default: return 0;
    }
}

int integer(Address value) {
    return static_cast<std::int32_t>(value);
}

Address resultInt(int value) {
    return static_cast<std::uint32_t>(value);
}

float asFloat(std::uint64_t bits) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(bits));
}

std::size_t stateValueCount(unsigned pname) {
    switch (pname) {
    case gl_pack_alignment: case gl_unpack_alignment:
    case 0x0d33: // GL_MAX_TEXTURE_SIZE
    case 0x8869: // GL_MAX_VERTEX_ATTRIBS
    case 0x8b4c: case 0x8b4d: case 0x8872: // texture units
    case 0x8dfb: case 0x8dfc: case 0x8dfd: // uniform and varying vectors
    case 0x8b8d: case 0x825a: // current program and program pipeline bindings
    case 0x821b: case 0x821c: case 0x821d: // major version, minor version, extension count
    case 0x8824: case 0x8cdf: case 0x8d57: // draw buffers, color attachments, samples
    case 0x8073: case 0x88ff: // 3D texture size and array layers
    case 0x8a28: case 0x8a2f: case 0x8a30: case 0x8a34: // uniform buffer binding, limit, size and alignment
    case 0x85b5: // vertex array binding
    case gl_array_buffer_binding: case gl_element_array_buffer_binding:
    case 0x0d02: case 0x0d03: case 0x0d04: // PACK_ROW_LENGTH and PACK_SKIP_*
    case 0x0cf2: case 0x0cf3: case 0x0cf4: case 0x806d: case 0x806e: // UNPACK row and image layout
    case 0x88ef: // GL_PIXEL_UNPACK_BUFFER_BINDING
    case 0x84e0: case 0x8069: case 0x8919: // active texture, 2D and sampler bindings
    case 0x8c8f: case 0x8e23: case 0x8e24: case 0x8e25: // transform feedback state
    case 0x0c02: case 0x8825: // GL_READ_BUFFER and GL_DRAW_BUFFER0
    case 0x8b9a: case 0x8b9b: // implementation read type and format
    case 0x8ca6: case 0x8caa: // framebuffer bindings
    case 0x88ed: // GL_PIXEL_PACK_BUFFER_BINDING
    case 0x8758: case 0x93a4: // pack row inversion extensions
    case 0x0b21: // GL_LINE_WIDTH
    case 0x80a9: case 0x80aa: case 0x80ab: // samples and sample coverage
    case 0x8d6b: case 0x8df9: case 0x87fe: case 0x86a2: // vertex element index and binary/texture format counts
    case 0x9111: // GL_MAX_SERVER_WAIT_TIMEOUT
    case 0x90d3: case 0x90dd: case 0x90de: case 0x90df: // shader storage buffers
    case 0x90ef: case 0x8f43: // indirect dispatch and draw buffers
    case 0x90eb: case 0x91bf: // compute work group invocations and shared memory size
    case 0x910e: case 0x910f: case 0x9110: case 0x8e59: // texture samples and sample mask words
    case 0x82d9: case 0x82da: case 0x82e5: // vertex attribute relative offset, binding count and stride limits
    case 0x0b71: case 0x0b72: case 0x0b73: case 0x0b74: // depth test, mask, clear value and function
    case 0x0b44: case 0x0b45: case 0x0b46: // culling and front-face mode
    case 0x0b90: case 0x0be2: case 0x0c11: case 0x0bd0: // stencil, blend, scissor, dither enables
    case 0x8037: case 0x8038: case 0x2a00: // polygon offset
    case 0x8ca7: // GL_RENDERBUFFER_BINDING
    case 0x0d52: case 0x0d53: case 0x0d54: case 0x0d55: case 0x0d56: case 0x0d57: // color, depth and stencil bits
        return 1;
    case 0x0b70: case 0x0d3a: case 0x846d: case 0x846e: // depth range, max viewport dimensions, point/line ranges
        return 2;
    case 0x0ba2: case 0x0c10: case 0x0c22: case 0x0c23: case 0x8005: // viewport, scissor, clear color, color mask, blend color
        return 4;
    default:
        return 0;
    }
}

} // namespace

GraphicsBridge::GraphicsBridge(GuestMemory& memory, GuestImports& imports, const CoreBridge& core, const Resolver& resolve,
                               bool emulate_pbuffers)
    : memory(memory), imports(imports), core(core), resolve(resolve), emulate_pbuffers(emulate_pbuffers) {
    bindEgl();
    bindGles();
    bindProgrammableGles();
    bindTextures();
    bindVertexArrays();
    bindBufferMapping();
    imports.bind("mg_dl_open", [this](const auto& a) -> Address {
        const auto name = this->core.readString(a[0]);
        if (name == libraryName(egl))
            return symbols.contains("eglGetDisplay") ? egl : 0;
        if (name == libraryName(gles))
            return symbols.contains("glGetString") ? gles : 0;
        throw std::runtime_error("graphics library unavailable: " + name);
    });
    if (emulate_pbuffers) {
        // The core uses this export only as a Mesa identity check.
        constexpr auto identity = "MesaGLInteropEGLQueryDeviceInfo";
        const auto thunk = imports.resolve(identity);
        imports.bind(identity, [](const auto&) -> Address { return 0; });
        symbols.emplace(identity, Symbol{egl, thunk});
    }
    imports.bind("mg_dl_sym", [this](const auto& a) -> Address {
        const auto found = symbols.find(this->core.readString(a[1]));
        return found != symbols.end() && found->second.library == a[0] ? found->second.thunk : 0;
    });
    imports.bind("mg_host_keyed_mutex", [this](const auto& a) {
        auto* mutex = static_cast<IDXGIKeyedMutex*>(object(Kind::KeyedMutex, a[0]));
        if (!mutex)
            return false;
        Microsoft::WRL::ComPtr<ID3D11Device> device;
        Microsoft::WRL::ComPtr<ID3D10Multithread> multithread;
        if (SUCCEEDED(mutex->GetDevice(IID_PPV_ARGS(device.GetAddressOf()))) && device)
            device.As(&multithread);
        if (multithread) {
            if (!multithread->GetMultithreadProtected())
                multithread->SetMultithreadProtected(TRUE);
            multithread->Enter();
        }
        const HRESULT result = (a[1] & 0xff) ? mutex->AcquireSync(0, static_cast<DWORD>(a[2])) : mutex->ReleaseSync(0);
        if (multithread) multithread->Leave();
        return result == S_OK;
    });
    // Direct3D devices are passed only to the native graphics host.
    imports.bind("mg_host_d3d11_options", [](const auto&) { return false; });
}

void GraphicsBridge::enableWindowTargets() {
    bind<unsigned (*)(void*, int, std::intptr_t*)>(egl, "eglQueryDisplayAttribEXT", [this](auto fn, const auto& a) {
        if (integer(a[1]) != egl_device_ext)
            return 0u;
        std::intptr_t device = 0;
        const auto ok = fn(object(Kind::Display, a[0]), egl_device_ext, &device);
        if (ok && !memory.write(a[2], token(Kind::EglDevice, reinterpret_cast<void*>(device))))
            throw std::runtime_error("invalid EGL device result");
        return ok;
    });
    bind<unsigned (*)(void*, int, std::intptr_t*)>(egl, "eglQueryDeviceAttribEXT", [this](auto fn, const auto& a) {
        if (integer(a[1]) != d3d11_device_angle)
            return 0u;
        std::intptr_t device = 0;
        const auto ok = fn(object(Kind::EglDevice, a[0]), d3d11_device_angle, &device);
        if (ok && !memory.write(a[2], token(Kind::D3dDevice, reinterpret_cast<void*>(device))))
            throw std::runtime_error("invalid D3D device result");
        return ok;
    });
    bind<void* (*)(void*, unsigned, void*, void*, const int*)>(egl, "eglCreatePbufferFromClientBuffer",
        [this](auto fn, const auto& a) {
            if (a[1] != d3d_texture_angle || !a[2] || a[2] != window_target) {
                egl_error = 0x300c; // EGL_BAD_PARAMETER
                return Address{0};
            }
            const auto attrs = attributes(a[4]);
            return token(Kind::Surface, fn(object(Kind::Display, a[0]), d3d_texture_angle,
                object(Kind::WindowTarget, a[2]), object(Kind::Config, a[3]), attrs.empty() ? nullptr : attrs.data()));
        });
    imports.bind("mg_host_d3d11_feature_level", [this](const auto& a) {
        auto* device = static_cast<ID3D11Device*>(d3dDevice(a[0]));
        return device ? static_cast<Address>(device->GetFeatureLevel()) : 0;
    });
    imports.bind("mg_host_d3d11_removed_reason", [this](const auto& a) {
        auto* device = static_cast<ID3D11Device*>(d3dDevice(a[0]));
        return device ? static_cast<std::uint32_t>(device->GetDeviceRemovedReason()) : 0u;
    });
}

void* GraphicsBridge::d3dDevice(Address handle) const {
    return object(Kind::D3dDevice, handle);
}

Address GraphicsBridge::setWindowTarget(void* texture) {
    if (window_target)
        objects[window_target - first_object].pointer = nullptr;
    window_target = token(Kind::WindowTarget, texture);
    return window_target;
}

const char* GraphicsBridge::libraryName(Address id) {
    return id == egl ? "libEGL.dll" : "libGLESv2.dll";
}

void* GraphicsBridge::nativeSymbol(Address library, const char* name) const {
    if (auto symbol = resolve(libraryName(library), name))
        return symbol;
    using GetProc = void (*(*)(const char*))();
    const auto get = reinterpret_cast<GetProc>(resolve(libraryName(egl), "eglGetProcAddress"));
    return get ? reinterpret_cast<void*>(get(name)) : nullptr;
}

void* GraphicsBridge::sharedTexture(Address handle) const {
    return object(Kind::SharedTexture, handle);
}

Address GraphicsBridge::token(Kind kind, void* pointer, Address owner) {
    if (!pointer)
        return 0;
    for (std::size_t index = 0; index < objects.size(); ++index)
        if (objects[index].kind == kind && objects[index].pointer == pointer && objects[index].owner == owner)
            return first_object + index;

    if (objects.size() >= 65536)
        throw std::runtime_error("too many EGL objects");
    objects.push_back({kind, pointer, false, 0, owner});
    return first_object + objects.size() - 1;
}

void* GraphicsBridge::object(Kind kind, Address handle) const {
    if (handle == 0)
        return nullptr;
    if (handle < first_object || handle - first_object >= objects.size() ||
        objects[handle - first_object].kind != kind || !objects[handle - first_object].pointer)
        throw std::runtime_error("invalid guest EGL object");
    return objects[handle - first_object].pointer;
}

Address GraphicsBridge::copyString(const char* string) {
    if (!string)
        return 0;
    const std::string_view text(string);
    const auto found = strings.find(std::string(text));
    if (found != strings.end())
        return found->second;

    const auto count = text.size() + 1;
    if (count > last_string - next_string)
        throw std::runtime_error("EGL/GLES strings exceed guest storage");
    const auto address = next_string;
    memory.map(address, count, PF_R, std::as_bytes(std::span(string, count)));
    next_string += count;
    strings.emplace(text, address);
    return address;
}

bool GraphicsBridge::hasExtensionSupport(std::string_view name) const {
    // Only gate families with explicit bridge entry points. Format and shader
    // extensions can use the commands already present in the base API.
    struct Requirement { std::string_view extension; const char* calls[7]; };
    static constexpr Requirement requirements[] = {
        {"EGL_KHR_fence_sync", {"eglCreateSyncKHR", "eglDestroySyncKHR", "eglClientWaitSyncKHR", "eglGetSyncAttribKHR"}},
        {"EGL_KHR_wait_sync", {"eglCreateSyncKHR", "eglWaitSyncKHR"}},
        {"EGL_KHR_image", {"eglCreateImageKHR", "eglDestroyImageKHR"}},
        {"EGL_KHR_image_base", {"eglCreateImageKHR", "eglDestroyImageKHR"}},
        {"EGL_KHR_gl_texture_2D_image", {"eglCreateImageKHR", "eglDestroyImageKHR"}},
        {"EGL_KHR_gl_texture_3D_image", {"eglCreateImageKHR", "eglDestroyImageKHR"}},
        {"EGL_KHR_gl_texture_cubemap_image", {"eglCreateImageKHR", "eglDestroyImageKHR"}},
        {"EGL_KHR_gl_renderbuffer_image", {"eglCreateImageKHR", "eglDestroyImageKHR"}},
        {"EGL_ANGLE_surface_d3d_texture_2d_share_handle", {"eglQuerySurfacePointerANGLE"}},
        {"GL_OES_EGL_image", {"glEGLImageTargetTexture2DOES", "glEGLImageTargetRenderbufferStorageOES"}},
        {"GL_OES_EGL_image_external", {"glEGLImageTargetTexture2DOES"}},
        {"GL_OES_EGL_image_external_essl3", {"glEGLImageTargetTexture2DOES"}},
        {"GL_OES_vertex_array_object", {"glGenVertexArraysOES", "glBindVertexArrayOES", "glDeleteVertexArraysOES", "glIsVertexArrayOES"}},
        {"GL_OES_get_program_binary", {"glGetProgramBinaryOES", "glProgramBinaryOES"}},
        {"GL_EXT_disjoint_timer_query", {"glGenQueriesEXT", "glBeginQueryEXT", "glEndQueryEXT", "glGetQueryObjectui64vEXT", "glQueryCounterEXT"}},
        {"GL_EXT_occlusion_query_boolean", {"glGenQueriesEXT", "glDeleteQueriesEXT", "glIsQueryEXT",
                                             "glBeginQueryEXT", "glEndQueryEXT", "glGetQueryivEXT", "glGetQueryObjectuivEXT"}},
        {"GL_EXT_map_buffer_range", {"glMapBufferRangeEXT", "glFlushMappedBufferRangeEXT"}},
        {"GL_EXT_draw_buffers", {"glDrawBuffersEXT"}},
        {"GL_KHR_robustness", {"glGetGraphicsResetStatusKHR"}},
        {"GL_EXT_robustness", {"glGetGraphicsResetStatusEXT"}},
        {"GL_ANGLE_instanced_arrays", {"glDrawArraysInstancedANGLE", "glDrawElementsInstancedANGLE", "glVertexAttribDivisorANGLE"}},
        {"GL_EXT_instanced_arrays", {"glDrawArraysInstancedEXT", "glDrawElementsInstancedEXT", "glVertexAttribDivisorEXT"}},
    };
    for (const auto& requirement : requirements)
        if (requirement.extension == name)
            return std::all_of(std::begin(requirement.calls), std::end(requirement.calls),
                               [this](const char* call) { return !call || symbols.contains(call); });
    return true;
}

Address GraphicsBridge::copyExtensions(const char* extensions) {
    if (!extensions)
        return 0;
    std::string filtered;
    std::string_view remaining(extensions);
    while (!remaining.empty()) {
        const auto separator = remaining.find(' ');
        const auto name = remaining.substr(0, separator);
        if (!name.empty() && hasExtensionSupport(name)) {
            if (!filtered.empty()) filtered.push_back(' ');
            filtered.append(name);
        }
        if (separator == std::string_view::npos) break;
        remaining.remove_prefix(separator + 1);
    }
    return copyString(filtered.c_str());
}

std::vector<const unsigned char*> GraphicsBridge::indexedExtensions() const {
    constexpr unsigned extension_count = 0x821d, extensions = 0x1f03;
    int native_count = 0;
    get_integer(extension_count, &native_count);
    if (native_count < 0 || native_count > 4096)
        throw std::runtime_error("invalid GLES extension count");
    std::vector<const unsigned char*> result;
    result.reserve(native_count);
    for (int index = 0; index < native_count; ++index) {
        const auto* name = get_indexed_string(extensions, index);
        if (name && hasExtensionSupport(reinterpret_cast<const char*>(name)))
            result.push_back(name);
    }
    return result;
}

std::vector<int> GraphicsBridge::attributes(Address pointer) const {
    if (!pointer)
        return {};

    std::vector<int> values;
    for (unsigned count = 0; count < 64; ++count) {
        const Address entry = pointer + values.size() * sizeof(int);
        const auto key = memory.read<int>(entry);
        if (!key)
            throw std::runtime_error("invalid EGL attribute list");
        values.push_back(*key);
        if (*key == egl_none)
            return values;

        const auto value = memory.read<int>(entry + sizeof(int));
        if (!value)
            throw std::runtime_error("invalid EGL attribute value");
        values.push_back(*value);
    }
    throw std::runtime_error("unterminated EGL attribute list");
}

void GraphicsBridge::putInt(Address pointer, int value) {
    if (pointer && !memory.write(pointer, value))
        throw std::runtime_error("invalid guest graphics result address");
}

void GraphicsBridge::bindEgl() {
    bind<void* (*)(void*)>(egl, "eglGetDisplay", [this](auto fn, const auto& a) {
        if (a[0])
            throw std::runtime_error("non-default native display");
        return token(Kind::Display, fn(nullptr));
    });
    bind<void* (*)(unsigned, void*, const int*)>(egl, "eglGetPlatformDisplayEXT", [this](auto fn, const auto& a) {
        if (a[1])
            throw std::runtime_error("non-default ANGLE native display");
        const auto attrs = attributes(a[2]);
        return token(Kind::Display, fn(static_cast<unsigned>(a[0]), nullptr, attrs.empty() ? nullptr : attrs.data()));
    });
    bind<unsigned (*)(void*, int*, int*)>(egl, "eglInitialize", [this](auto fn, const auto& a) {
        int major = 0, minor = 0;
        const auto ok = fn(object(Kind::Display, a[0]), a[1] ? &major : nullptr, a[2] ? &minor : nullptr);
        if (ok) {
            putInt(a[1], major);
            putInt(a[2], minor);
        }
        return ok;
    });
    bind<const char* (*)(void*, int)>(egl, "eglQueryString", [this](auto fn, const auto& a) {
        const auto* text = fn(object(Kind::Display, a[0]), integer(a[1]));
        return a[1] == 0x3055 ? copyExtensions(text) : copyString(text); // EGL_EXTENSIONS
    });
    bind<int (*)()>(egl, "eglGetError", [this](auto fn, const auto&) {
        if (egl_error) {
            const int error = egl_error;
            egl_error = 0;
            return resultInt(error);
        }
        return resultInt(fn());
    });
    bind<unsigned (*)(unsigned)>(egl, "eglBindAPI", [](auto fn, const auto& a) { return fn(static_cast<unsigned>(a[0])); });

    const auto configResult = [this](Address configs, int capacity, Address count, auto query) {
        if (capacity < 0 || capacity > 4096)
            throw std::runtime_error("invalid EGL configuration capacity");
        if (configs && capacity && !memory.writable(configs, static_cast<Address>(capacity) * sizeof(Address)))
            throw std::runtime_error("invalid guest EGL configuration array");
        std::vector<void*> handles(configs ? capacity : 0);
        int found = 0;
        const auto ok = query(configs ? handles.data() : nullptr, configs ? capacity : 0, &found);
        if (ok) {
            putInt(count, found);
            if (configs) {
                const int stored = std::min(found, capacity);
                for (int i = 0; i < stored; ++i)
                    if (!memory.write(configs + static_cast<Address>(i) * sizeof(Address), token(Kind::Config, handles[i])))
                        throw std::runtime_error("invalid guest EGL configuration address");
            }
        }
        return ok;
    };
    bind<unsigned (*)(void*, const int*, void**, int, int*)>(egl, "eglChooseConfig", [this, configResult](auto fn, const auto& a) {
        const auto attrs = attributes(a[1]);
        return configResult(a[2], integer(a[3]), a[4], [&](void** configs, int capacity, int* found) {
            return fn(object(Kind::Display, a[0]), attrs.empty() ? nullptr : attrs.data(), configs, capacity, found);
        });
    });
    bind<unsigned (*)(void*, void**, int, int*)>(egl, "eglGetConfigs", [this, configResult](auto fn, const auto& a) {
        return configResult(a[1], integer(a[2]), a[3], [&](void** configs, int capacity, int* found) {
            return fn(object(Kind::Display, a[0]), configs, capacity, found);
        });
    });
    bind<unsigned (*)(void*, void*, int, int*)>(egl, "eglGetConfigAttrib", [this](auto fn, const auto& a) {
        int value = 0;
        const auto ok = fn(object(Kind::Display, a[0]), object(Kind::Config, a[1]), integer(a[2]), &value);
        if (ok) putInt(a[3], value);
        return ok;
    });
    bind<void* (*)(void*, void*, void*, const int*)>(egl, "eglCreateContext", [this](auto fn, const auto& a) {
        const auto attrs = attributes(a[3]);
        const auto context = token(Kind::Context, fn(object(Kind::Display, a[0]), object(Kind::Config, a[1]),
                object(Kind::Context, a[2]), attrs.empty() ? nullptr : attrs.data()));
        if (context)
            objects[context - first_object].share_group = a[2] ? bufferShareGroup(a[2]) : context;
        return context;
    });
    bind<unsigned (*)(void*, void*, int, void**)>(egl, "eglQuerySurfacePointerANGLE", [this](auto fn, const auto& a) {
        const int attribute = integer(a[2]);
        if (attribute != d3d_texture_share_handle_angle && attribute != dxgi_keyed_mutex_angle)
            return 0u;
        void* pointer = nullptr;
        const auto ok = fn(object(Kind::Display, a[0]), object(Kind::Surface, a[1]), attribute, &pointer);
        if (ok) {
            const auto kind = attribute == d3d_texture_share_handle_angle ? Kind::SharedTexture : Kind::KeyedMutex;
            if (!memory.write(a[3], token(kind, pointer, a[1])))
                throw std::runtime_error("invalid EGL surface pointer result");
        }
        return ok;
    });
    bind<void* (*)(void*, void*, const int*)>(egl, "eglCreatePbufferSurface", [this](auto fn, const auto& a) {
        const auto attrs = attributes(a[2]);
        for (std::size_t i = 0; i + 1 < attrs.size(); i += 2)
            if ((attrs[i] == 0x3056 || attrs[i] == 0x3057) && (attrs[i + 1] < 0 || attrs[i + 1] > 8192))
                throw std::runtime_error("EGL pbuffer dimensions are outside bridge limits");
        const auto surface = fn(object(Kind::Display, a[0]), object(Kind::Config, a[1]),
                                attrs.empty() ? nullptr : attrs.data());
        if (surface || !emulate_pbuffers)
            return token(Kind::Surface, surface);
        // Older Mesa-UWP releases returned EGL_NO_SURFACE with EGL_SUCCESS.
        const auto get_error = reinterpret_cast<int (*)()>(nativeSymbol(egl, "eglGetError"));
        if (!get_error)
            return Address{0};
        const auto error = get_error();
        if (error != egl_success) {
            egl_error = error;
            return Address{0};
        }
        return makeOffscreen(a[0], a[1], attrs);
    });
    bind<unsigned (*)(void*, void*, void*, void*)>(egl, "eglMakeCurrent", [this](auto fn, const auto& a) {
        const auto native_context = object(Kind::Context, a[3]);
        const auto draw = offscreen.find(a[1]), read = offscreen.find(a[2]);
        const bool synthetic = draw != offscreen.end() || read != offscreen.end();
        if (synthetic) {
            if (!a[3] || draw == offscreen.end() || read == offscreen.end()) {
                egl_error = 0x3009; // EGL_BAD_MATCH
                return 0u;
            }
            for (const auto surface : {draw, read}) {
                const auto& info = surface->second;
                if (info.display != a[0] || info.destroyed) {
                    egl_error = 0x300d; // EGL_BAD_SURFACE
                    return 0u;
                }
                if (info.share_group && info.share_group != bufferShareGroup(a[3])) {
                    egl_error = 0x3002; // EGL_BAD_ACCESS: the attachments belong to another share group.
                    return 0u;
                }
            }
        }
        const auto ok = fn(object(Kind::Display, a[0]), synthetic ? nullptr : object(Kind::Surface, a[1]),
                           synthetic ? nullptr : object(Kind::Surface, a[2]), native_context);
        if (ok && current_context != a[3]) {
            if (current_context) {
                auto& previous = objects[current_context - first_object];
                if (previous.destroy_pending) {
                    previous.pointer = nullptr;
                    pixel_store.erase(current_context);
                    client_vertices.erase(current_context);
                    discardBufferMappings(current_context);
                    reapOffscreen(current_context, true);
                }
            }
            current_context = a[3];
        }
        if (ok && current_context && emulate_pbuffers) {
            if (synthetic && (!ensureOffscreen(draw->second, a[3]) || !ensureOffscreen(read->second, a[3]))) {
                egl_error = 0x3003; // EGL_BAD_ALLOC
                updateOffscreenBindings(a[3], {});
                return 0u;
            }
            updateOffscreenBindings(a[3], {a[1], a[2]});
            reapOffscreen(a[3]);
        }
        return ok;
    });
    bind<void* (*)(int)>(egl, "eglGetCurrentSurface", [this](auto fn, const auto& a) {
        if (const auto active = current_surfaces.find(current_context); active != current_surfaces.end()) {
            const auto surface = a[0] == 0x3059 ? active->second.draw : a[0] == 0x305a ? active->second.read : 0;
            if (offscreen.contains(surface))
                return surface;
        }
        return token(Kind::Surface, fn(integer(a[0])));
    });
    bind<void* (*)()>(egl, "eglGetCurrentContext", [this](auto fn, const auto&) {
        return token(Kind::Context, fn());
    });
    bind<void* (*)()>(egl, "eglGetCurrentDisplay", [this](auto fn, const auto&) {
        return token(Kind::Display, fn());
    });
    const auto query = [this](Kind kind, auto fn, const auto& a) {
        int value = 0;
        const auto ok = fn(object(Kind::Display, a[0]), object(kind, a[1]), integer(a[2]), &value);
        if (ok) putInt(a[3], value);
        return ok;
    };
    bind<unsigned (*)(void*, void*, int, int*)>(egl, "eglQuerySurface", [this, query](auto fn, const auto& a) {
        if (const auto found = offscreen.find(a[1]); found != offscreen.end()) {
            const auto& surface = found->second;
            if (surface.display != a[0] || surface.destroyed) {
                egl_error = 0x300d;
                return 0u;
            }
            int value;
            switch (integer(a[2])) {
            case 0x3057: value = surface.width; break;
            case 0x3056: value = surface.height; break;
            case 0x3086: value = 0x3084; break; // EGL_RENDER_BUFFER = EGL_BACK_BUFFER
            case 0x3093: value = 0x3094; break; // EGL_SWAP_BEHAVIOR = EGL_BUFFER_PRESERVED
            case 0x3080: case 0x3081: value = 0x305c; break; // texture format and target
            default: egl_error = 0x3004; return 0u;
            }
            putInt(a[3], value);
            return 1u;
        }
        return query(Kind::Surface, fn, a);
    });
    bind<unsigned (*)(void*, void*, int, int*)>(egl, "eglQueryContext", [query](auto fn, const auto& a) {
        return query(Kind::Context, fn, a);
    });
    const auto destroy = [this](Kind kind, auto fn, const auto& a) {
        const auto ok = fn(object(Kind::Display, a[0]), object(kind, a[1]));
        if (ok && a[1]) {
            auto& entry = objects[a[1] - first_object];
            if (kind == Kind::Context && a[1] == current_context) {
                // EGL releases a destroyed current context when it is unbound. Its pixel-store state is still live.
                entry.destroy_pending = true;
            } else {
                entry.pointer = nullptr;
                if (kind == Kind::Surface)
                    for (auto& child : objects)
                        if (child.owner == a[1]) child.pointer = nullptr;
                if (kind == Kind::Context) {
                    pixel_store.erase(a[1]);
                    client_vertices.erase(a[1]);
                    discardBufferMappings(a[1]);
                    reapOffscreen(a[1], true);
                }
            }
        }
        return ok;
    };
    bind<unsigned (*)(void*, void*)>(egl, "eglDestroyContext", [destroy](auto fn, const auto& a) {
        return destroy(Kind::Context, fn, a);
    });
    bind<unsigned (*)(void*, void*)>(egl, "eglDestroySurface", [this, destroy](auto fn, const auto& a) {
        if (const auto found = offscreen.find(a[1]); found != offscreen.end()) {
            if (found->second.display != a[0] || found->second.destroyed) {
                egl_error = 0x300d;
                return 0u;
            }
            if (!found->second.share_group)
                offscreen.erase(found);
            else {
                found->second.destroyed = true;
                reapOffscreen(current_context);
            }
            return 1u;
        }
        return destroy(Kind::Surface, fn, a);
    });
    bind<void* (*)(void*, unsigned, const int*)>(egl, "eglCreateSyncKHR", [this](auto fn, const auto& a) {
        if (a[1] != 0x30f9) { // EGL_SYNC_FENCE_KHR; native fence descriptors belong to the guest.
            egl_error = 0x3004; // EGL_BAD_ATTRIBUTE
            return Address{0};
        }
        const auto attrs = attributes(a[2]);
        return token(Kind::EglSync, fn(object(Kind::Display, a[0]), static_cast<unsigned>(a[1]),
                                     attrs.empty() ? nullptr : attrs.data()));
    });
    bind<unsigned (*)(void*, void*)>(egl, "eglDestroySyncKHR", [destroy](auto fn, const auto& a) {
        return destroy(Kind::EglSync, fn, a);
    });
    bind<int (*)(void*, void*, int, std::uint64_t)>(egl, "eglClientWaitSyncKHR", [this](auto fn, const auto& a) {
        return resultInt(fn(object(Kind::Display, a[0]), object(Kind::EglSync, a[1]), integer(a[2]), a[3]));
    });
    bind<int (*)(void*, void*, int)>(egl, "eglWaitSyncKHR", [this](auto fn, const auto& a) {
        return resultInt(fn(object(Kind::Display, a[0]), object(Kind::EglSync, a[1]), integer(a[2])));
    });
    bind<unsigned (*)(void*, void*, int, int*)>(egl, "eglGetSyncAttribKHR", [query](auto fn, const auto& a) {
        return query(Kind::EglSync, fn, a);
    });
    bind<void* (*)(void*, void*, unsigned, void*, const int*)>(egl, "eglCreateImageKHR", [this](auto fn, const auto& a) {
        const auto target = static_cast<unsigned>(a[2]);
        if (target < 0x30b1 || target > 0x30b9 || a[3] > UINT32_MAX) {
            egl_error = 0x300c; // EGL_BAD_PARAMETER; native buffer pointers require a separate bridge.
            return Address{0};
        }
        const auto attrs = attributes(a[4]);
        return token(Kind::Image, fn(object(Kind::Display, a[0]), object(Kind::Context, a[1]), target,
                                    reinterpret_cast<void*>(a[3]), attrs.empty() ? nullptr : attrs.data()));
    });
    bind<unsigned (*)(void*, void*)>(egl, "eglDestroyImageKHR", [destroy](auto fn, const auto& a) {
        return destroy(Kind::Image, fn, a);
    });
    bind<unsigned (*)(void*, void*)>(egl, "eglSwapBuffers", [this](auto fn, const auto& a) {
        if (const auto found = offscreen.find(a[1]); found != offscreen.end()) {
            const auto active = current_surfaces.find(current_context);
            if (found->second.display != a[0] || active == current_surfaces.end() || active->second.draw != a[1]) {
                egl_error = 0x300d;
                return 0u;
            }
            reinterpret_cast<void (*)()>(nativeSymbol(gles, "glFlush"))();
            return 1u;
        }
        return fn(object(Kind::Display, a[0]), object(Kind::Surface, a[1]));
    });
}

Address GraphicsBridge::makeOffscreen(Address display, Address config, std::span<const int> attrs) {
    OffscreenSurface surface;
    surface.display = display;
    for (std::size_t i = 0; i + 1 < attrs.size(); i += 2) {
        switch (attrs[i]) {
        case 0x3057: surface.width = std::max(attrs[i + 1], 1); break; // EGL_WIDTH
        case 0x3056: surface.height = std::max(attrs[i + 1], 1); break; // EGL_HEIGHT
        case 0x3058: break; // EGL_LARGEST_PBUFFER
        case 0x3080: case 0x3081:
            if (attrs[i + 1] == 0x305c) break; // no EGL texture binding
            egl_error = 0x3009;
            return 0;
        default: egl_error = 0x3004; return 0;
        }
    }
    const auto get = reinterpret_cast<unsigned (*)(void*, void*, int, int*)>(nativeSymbol(egl, "eglGetConfigAttrib"));
    int samples = 0;
    const auto d = object(Kind::Display, display), c = object(Kind::Config, config);
    if (!get || !get(d, c, 0x3025, &surface.depth) || !get(d, c, 0x3026, &surface.stencil) ||
        !get(d, c, 0x3031, &samples))
        return 0;
    if (samples > 1) {
        egl_error = 0x3009; // Rendering into a multisample buffer requires a separate resolve.
        return 0;
    }
    if (objects.size() >= 65536)
        throw std::runtime_error("too many EGL objects");
    const auto handle = first_object + objects.size();
    objects.push_back({Kind::Surface, nullptr});
    offscreen.emplace(handle, surface);
    return handle;
}

bool GraphicsBridge::ensureOffscreen(OffscreenSurface& surface, Address context) {
    if (surface.framebuffers.contains(context))
        return true;
    const auto group = bufferShareGroup(context);
    if (surface.share_group && surface.share_group != group)
        return false;
    using Bind = void (*)(unsigned, unsigned);
    using Generate = void (*)(int, unsigned*);
    using Delete = void (*)(int, const unsigned*);
    const auto bind_fb = reinterpret_cast<Bind>(nativeSymbol(gles, "glBindFramebuffer"));
    const auto bind_rb = reinterpret_cast<Bind>(nativeSymbol(gles, "glBindRenderbuffer"));
    const auto gen_fb = reinterpret_cast<Generate>(nativeSymbol(gles, "glGenFramebuffers"));
    const auto gen_rb = reinterpret_cast<Generate>(nativeSymbol(gles, "glGenRenderbuffers"));
    const auto delete_fb = reinterpret_cast<Delete>(nativeSymbol(gles, "glDeleteFramebuffers"));
    const auto delete_rb = reinterpret_cast<Delete>(nativeSymbol(gles, "glDeleteRenderbuffers"));
    const auto check = reinterpret_cast<unsigned (*)(unsigned)>(nativeSymbol(gles, "glCheckFramebufferStatus"));
    const auto storage = reinterpret_cast<void (*)(unsigned, unsigned, int, int)>(nativeSymbol(gles, "glRenderbufferStorage"));
    const auto attach = reinterpret_cast<void (*)(unsigned, unsigned, unsigned, unsigned)>(nativeSymbol(gles, "glFramebufferRenderbuffer"));
    if (!get_integer || !bind_fb || !bind_rb || !gen_fb || !gen_rb || !delete_fb || !delete_rb ||
        !check || !storage || !attach)
        return false;

    int draw = 0, read = 0, renderbuffer = 0, limit = 0;
    get_integer(0x84e8, &limit); // GL_MAX_RENDERBUFFER_SIZE
    if (surface.width > limit || surface.height > limit)
        return false;
    get_integer(0x8ca6, &draw);
    get_integer(0x8caa, &read);
    get_integer(0x8ca7, &renderbuffer);
    constexpr unsigned fb = 0x8d40, rb = 0x8d41;
    const bool fresh = !surface.share_group;
    unsigned framebuffer = 0;
    gen_fb(1, &framebuffer);
    if (!framebuffer)
        return false;
    bind_fb(fb, framebuffer);
    if (fresh) {
        gen_rb(1, &surface.color);
        bind_rb(rb, surface.color);
        storage(rb, 0x8058, surface.width, surface.height); // GL_RGBA8
        if (surface.depth || surface.stencil) {
            gen_rb(1, &surface.depth_stencil);
            bind_rb(rb, surface.depth_stencil);
            const auto format = surface.depth && surface.stencil ? 0x88f0u :
                                surface.depth >= 24 ? 0x81a6u : surface.depth ? 0x81a5u : 0x8d48u;
            storage(rb, format, surface.width, surface.height);
        }
    }
    attach(fb, 0x8ce0, rb, surface.color);
    if (surface.depth) attach(fb, 0x8d00, rb, surface.depth_stencil);
    if (surface.stencil) attach(fb, 0x8d20, rb, surface.depth_stencil);

    const bool ready = surface.color && check(fb) == 0x8cd5;
    bind_fb(0x8ca9, static_cast<unsigned>(draw));
    bind_fb(0x8ca8, static_cast<unsigned>(read));
    bind_rb(rb, static_cast<unsigned>(renderbuffer));
    if (!ready) {
        delete_fb(1, &framebuffer);
        if (fresh) {
            delete_rb(1, &surface.color);
            delete_rb(1, &surface.depth_stencil);
            surface.color = surface.depth_stencil = 0;
        }
        return false;
    }
    surface.share_group = group;
    surface.framebuffers.emplace(context, framebuffer);
    return true;
}

unsigned GraphicsBridge::offscreenFramebuffer(Address surface, Address context) const {
    const auto found = offscreen.find(surface);
    if (found == offscreen.end())
        return 0;
    const auto fb = found->second.framebuffers.find(context);
    return fb == found->second.framebuffers.end() ? 0 : fb->second;
}

bool GraphicsBridge::offscreenBound(unsigned target) const {
    if (offscreen.empty())
        return false;
    const auto active = current_surfaces.find(current_context);
    if (active == current_surfaces.end())
        return false;
    const bool read = target == 0x8ca8;
    const auto expected = offscreenFramebuffer(read ? active->second.read : active->second.draw, current_context);
    if (!expected)
        return false;
    int actual = 0;
    get_integer(read ? 0x8caa : 0x8ca6, &actual);
    return static_cast<unsigned>(actual) == expected;
}

void GraphicsBridge::updateOffscreenBindings(Address context, CurrentSurfaces surfaces) {
    const auto [active, first] = current_surfaces.try_emplace(context);
    const auto bind = reinterpret_cast<void (*)(unsigned, unsigned)>(nativeSymbol(gles, "glBindFramebuffer"));
    if (bind && get_integer) {
        const auto update = [&](Address previous, Address next, unsigned target, unsigned binding) {
            const auto old_fb = offscreenFramebuffer(previous, context), new_fb = offscreenFramebuffer(next, context);
            if (old_fb == new_fb)
                return;
            int actual = 0;
            get_integer(binding, &actual);
            if (static_cast<unsigned>(actual) == old_fb)
                bind(target, new_fb);
        };
        update(active->second.draw, surfaces.draw, 0x8ca9, 0x8ca6);
        update(active->second.read, surfaces.read, 0x8ca8, 0x8caa);
        if (first) {
            if (const auto draw = offscreen.find(surfaces.draw); draw != offscreen.end()) {
                using Rect = void (*)(int, int, int, int);
                reinterpret_cast<Rect>(nativeSymbol(gles, "glViewport"))(0, 0, draw->second.width, draw->second.height);
                reinterpret_cast<Rect>(nativeSymbol(gles, "glScissor"))(0, 0, draw->second.width, draw->second.height);
            }
        }
    }
    active->second = surfaces;
}

void GraphicsBridge::reapOffscreen(Address context, bool context_destroyed) {
    if (!emulate_pbuffers || !context)
        return;
    const auto group = bufferShareGroup(context);
    const auto active = current_surfaces.find(context);
    const auto bound = active == current_surfaces.end() ? CurrentSurfaces{} : active->second;
    const bool group_gone = context_destroyed && std::none_of(objects.begin(), objects.end(), [group](const auto& entry) {
        return entry.kind == Kind::Context && entry.pointer && entry.share_group == group;
    });
    using Delete = void (*)(int, const unsigned*);
    const auto delete_fb = reinterpret_cast<Delete>(nativeSymbol(gles, "glDeleteFramebuffers"));
    const auto delete_rb = reinterpret_cast<Delete>(nativeSymbol(gles, "glDeleteRenderbuffers"));
    for (auto it = offscreen.begin(); it != offscreen.end();) {
        auto& surface = it->second;
        if (surface.share_group != group) {
            ++it;
            continue;
        }

        auto fb = surface.framebuffers.find(context);
        if (context_destroyed) {
            if (fb != surface.framebuffers.end())
                surface.framebuffers.erase(fb);
            if (group_gone) {
                surface.share_group = 0;
                surface.color = surface.depth_stencil = 0;
            }
        } else if (surface.destroyed && it->first != bound.draw && it->first != bound.read) {
            if (fb != surface.framebuffers.end()) {
                delete_fb(1, &fb->second);
                surface.framebuffers.erase(fb);
            }
            if (surface.framebuffers.empty() && surface.color) {
                delete_rb(1, &surface.color);
                delete_rb(1, &surface.depth_stencil);
                surface.color = surface.depth_stencil = 0;
            }
        }

        if (surface.destroyed && !surface.color && surface.framebuffers.empty())
            it = offscreen.erase(it);
        else
            ++it;
    }
    if (context_destroyed)
        current_surfaces.erase(context);
}

void GraphicsBridge::bindGuestFramebuffer(unsigned target, unsigned name) {
    const auto bind = reinterpret_cast<void (*)(unsigned, unsigned)>(nativeSymbol(gles, "glBindFramebuffer"));
    const auto active = current_surfaces.find(current_context);
    if (name || active == current_surfaces.end() || (target != 0x8d40 && target != 0x8ca9 && target != 0x8ca8)) {
        bind(target, name);
        return;
    }
    const auto draw = offscreenFramebuffer(active->second.draw, current_context);
    const auto read = offscreenFramebuffer(active->second.read, current_context);
    if (target == 0x8d40 && draw != read) {
        bind(0x8ca9, draw);
        bind(0x8ca8, read);
    } else {
        bind(target, target == 0x8ca8 ? read : draw);
    }
}

void GraphicsBridge::bindGles() {
    bind<const unsigned char* (*)(unsigned)>(gles, "glGetString", [this](auto fn, const auto& a) {
        const auto* text = reinterpret_cast<const char*>(fn(static_cast<unsigned>(a[0])));
        return a[0] == 0x1f03 ? copyExtensions(text) : copyString(text); // GL_EXTENSIONS
    });
    get_integer = reinterpret_cast<GetInteger>(nativeSymbol(gles, "glGetIntegerv"));
    get_indexed_string = reinterpret_cast<GetIndexedString>(nativeSymbol(gles, "glGetStringi"));
    bind<GetIndexedString>(gles, "glGetStringi", [this](auto fn, const auto& a) {
        const auto name = static_cast<unsigned>(a[0]);
        auto index = static_cast<unsigned>(a[1]);
        if (name == 0x1f03 && get_integer) {
            const auto filtered = indexedExtensions();
            if (index < filtered.size())
                return copyString(reinterpret_cast<const char*>(filtered[index]));
            index = UINT32_MAX; // Let ANGLE set GL_INVALID_VALUE even when only the filtered list is shorter.
        }
        return copyString(reinterpret_cast<const char*>(fn(name, index)));
    });
    const auto state = [this]<class T>(const char* name, T*) {
        bind<void (*)(unsigned, T*)>(gles, name, [this](auto fn, const auto& a) {
            const auto pname = static_cast<unsigned>(a[0]);
            auto count = stateValueCount(pname);
            unsigned count_pname = 0;
            switch (pname) {
            case 0x87ff: count_pname = 0x87fe; break; // GL_PROGRAM_BINARY_FORMATS
            case 0x8df8: count_pname = 0x8df9; break; // GL_SHADER_BINARY_FORMATS
            case 0x86a3: count_pname = 0x86a2; break; // GL_COMPRESSED_TEXTURE_FORMATS
            }
            if (count_pname && get_integer) {
                int size = 0;
                get_integer(count_pname, &size);
                if (size <= 0)
                    return 0;
                if (size > 65536)
                    throw std::runtime_error("invalid GLES format count");
                count = static_cast<std::size_t>(size);
            }
            if (!count)
                throw std::runtime_error("unsupported GLES state query " + std::to_string(pname));
            auto* output = memory.writable(a[1], count * sizeof(T));
            if (!output)
                throw std::runtime_error("invalid GLES state result buffer");
            std::array<T, 4> local{};
            std::vector<T> formats(count > local.size() ? count : 0);
            auto* values = formats.empty() ? local.data() : formats.data();
            std::memcpy(values, output, count * sizeof(T));
            if (pname == 0x821d && get_integer && get_indexed_string && current_context) {
                const auto available = indexedExtensions().size();
                if constexpr (std::is_same_v<T, unsigned char>)
                    values[0] = available != 0;
                else
                    values[0] = static_cast<T>(available);
            } else if ((pname == 0x8ca6 && offscreenBound(0x8ca9)) ||
                       (pname == 0x8caa && offscreenBound(0x8ca8))) {
                values[0] = 0; // The guest still sees framebuffer zero.
            } else {
                fn(pname, values);
                if constexpr (!std::is_same_v<T, unsigned char>) {
                    if (((pname == 0x0c02 && offscreenBound(0x8ca8)) ||
                         (pname == 0x8825 && offscreenBound(0x8ca9))) && values[0] == 0x8ce0)
                        values[0] = static_cast<T>(0x0405); // GL_BACK
                }
            }
            std::memcpy(output, values, count * sizeof(T));
            return 0;
        });
    };
    state("glGetIntegerv", static_cast<int*>(nullptr));
    state("glGetBooleanv", static_cast<unsigned char*>(nullptr));
    state("glGetFloatv", static_cast<float*>(nullptr));
    state("glGetInteger64v", static_cast<std::int64_t*>(nullptr));
    bind<unsigned (*)()>(gles, "glGetError", [this](auto fn, const auto&) {
        return gl_error ? static_cast<unsigned>(std::exchange(gl_error, 0)) : fn();
    });

    for (const auto* name : {"glClearColor", "glColor4f"})
        bindRegisters<void (*)(float, float, float, float)>(gles, name, [](auto fn, const auto&, const auto& fp) {
            fn(asFloat(fp[0]), asFloat(fp[1]), asFloat(fp[2]), asFloat(fp[3]));
            return 0;
        });
    for (const auto* name : {"glLineWidth", "glClearDepthf"})
        bindRegisters<void (*)(float)>(gles, name, [](auto fn, const auto&, const auto& fp) {
            fn(asFloat(fp[0]));
            return 0;
        });
    bindRegisters<void (*)(float, float)>(gles, "glPolygonOffset", [](auto fn, const auto&, const auto& fp) {
        fn(asFloat(fp[0]), asFloat(fp[1]));
        return 0;
    });
    bindRegisters<void (*)(float, float, float, float, float, float)>(gles, "glOrthof", [](auto fn, const auto&, const auto& fp) {
        fn(asFloat(fp[0]), asFloat(fp[1]), asFloat(fp[2]), asFloat(fp[3]), asFloat(fp[4]), asFloat(fp[5]));
        return 0;
    });
    bindRegisters<void (*)(unsigned, unsigned, float)>(gles, "glTexEnvf", [](auto fn, const auto& a, const auto& fp) {
        fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), asFloat(fp[0]));
        return 0;
    });
    for (const auto* name : {"glLoadIdentity", "glPushMatrix", "glPopMatrix"})
        bind<void (*)()>(gles, name, [](auto fn, const auto&) { fn(); return 0; });
    bind<void (*)(int, int, int, int, int)>(gles, "glDrawTexiOES", [](auto fn, const auto& a) {
        fn(integer(a[0]), integer(a[1]), integer(a[2]), integer(a[3]), integer(a[4]));
        return 0;
    });
    bind<void (*)(unsigned, unsigned, const int*)>(gles, "glTexParameteriv", [this](auto fn, const auto& a) {
        constexpr unsigned texture_crop_rect_oes = 0x8b9d;
        constexpr unsigned texture_swizzle_rgba = 0x8e46;
        const auto pname = static_cast<unsigned>(a[1]);
        const std::size_t count = pname == texture_crop_rect_oes || pname == texture_swizzle_rgba ? 4 : 1;
        std::array<int, 4> values{};
        const auto bytes = count * sizeof(values[0]);
        std::memcpy(values.data(), readable(a[2], bytes), bytes);
        fn(static_cast<unsigned>(a[0]), pname, values.data());
        return 0;
    });
    for (const auto* name : {"glClear", "glEnable", "glDisable", "glMatrixMode",
                             "glEnableClientState", "glDisableClientState"})
        bind<void (*)(unsigned)>(gles, name, [](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]));
            return 0;
        });
    bind<void (*)(unsigned)>(gles, "glReadBuffer", [this](auto fn, const auto& a) {
        auto name = static_cast<unsigned>(a[0]);
        if (name == 0x0405 && offscreenBound(0x8ca8))
            name = 0x8ce0; // GL_BACK maps to the first color attachment.
        fn(name);
        return 0;
    });
    bind<void (*)(int, int, int, int)>(gles, "glScissor", [](auto fn, const auto& a) {
        fn(integer(a[0]), integer(a[1]), integer(a[2]), integer(a[3]));
        return 0;
    });
    bind<void (*)(int, int, int, int)>(gles, "glViewport", [](auto fn, const auto& a) {
        fn(integer(a[0]), integer(a[1]), integer(a[2]), integer(a[3]));
        return 0;
    });
    bind<void (*)(unsigned, unsigned)>(gles, "glBindFramebuffer", [this](auto fn, const auto& a) {
        if (emulate_pbuffers && current_surfaces.contains(current_context))
            bindGuestFramebuffer(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]));
        else
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]));
        return 0;
    });
    bind<unsigned (*)(unsigned)>(gles, "glCheckFramebufferStatus", [](auto fn, const auto& a) {
        return fn(static_cast<unsigned>(a[0]));
    });
    bind<void (*)(unsigned, unsigned)>(gles, "glBindBuffer", [this](auto fn, const auto& a) {
        const auto target = static_cast<unsigned>(a[0]);
        const auto buffer = static_cast<unsigned>(a[1]);
        fn(target, buffer);
        if (target == gl_pixel_pack_buffer)
            pixel_store[current_context].pack.buffer = buffer;
        if (target == gl_pixel_unpack_buffer)
            pixel_store[current_context].unpack.buffer = buffer;
        return 0;
    });
    bind<void (*)(unsigned, int)>(gles, "glPixelStorei", [this](auto fn, const auto& a) {
        const auto name = static_cast<unsigned>(a[0]);
        const auto value = integer(a[1]);
        fn(name, value);
        if (value < 0 || !current_context)
            return 0;
        auto& store = pixel_store[current_context];
        switch (name) {
        case 0x0d02: store.pack.row_length = value; break;
        case 0x0d03: store.pack.skip_rows = value; break;
        case 0x0d04: store.pack.skip_pixels = value; break;
        case 0x0cf2: store.unpack.row_length = value; break;
        case 0x0cf3: store.unpack.skip_rows = value; break;
        case 0x0cf4: store.unpack.skip_pixels = value; break;
        case 0x806d: store.unpack.skip_images = value; break;
        case 0x806e: store.unpack.image_height = value; break;
        }
        return 0;
    });
    bind<void (*)(int, int, int, int, unsigned, unsigned, void*)>(gles, "glReadPixels", [this](auto fn, const auto& a) {
        const int width = integer(a[2]), height = integer(a[3]);
        const auto state = pixel_store[current_context].pack;
        const auto format = static_cast<unsigned>(a[4]), type = static_cast<unsigned>(a[5]);
        const auto size = pixelBytes(state, gl_pack_alignment, width, height, 1, format, type, false);
        if (state.buffer && a[6] > max_buffer_upload - size)
            throw std::runtime_error("invalid GLES pixel pack buffer offset");
        void* target = state.buffer ? reinterpret_cast<void*>(a[6]) : size ? memory.writable(a[6], size) : nullptr;
        if (!state.buffer && size && !target)
            throw std::runtime_error("guest readback buffer is not writable");
        fn(integer(a[0]), integer(a[1]), width, height, format, type, target);
        return 0;
    });
    for (const char* name : {"glFlush", "glFinish"})
        bind<void (*)()>(gles, name, [](auto fn, const auto&) { fn(); return 0; });
    bind<void* (*)(unsigned, unsigned)>(gles, "glFenceSync", [this](auto fn, const auto& a) {
        return token(Kind::GlSync, fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1])));
    });
    for (const char* name : {"glEGLImageTargetTexture2DOES", "glEGLImageTargetRenderbufferStorageOES"})
        bind<void (*)(unsigned, void*)>(gles, name, [this](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]), object(Kind::Image, a[1]));
            return 0;
        });
    bind<unsigned char (*)(void*)>(gles, "glIsSync", [this](auto fn, const auto& a) {
        return fn(object(Kind::GlSync, a[0]));
    });
    bind<void (*)(void*)>(gles, "glDeleteSync", [this](auto fn, const auto& a) {
        fn(object(Kind::GlSync, a[0]));
        if (a[0]) objects[a[0] - first_object].pointer = nullptr;
        return 0;
    });
    bind<unsigned (*)(void*, unsigned, std::uint64_t)>(gles, "glClientWaitSync", [this](auto fn, const auto& a) {
        return fn(object(Kind::GlSync, a[0]), static_cast<unsigned>(a[1]), a[2]);
    });
    bind<void (*)(void*, unsigned, std::uint64_t)>(gles, "glWaitSync", [this](auto fn, const auto& a) {
        fn(object(Kind::GlSync, a[0]), static_cast<unsigned>(a[1]), a[2]);
        return 0;
    });
    bind<void (*)(void*, unsigned, int, int*, int*)>(gles, "glGetSynciv", [this](auto fn, const auto& a) {
        const int count = integer(a[2]);
        int length = -1, value = 0; // All the GLES sync properties are scalar.
        if (count > 0 && !memory.writable(a[4], sizeof(value)))
            throw std::runtime_error("invalid guest GLES sync result");
        fn(object(Kind::GlSync, a[0]), static_cast<unsigned>(a[1]), count, &length, count > 0 ? &value : nullptr);
        if (length >= 0) putInt(a[3], length);
        if (length > 0) putInt(a[4], value);
        return 0;
    });
}

const std::byte* GraphicsBridge::readable(Address address, Address size) const {
    const auto* bytes = memory.view(address, size);
    if (!bytes)
        throw std::runtime_error("guest graphics input range is not readable");
    return bytes;
}

unsigned GraphicsBridge::uniformValueCount(unsigned program, int location) const {
    if (location < 0)
        return 0;
    using ProgramInfo = void (*)(unsigned, unsigned, int*);
    using UniformInfo = void (*)(unsigned, unsigned, int, int*, int*, unsigned*, char*);
    using Location = int (*)(unsigned, const char*);
    const auto program_info = reinterpret_cast<ProgramInfo>(nativeSymbol(gles, "glGetProgramiv"));
    const auto uniform_info = reinterpret_cast<UniformInfo>(nativeSymbol(gles, "glGetActiveUniform"));
    const auto find_location = reinterpret_cast<Location>(nativeSymbol(gles, "glGetUniformLocation"));
    if (!program_info || !uniform_info || !find_location)
        return 0;

    int linked = 0, count = 0, capacity = 0;
    program_info(program, 0x8b82, &linked); // GL_LINK_STATUS
    if (!linked)
        return 0;
    program_info(program, 0x8b86, &count); // GL_ACTIVE_UNIFORMS
    program_info(program, 0x8b87, &capacity); // GL_ACTIVE_UNIFORM_MAX_LENGTH
    if (count < 0 || count > 65536 || capacity < 0 || Address(capacity) > max_log_size)
        throw std::runtime_error("invalid GLES program reflection limits");
    if (!count || !capacity)
        return 0;
    std::string name(static_cast<std::size_t>(capacity), '\0');
    for (int i = 0; i < count; ++i) {
        int length = 0, elements = 0;
        unsigned type = 0;
        uniform_info(program, static_cast<unsigned>(i), capacity, &length, &elements, &type, name.data());
        if (length <= 0 || length >= capacity || elements <= 0)
            continue;

        bool matches = find_location(program, name.c_str()) == location;
        if (!matches && elements > 1) {
            const std::string base(name.data(), static_cast<std::size_t>(length));
            const auto zero = base.rfind("[0]");
            const auto prefix = zero == std::string::npos ? base : base.substr(0, zero);
            const auto suffix = zero == std::string::npos ? std::string{} : base.substr(zero + 3);
            // Uniform locations can be nonconsecutive, including for arrays of structures.
            for (int element = 1; element < elements; ++element) {
                const auto member = prefix + "[" + std::to_string(element) + "]" + suffix;
                if (find_location(program, member.c_str()) == location) {
                    matches = true;
                    break;
                }
            }
        }
        if (!matches)
            continue;

        switch (type) {
        case 0x8b50: case 0x8b53: case 0x8b57: case 0x8dc6: return 2; // vec2
        case 0x8b51: case 0x8b54: case 0x8b58: case 0x8dc7: return 3; // vec3
        case 0x8b52: case 0x8b55: case 0x8b59: case 0x8dc8: case 0x8b5a: return 4; // vec4, mat2
        case 0x8b65: case 0x8b67: return 6; // mat2x3, mat3x2
        case 0x8b66: case 0x8b69: return 8; // mat2x4, mat4x2
        case 0x8b5b: return 9; // mat3
        case 0x8b68: case 0x8b6a: return 12; // mat3x4, mat4x3
        case 0x8b5c: return 16; // mat4
        default: return 1; // Scalar uniforms, including sampler and image types.
        }
    }
    return 0;
}

void GraphicsBridge::bindProgrammableGles() {
    // GLES scalar types keep their widths across the Android and Windows ABIs.
    const auto scalar = [this]<class Result, class... Arg>(const char* name, Result (*)(Arg...)) {
        bind<Result (*)(Arg...)>(gles, name, [](auto fn, const HostArguments& args) -> Address {
            return [&]<std::size_t... I>(std::index_sequence<I...>) -> Address {
                if constexpr (std::is_void_v<Result>) {
                    fn(static_cast<Arg>(args[I])...);
                    return 0;
                } else {
                    return static_cast<std::uint32_t>(fn(static_cast<Arg>(args[I])...));
                }
            }(std::index_sequence_for<Arg...>{});
        });
    };
    scalar("glCreateShader", static_cast<unsigned (*)(unsigned)>(nullptr));
    scalar("glCreateProgram", static_cast<unsigned (*)()>(nullptr));
    for (const char* name : {"glGetGraphicsResetStatus", "glGetGraphicsResetStatusKHR", "glGetGraphicsResetStatusEXT"})
        scalar(name, static_cast<unsigned (*)()>(nullptr));
    for (const char* name : {"glCompileShader", "glDeleteShader", "glLinkProgram", "glUseProgram", "glDeleteProgram",
                             "glValidateProgram", "glEnableVertexAttribArray", "glDisableVertexAttribArray",
                             "glDepthFunc", "glFrontFace", "glCullFace", "glBlendEquation", "glStencilMask"})
        scalar(name, static_cast<void (*)(unsigned)>(nullptr));
    for (const char* name : {"glAttachShader", "glDetachShader", "glBlendFunc"})
        scalar(name, static_cast<void (*)(unsigned, unsigned)>(nullptr));
    scalar("glUniform1i", static_cast<void (*)(int, int)>(nullptr));
    scalar("glUniform1ui", static_cast<void (*)(int, unsigned)>(nullptr));
    scalar("glUniform2ui", static_cast<void (*)(int, unsigned, unsigned)>(nullptr));
    scalar("glUniform3ui", static_cast<void (*)(int, unsigned, unsigned, unsigned)>(nullptr));
    scalar("glUniform4ui", static_cast<void (*)(int, unsigned, unsigned, unsigned, unsigned)>(nullptr));
    scalar("glCopyBufferSubData",
           static_cast<void (*)(unsigned, unsigned, std::ptrdiff_t, std::ptrdiff_t, std::ptrdiff_t)>(nullptr));
    for (const char* name : {"glBindSampler", "glBeginQuery", "glBeginQueryEXT", "glBindTransformFeedback"})
        scalar(name, static_cast<void (*)(unsigned, unsigned)>(nullptr));
    for (const char* name : {"glEndQuery", "glEndQueryEXT", "glBeginTransformFeedback"})
        scalar(name, static_cast<void (*)(unsigned)>(nullptr));
    for (const char* name : {"glEndTransformFeedback", "glPauseTransformFeedback", "glResumeTransformFeedback"})
        scalar(name, static_cast<void (*)()>(nullptr));
    for (const char* name : {"glIsSampler", "glIsQuery", "glIsQueryEXT", "glIsTransformFeedback"})
        scalar(name, static_cast<unsigned char (*)(unsigned)>(nullptr));
    scalar("glSamplerParameteri", static_cast<void (*)(unsigned, unsigned, int)>(nullptr));
    bindRegisters<void (*)(unsigned, unsigned, float)>(
        gles, "glSamplerParameterf", [](auto fn, const auto& a, const auto& fp) {
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), asFloat(fp[0]));
            return 0;
        });
    scalar("glVertexAttribI4i", static_cast<void (*)(unsigned, int, int, int, int)>(nullptr));
    scalar("glVertexAttribI4ui", static_cast<void (*)(unsigned, unsigned, unsigned, unsigned, unsigned)>(nullptr));
    for (const char* name : {"glIsFramebuffer", "glIsProgram", "glIsShader", "glIsTexture"})
        scalar(name, static_cast<unsigned char (*)(unsigned)>(nullptr));
    scalar("glHint", static_cast<void (*)(unsigned, unsigned)>(nullptr));
    scalar("glReleaseShaderCompiler", static_cast<void (*)()>(nullptr));
    scalar("glProgramParameteri", static_cast<void (*)(unsigned, unsigned, int)>(nullptr));
    scalar("glUseProgramStages", static_cast<void (*)(unsigned, unsigned, unsigned)>(nullptr));
    scalar("glActiveShaderProgram", static_cast<void (*)(unsigned, unsigned)>(nullptr));
    scalar("glBindProgramPipeline", static_cast<void (*)(unsigned)>(nullptr));
    scalar("glValidateProgramPipeline", static_cast<void (*)(unsigned)>(nullptr));
    scalar("glIsProgramPipeline", static_cast<unsigned char (*)(unsigned)>(nullptr));
    scalar("glDispatchCompute", static_cast<void (*)(unsigned, unsigned, unsigned)>(nullptr));
    scalar("glDispatchComputeIndirect", static_cast<void (*)(std::ptrdiff_t)>(nullptr));
    scalar("glMemoryBarrier", static_cast<void (*)(unsigned)>(nullptr));
    scalar("glMemoryBarrierByRegion", static_cast<void (*)(unsigned)>(nullptr));
    scalar("glBindImageTexture", static_cast<void (*)(unsigned, unsigned, int, unsigned char, int, unsigned, unsigned)>(nullptr));
    bind<void (*)(unsigned, unsigned, int)>(gles, "glFramebufferParameteri", [this](auto fn, const auto& a) {
        const auto target = static_cast<unsigned>(a[0]);
        if (offscreenBound(target))
            gl_error = 0x0502; // GL_INVALID_OPERATION on the default framebuffer.
        else
            fn(target, static_cast<unsigned>(a[1]), integer(a[2]));
        return 0;
    });
    // Indirect draws take offsets into GL_DRAW_INDIRECT_BUFFER in OpenGL ES.
    bind<void (*)(unsigned, const void*)>(gles, "glDrawArraysIndirect", [](auto fn, const auto& a) {
        fn(static_cast<unsigned>(a[0]), reinterpret_cast<const void*>(a[1]));
        return 0;
    });
    bind<void (*)(unsigned, unsigned, const void*)>(gles, "glDrawElementsIndirect", [](auto fn, const auto& a) {
        fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), reinterpret_cast<const void*>(a[2]));
        return 0;
    });
    scalar("glUniformBlockBinding", static_cast<void (*)(unsigned, unsigned, unsigned)>(nullptr));
    scalar("glBindBufferBase", static_cast<void (*)(unsigned, unsigned, unsigned)>(nullptr));
    scalar("glBindBufferRange", static_cast<void (*)(unsigned, unsigned, unsigned, std::ptrdiff_t, std::ptrdiff_t)>(nullptr));
    scalar("glUniform2i", static_cast<void (*)(int, int, int)>(nullptr));
    scalar("glUniform3i", static_cast<void (*)(int, int, int, int)>(nullptr));
    scalar("glUniform4i", static_cast<void (*)(int, int, int, int, int)>(nullptr));
    for (const char* name : {"glIsEnabled", "glIsBuffer", "glIsRenderbuffer", "glIsVertexArray", "glIsVertexArrayOES"})
        scalar(name, static_cast<unsigned char (*)(unsigned)>(nullptr));
    scalar("glDepthMask", static_cast<void (*)(unsigned char)>(nullptr));
    scalar("glColorMask", static_cast<void (*)(unsigned char, unsigned char, unsigned char, unsigned char)>(nullptr));
    scalar("glClearStencil", static_cast<void (*)(int)>(nullptr));
    scalar("glStencilFunc", static_cast<void (*)(unsigned, int, unsigned)>(nullptr));
    scalar("glStencilFuncSeparate", static_cast<void (*)(unsigned, unsigned, int, unsigned)>(nullptr));
    scalar("glStencilOp", static_cast<void (*)(unsigned, unsigned, unsigned)>(nullptr));
    scalar("glStencilOpSeparate", static_cast<void (*)(unsigned, unsigned, unsigned, unsigned)>(nullptr));
    scalar("glBindRenderbuffer", static_cast<void (*)(unsigned, unsigned)>(nullptr));
    scalar("glRenderbufferStorage", static_cast<void (*)(unsigned, unsigned, int, int)>(nullptr));
    bind<void (*)(unsigned, unsigned, unsigned, unsigned)>(
        gles, "glFramebufferRenderbuffer", [this](auto fn, const auto& a) {
            const auto target = static_cast<unsigned>(a[0]);
            if (offscreenBound(target))
                gl_error = 0x0502;
            else
                fn(target, static_cast<unsigned>(a[1]), static_cast<unsigned>(a[2]), static_cast<unsigned>(a[3]));
            return 0;
        });
    bind<void (*)(unsigned, unsigned, unsigned, unsigned, int)>(
        gles, "glFramebufferTexture2D", [this](auto fn, const auto& a) {
            const auto target = static_cast<unsigned>(a[0]);
            if (offscreenBound(target))
                gl_error = 0x0502;
            else
                fn(target, static_cast<unsigned>(a[1]), static_cast<unsigned>(a[2]), static_cast<unsigned>(a[3]), integer(a[4]));
            return 0;
        });
    scalar("glTexStorage2D", static_cast<void (*)(unsigned, int, unsigned, int, int)>(nullptr));
    scalar("glTexStorage2DMultisample", static_cast<void (*)(unsigned, int, unsigned, int, int, unsigned char)>(nullptr));
    scalar("glSampleMaski", static_cast<void (*)(unsigned, unsigned)>(nullptr));
    scalar("glBindVertexBuffer", static_cast<void (*)(unsigned, unsigned, std::ptrdiff_t, int)>(nullptr));
    scalar("glVertexAttribFormat", static_cast<void (*)(unsigned, int, unsigned, unsigned char, unsigned)>(nullptr));
    scalar("glVertexAttribIFormat", static_cast<void (*)(unsigned, int, unsigned, unsigned)>(nullptr));
    scalar("glVertexAttribBinding", static_cast<void (*)(unsigned, unsigned)>(nullptr));
    scalar("glVertexBindingDivisor", static_cast<void (*)(unsigned, unsigned)>(nullptr));
    scalar("glTexStorage3D", static_cast<void (*)(unsigned, int, unsigned, int, int, int)>(nullptr));
    bind<void (*)(unsigned, unsigned, unsigned, int, int)>(
        gles, "glFramebufferTextureLayer", [this](auto fn, const auto& a) {
            const auto target = static_cast<unsigned>(a[0]);
            if (offscreenBound(target))
                gl_error = 0x0502;
            else
                fn(target, static_cast<unsigned>(a[1]), static_cast<unsigned>(a[2]), integer(a[3]), integer(a[4]));
            return 0;
        });
    scalar("glRenderbufferStorageMultisample", static_cast<void (*)(unsigned, int, unsigned, int, int)>(nullptr));
    scalar("glBlendFuncSeparate", static_cast<void (*)(unsigned, unsigned, unsigned, unsigned)>(nullptr));
    scalar("glBlendEquationSeparate", static_cast<void (*)(unsigned, unsigned)>(nullptr));
    scalar("glStencilMaskSeparate", static_cast<void (*)(unsigned, unsigned)>(nullptr));

    bind<void (*)(int, const unsigned*)>(gles, "glDrawBuffers", [this](auto fn, const auto& a) {
        const int count = integer(a[0]);
        if (count < 0 || count > 64)
            throw std::runtime_error("invalid GLES draw buffer count");
        std::array<unsigned, 64> buffers;
        if (count)
            std::memcpy(buffers.data(), readable(a[1], count * sizeof(unsigned)), count * sizeof(unsigned));
        if (count && buffers[0] == 0x0405 && offscreenBound(0x8ca9))
            buffers[0] = 0x8ce0;
        fn(count, count ? buffers.data() : nullptr);
        return 0;
    });
    bindStack<void (*)(int, int, int, int, int, int, int, int, unsigned, unsigned)>(
        gles, "glBlitFramebuffer", [this](auto fn, const auto& a, Address stack) {
            const auto mask = memory.read<Address>(stack);
            const auto filter = memory.read<Address>(stack + sizeof(Address));
            if (!mask || !filter)
                throw std::runtime_error("invalid GLES blit arguments");
            fn(integer(a[0]), integer(a[1]), integer(a[2]), integer(a[3]),
               integer(a[4]), integer(a[5]), integer(a[6]), integer(a[7]),
               static_cast<unsigned>(*mask), static_cast<unsigned>(*filter));
            return 0;
        });
    scalar("glActiveTexture", static_cast<void (*)(unsigned)>(nullptr));
    scalar("glBindTexture", static_cast<void (*)(unsigned, unsigned)>(nullptr));
    scalar("glTexParameteri", static_cast<void (*)(unsigned, unsigned, int)>(nullptr));
    bindRegisters<void (*)(unsigned, unsigned, float)>(
        gles, "glTexParameterf", [](auto fn, const auto& a, const auto& fp) {
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), asFloat(fp[0]));
            return 0;
        });
    bindRegisters<void (*)(float, float, float, float)>(
        gles, "glBlendColor", [](auto fn, const auto&, const auto& fp) {
            fn(asFloat(fp[0]), asFloat(fp[1]), asFloat(fp[2]), asFloat(fp[3]));
            return 0;
        });
    bindRegisters<void (*)(float, float)>(gles, "glDepthRangef", [](auto fn, const auto&, const auto& fp) {
        fn(asFloat(fp[0]), asFloat(fp[1]));
        return 0;
    });
    bindRegisters<void (*)(float, unsigned char)>(
        gles, "glSampleCoverage", [](auto fn, const auto& a, const auto& fp) {
            fn(asFloat(fp[0]), static_cast<unsigned char>(a[0]));
            return 0;
        });
    scalar("glCopyTexImage2D", static_cast<void (*)(unsigned, int, unsigned, int, int, int, int, int)>(nullptr));
    scalar("glCopyTexSubImage2D", static_cast<void (*)(unsigned, int, int, int, int, int, int, int)>(nullptr));
    using CopyTextureLayer = void (*)(unsigned, int, int, int, int, int, int, int, int);
    for (const char* name : {"glCopyTexSubImage3D", "glCopyTexSubImage3DOES"})
        bindStack<CopyTextureLayer>(gles, name, [this](auto fn, const auto& a, Address stack) {
            fn(static_cast<unsigned>(a[0]), integer(a[1]), integer(a[2]), integer(a[3]), integer(a[4]),
               integer(a[5]), integer(a[6]), integer(a[7]), integer(stackArgument(stack, 0)));
            return 0;
        });
    scalar("glGenerateMipmap", static_cast<void (*)(unsigned)>(nullptr));

    bind<void (*)(unsigned, int, const char* const*, const int*)>(gles, "glShaderSource", [this](auto fn, const auto& a) {
        const int count = integer(a[1]);
        if (count < 0 || count > 256)
            throw std::runtime_error("invalid shader source array length");
        std::vector<std::string> source;
        std::vector<const char*> strings;
        std::vector<int> lengths;
        source.reserve(count);
        Address total = 0;
        for (int i = 0; i < count; ++i) {
            const auto text = memory.read<Address>(a[2] + i * sizeof(Address));
            const auto length = a[3] ? memory.read<int>(a[3] + i * sizeof(int)) : std::optional<int>{-1};
            if (!text || !*text || !length)
                throw std::runtime_error("invalid guest shader source array");
            if (*length < 0) {
                source.push_back(core.readString(*text, static_cast<std::size_t>(max_shader_source - total + 1)));
            } else if (*length == 0) {
                source.emplace_back();
            } else {
                if (static_cast<Address>(*length) > max_shader_source - total)
                    throw std::runtime_error("shader source exceeds bridge limit");
                const auto* data = readable(*text, *length);
                source.emplace_back(reinterpret_cast<const char*>(data), *length);
            }
            total += source.back().size();
            if (total > max_shader_source)
                throw std::runtime_error("shader source exceeds bridge limit");
        }
        for (const auto& text : source) {
            strings.push_back(text.data());
            lengths.push_back(static_cast<int>(text.size()));
        }
        fn(static_cast<unsigned>(a[0]), count, strings.data(), lengths.data());
        return 0;
    });

    for (const char* name : {"glGetShaderiv", "glGetProgramiv"}) {
        const bool program = std::string_view(name) == "glGetProgramiv";
        bind<void (*)(unsigned, unsigned, int*)>(gles, name, [this, program](auto fn, const auto& a) {
            std::array<int, 3> values{};
            const auto pname = static_cast<unsigned>(a[1]);
            const std::size_t count = program && pname == gl_compute_work_group_size ? 3 : 1;
            auto* output = memory.writable(a[2], count * sizeof(int));
            if (!output)
                throw std::runtime_error("invalid shader or program query result buffer");
            fn(static_cast<unsigned>(a[0]), pname, values.data());
            std::memcpy(output, values.data(), count * sizeof(int));
            return 0;
        });
    }
    for (const char* name : {"glGetShaderInfoLog", "glGetProgramInfoLog", "glGetShaderSource", "glGetProgramPipelineInfoLog"})
        bind<void (*)(unsigned, int, int*, char*)>(gles, name, [this](auto fn, const auto& a) {
            const int capacity = integer(a[1]);
            if (capacity < 0 || static_cast<Address>(capacity) > max_log_size)
                throw std::runtime_error("invalid shader or program log capacity");
            auto* log = capacity ? reinterpret_cast<char*>(memory.writable(a[3], capacity)) : nullptr;
            if (capacity && !log)
                throw std::runtime_error("invalid guest shader or program log buffer");
            int written = 0;
            fn(static_cast<unsigned>(a[0]), capacity, &written, log);
            putInt(a[2], written);
            return 0;
        });
    for (const char* name : {"glGetAttribLocation", "glGetUniformLocation"})
        bind<int (*)(unsigned, const char*)>(gles, name, [this](auto fn, const auto& a) {
            const auto identifier = core.readString(a[1], 4096);
            return resultInt(fn(static_cast<unsigned>(a[0]), identifier.c_str()));
        });
    bind<void (*)(unsigned, unsigned, const char*)>(gles, "glBindAttribLocation", [this](auto fn, const auto& a) {
        const auto identifier = core.readString(a[2], 4096);
        fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), identifier.c_str());
        return 0;
    });

    for (const char* name : {"glGetActiveAttrib", "glGetActiveUniform"})
        bind<void (*)(unsigned, unsigned, int, int*, int*, unsigned*, char*)>(gles, name, [this](auto fn, const auto& a) {
            const int capacity = integer(a[2]);
            if (capacity < 0 || static_cast<Address>(capacity) > max_log_size)
                throw std::runtime_error("invalid active shader variable name capacity");
            auto* name_buffer = capacity ? reinterpret_cast<char*>(memory.writable(a[6], capacity)) : nullptr;
            auto* components = memory.writable(a[4], sizeof(int));
            auto* type = memory.writable(a[5], sizeof(unsigned));
            auto* length = a[3] ? memory.writable(a[3], sizeof(int)) : nullptr;
            if ((capacity && !name_buffer) || !components || !type || (a[3] && !length))
                throw std::runtime_error("invalid active shader variable output buffer");
            int found = 0, count;
            unsigned kind;
            std::memcpy(&count, components, sizeof(count));
            std::memcpy(&kind, type, sizeof(kind));
            if (length)
                std::memcpy(&found, length, sizeof(found));
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), capacity,
               length ? &found : nullptr, &count, &kind, name_buffer);
            if (length)
                std::memcpy(length, &found, sizeof(found));
            std::memcpy(components, &count, sizeof(count));
            std::memcpy(type, &kind, sizeof(kind));
            return 0;
        });

    const auto guest_output = [this]<typename T>(Address address, Address count) -> T* {
        if (!count)
            return nullptr;
        if (count > max_log_size / sizeof(T) || address % alignof(T))
            throw std::runtime_error("invalid GLES query output layout");
        auto* output = memory.writable(address, count * sizeof(T));
        if (!output)
            throw std::runtime_error("invalid GLES query output range");
        return reinterpret_cast<T*>(output);
    };
    const auto uniform_query = [this, guest_output]<typename T>(const char* name, T) {
        bind<void (*)(unsigned, int, T*)>(gles, name, [this, guest_output](auto fn, const auto& a) {
            const auto program = static_cast<unsigned>(a[0]);
            const int location = integer(a[1]);
            const auto count = uniformValueCount(program, location);
            std::array<T, 16> values{};
            if (!count) {
                fn(program, location, values.data()); // Preserve the native error for an invalid location or program.
                return 0;
            }
            auto* output = guest_output.template operator()<T>(a[2], count);
            std::memcpy(values.data(), output, count * sizeof(T));
            fn(program, location, values.data());
            std::memcpy(output, values.data(), count * sizeof(T));
            return 0;
        });
    };
    uniform_query("glGetUniformfv", float{});
    uniform_query("glGetUniformiv", int{});
    uniform_query("glGetUniformuiv", unsigned{});

    for (const char* name : {"glGetProgramBinary", "glGetProgramBinaryOES"})
        bind<void (*)(unsigned, int, int*, unsigned*, void*)>(gles, name, [this, guest_output](auto fn, const auto& a) {
            const int capacity = integer(a[1]);
            if (capacity > 0 && Address(capacity) > max_buffer_upload)
                throw std::runtime_error("invalid GLES program binary capacity");
            auto* binary = capacity > 0 ? memory.writable(a[4], capacity) : nullptr;
            if (capacity > 0 && !binary)
                throw std::runtime_error("invalid GLES program binary output range");
            auto* length = guest_output.template operator()<int>(a[2], a[2] != 0);
            auto* format = guest_output.template operator()<unsigned>(a[3], 1);
            fn(static_cast<unsigned>(a[0]), capacity, length, format, binary);
            return 0;
        });
    for (const char* name : {"glProgramBinary", "glProgramBinaryOES"})
        bind<void (*)(unsigned, unsigned, const void*, int)>(gles, name, [this](auto fn, const auto& a) {
            const int length = integer(a[3]);
            if (length > 0 && Address(length) > max_buffer_upload)
                throw std::runtime_error("invalid GLES program binary length");
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), length > 0 ? readable(a[2], length) : nullptr, length);
            return 0;
        });
    bind<void (*)(int, const unsigned*, unsigned, const void*, int)>(
        gles, "glShaderBinary", [this](auto fn, const auto& a) {
            const auto count = integer(a[0]), length = integer(a[4]);
            if ((count > 0 && Address(count) > max_log_size / sizeof(unsigned)) ||
                (length > 0 && Address(length) > max_buffer_upload))
                throw std::runtime_error("invalid GLES shader binary size");
            const auto* shaders = count > 0
                ? reinterpret_cast<const unsigned*>(readable(a[1], Address(count) * sizeof(unsigned))) : nullptr;
            const auto* binary = length > 0 ? readable(a[3], length) : nullptr;
            fn(count, shaders, static_cast<unsigned>(a[2]), binary, length);
            return 0;
        });

    for (const char* name : {"glGetProgramResourceIndex", "glGetProgramResourceLocation"}) {
        const bool resource_index = std::string_view(name) == "glGetProgramResourceIndex";
        const auto identifier = [this](auto fn, const auto& a) {
            const auto name = core.readString(a[2], 4096);
            return static_cast<std::uint32_t>(fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), name.c_str()));
        };
        if (resource_index)
            bind<unsigned (*)(unsigned, unsigned, const char*)>(gles, name, identifier);
        else
            bind<int (*)(unsigned, unsigned, const char*)>(gles, name, identifier);
    }
    bind<void (*)(unsigned, unsigned, unsigned, int*)>(
        gles, "glGetProgramInterfaceiv", [guest_output](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), static_cast<unsigned>(a[2]),
               guest_output.template operator()<int>(a[3], 1));
            return 0;
        });
    bind<void (*)(unsigned, unsigned, unsigned, int, int*, char*)>(
        gles, "glGetProgramResourceName", [guest_output](auto fn, const auto& a) {
            const auto capacity = integer(a[3]);
            auto* length = guest_output.template operator()<int>(a[4], a[4] != 0);
            auto* name = guest_output.template operator()<char>(a[5], std::max(capacity, 0));
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), static_cast<unsigned>(a[2]), capacity, length, name);
            return 0;
        });
    bind<void (*)(unsigned, unsigned, unsigned, int, const unsigned*, int, int*, int*)>(
        gles, "glGetProgramResourceiv", [this, guest_output](auto fn, const auto& a) {
            const auto count = integer(a[3]), capacity = integer(a[5]);
            if (count > 4096)
                throw std::runtime_error("too many GLES program resource properties");
            std::vector<unsigned> properties(static_cast<std::size_t>(std::max(count, 0)));
            if (count > 0)
                std::memcpy(properties.data(), readable(a[4], Address(count) * sizeof(unsigned)), Address(count) * sizeof(unsigned));
            auto* length = guest_output.template operator()<int>(a[6], a[6] != 0);
            auto* values = guest_output.template operator()<int>(a[7], std::max(capacity, 0));
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), static_cast<unsigned>(a[2]),
               count, properties.data(), capacity, length, values);
            return 0;
        });
    bind<void (*)(unsigned, unsigned, int*)>(
        gles, "glGetFramebufferParameteriv", [guest_output](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), guest_output.template operator()<int>(a[2], 1));
            return 0;
        });
    bind<void (*)(unsigned, unsigned, int*)>(
        gles, "glGetProgramPipelineiv", [guest_output](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), guest_output.template operator()<int>(a[2], 1));
            return 0;
        });
    const auto indexed_state = [this, guest_output]<typename T>(const char* name, T) {
        bind<void (*)(unsigned, unsigned, T*)>(gles, name, [guest_output](auto fn, const auto& a) {
            const auto pname = static_cast<unsigned>(a[0]);
            // EXT_draw_buffers_indexed and OES_viewport_array add vector state.
            switch (pname) {
            case 0x0c23: case 0x0ba2: case 0x0c10: // color mask, viewport and scissor
                fn(pname, static_cast<unsigned>(a[1]), guest_output.template operator()<T>(a[2], 4));
                break;
            case 0x0b70: // depth range
                fn(pname, static_cast<unsigned>(a[1]), guest_output.template operator()<T>(a[2], 2));
                break;
            default:
                fn(pname, static_cast<unsigned>(a[1]), guest_output.template operator()<T>(a[2], 1));
                break;
            }
            return 0;
        });
    };
    indexed_state("glGetIntegeri_v", int{});
    indexed_state("glGetInteger64i_v", std::int64_t{});
    indexed_state("glGetBooleani_v", static_cast<unsigned char>(0));
    bind<void (*)(unsigned, unsigned, float*)>(
        gles, "glGetMultisamplefv", [guest_output](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), guest_output.template operator()<float>(a[2], 2));
            return 0;
        });
    const auto texture_level = [this, guest_output]<typename T>(const char* name, T) {
        bind<void (*)(unsigned, int, unsigned, T*)>(gles, name, [guest_output](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]), integer(a[1]), static_cast<unsigned>(a[2]),
               guest_output.template operator()<T>(a[3], 1));
            return 0;
        });
    };
    texture_level("glGetTexLevelParameteriv", int{});
    texture_level("glGetTexLevelParameterfv", float{});
    bind<void (*)(unsigned, int, int*, unsigned*)>(
        gles, "glGetAttachedShaders", [guest_output](auto fn, const auto& a) {
            const auto capacity = integer(a[1]);
            auto* count = guest_output.template operator()<int>(a[2], a[2] != 0);
            auto* shaders = guest_output.template operator()<unsigned>(a[3], std::max(capacity, 0));
            fn(static_cast<unsigned>(a[0]), capacity, count, shaders);
            return 0;
        });
    bind<void (*)(unsigned, unsigned, int*, int*)>(
        gles, "glGetShaderPrecisionFormat", [guest_output](auto fn, const auto& a) {
            auto* range = guest_output.template operator()<int>(a[2], 2);
            auto* precision = guest_output.template operator()<int>(a[3], 1);
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), range, precision);
            return 0;
        });
    bind<void (*)(unsigned, unsigned, unsigned, int, int*)>(
        gles, "glGetInternalformativ", [guest_output](auto fn, const auto& a) {
            const auto capacity = integer(a[3]);
            auto* values = guest_output.template operator()<int>(a[4], std::max(capacity, 0));
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), static_cast<unsigned>(a[2]), capacity, values);
            return 0;
        });
    const auto texture_count = [](unsigned pname) {
        return pname == 0x1004 || pname == 0x8b9d || pname == 0x8e46 ? 4 : 1; // Border, crop rectangle and swizzle.
    };
    const auto texture_query = [this, guest_output, texture_count]<typename T>(const char* name, T) {
        bind<void (*)(unsigned, unsigned, T*)>(gles, name, [guest_output, texture_count](auto fn, const auto& a) {
            const auto pname = static_cast<unsigned>(a[1]);
            fn(static_cast<unsigned>(a[0]), pname, guest_output.template operator()<T>(a[2], texture_count(pname)));
            return 0;
        });
    };
    texture_query("glGetTexParameteriv", int{});
    texture_query("glGetTexParameterfv", float{});
    bind<void (*)(unsigned, unsigned, const float*)>(
        gles, "glTexParameterfv", [this, texture_count](auto fn, const auto& a) {
            const auto pname = static_cast<unsigned>(a[1]);
            std::array<float, 4> values{};
            const auto bytes = texture_count(pname) * sizeof(float);
            std::memcpy(values.data(), readable(a[2], bytes), bytes);
            fn(static_cast<unsigned>(a[0]), pname, values.data());
            return 0;
        });

    const auto attribute_queries = [this, guest_output]<typename T>(const char* name, T) {
        bind<void (*)(unsigned, unsigned, T*)>(gles, name, [guest_output](auto fn, const auto& a) {
            const auto pname = static_cast<unsigned>(a[1]);
            const auto count = pname == 0x8626 ? 4 : 1; // GL_CURRENT_VERTEX_ATTRIB
            fn(static_cast<unsigned>(a[0]), pname, guest_output.template operator()<T>(a[2], count));
            return 0;
        });
    };
    attribute_queries("glGetVertexAttribiv", int{});
    attribute_queries("glGetVertexAttribfv", float{});
    attribute_queries("glGetVertexAttribIiv", int{});
    attribute_queries("glGetVertexAttribIuiv", unsigned{});
    const auto attribute_value = [this]<typename T>(const char* name, T) {
        bind<void (*)(unsigned, const T*)>(gles, name, [this](auto fn, const auto& a) {
            std::array<T, 4> values;
            std::memcpy(values.data(), readable(a[1], sizeof(values)), sizeof(values));
            fn(static_cast<unsigned>(a[0]), values.data());
            return 0;
        });
    };
    attribute_value("glVertexAttribI4iv", int{});
    attribute_value("glVertexAttribI4uiv", unsigned{});
    const auto clear_buffer = [this]<typename T>(const char* name, T) {
        bind<void (*)(unsigned, int, const T*)>(gles, name, [this](auto fn, const auto& a) {
            const auto buffer = static_cast<unsigned>(a[0]);
            const auto count = buffer == 0x1800 ? 4 : 1; // GL_COLOR is a vector, depth and stencil are scalars.
            std::array<T, 4> values{};
            std::memcpy(values.data(), readable(a[2], count * sizeof(T)), count * sizeof(T));
            fn(buffer, integer(a[1]), values.data());
            return 0;
        });
    };
    clear_buffer("glClearBufferiv", int{});
    clear_buffer("glClearBufferuiv", unsigned{});
    clear_buffer("glClearBufferfv", float{});
    bindRegisters<void (*)(unsigned, int, float, int)>(
        gles, "glClearBufferfi", [](auto fn, const auto& a, const auto& fp) {
            fn(static_cast<unsigned>(a[0]), integer(a[1]), asFloat(fp[0]), integer(a[2]));
            return 0;
        });
    bind<void (*)(unsigned, unsigned, unsigned, int*)>(
        gles, "glGetFramebufferAttachmentParameteriv", [guest_output](auto fn, const auto& a) {
            auto* value = guest_output.template operator()<int>(a[3], 1);
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), static_cast<unsigned>(a[2]), value);
            return 0;
        });
    bind<void (*)(unsigned, unsigned, int*)>(
        gles, "glGetRenderbufferParameteriv", [guest_output](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), guest_output.template operator()<int>(a[2], 1));
            return 0;
        });
    const auto attachments = [this](int count, Address address) -> const unsigned* {
        if (count <= 0)
            return nullptr;
        if (Address(count) > max_buffer_upload / sizeof(unsigned) || address % alignof(unsigned))
            throw std::runtime_error("invalid GLES framebuffer attachment list");
        return reinterpret_cast<const unsigned*>(readable(address, Address(count) * sizeof(unsigned)));
    };
    bind<void (*)(unsigned, int, const unsigned*)>(
        gles, "glInvalidateFramebuffer", [attachments](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]), integer(a[1]), attachments(integer(a[1]), a[2]));
            return 0;
        });
    bind<void (*)(unsigned, int, const unsigned*, int, int, int, int)>(
        gles, "glInvalidateSubFramebuffer", [attachments](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]), integer(a[1]), attachments(integer(a[1]), a[2]),
               integer(a[3]), integer(a[4]), integer(a[5]), integer(a[6]));
            return 0;
        });

    const auto sampler_count = [](unsigned pname) { return pname == 0x1004 ? 4 : 1; }; // GL_TEXTURE_BORDER_COLOR
    const auto sampler_parameters = [this, sampler_count, guest_output]<typename T>(
        const char* set_name, const char* get_name, T) {
        bind<void (*)(unsigned, unsigned, const T*)>(gles, set_name, [this, sampler_count](auto fn, const auto& a) {
            const auto pname = static_cast<unsigned>(a[1]);
            std::array<T, 4> values{};
            const auto size = sampler_count(pname) * sizeof(T);
            std::memcpy(values.data(), readable(a[2], size), size);
            fn(static_cast<unsigned>(a[0]), pname, values.data());
            return 0;
        });
        bind<void (*)(unsigned, unsigned, T*)>(gles, get_name, [guest_output, sampler_count](auto fn, const auto& a) {
            const auto pname = static_cast<unsigned>(a[1]);
            fn(static_cast<unsigned>(a[0]), pname, guest_output.template operator()<T>(a[2], sampler_count(pname)));
            return 0;
        });
    };
    sampler_parameters("glSamplerParameteriv", "glGetSamplerParameteriv", int{});
    sampler_parameters("glSamplerParameterfv", "glGetSamplerParameterfv", float{});
    const auto query_result = [this, guest_output]<typename T>(const char* name, T) {
        bind<void (*)(unsigned, unsigned, T*)>(gles, name, [guest_output](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), guest_output.template operator()<T>(a[2], 1));
            return 0;
        });
    };
    for (const char* name : {"glGetQueryiv", "glGetQueryivEXT"})
        query_result(name, int{});
    for (const char* name : {"glGetQueryObjectuiv", "glGetQueryObjectuivEXT"})
        query_result(name, unsigned{});
    const auto shader_names = [this](Address address, int count) {
        if (count > 16384)
            throw std::runtime_error("too many GLES shader variable names");
        std::vector<std::string> names;
        if (count > 0) {
            const auto* data = readable(address, Address(count) * sizeof(Address));
            names.reserve(count);
            for (int i = 0; i < count; ++i) {
                Address pointer;
                std::memcpy(&pointer, data + i * sizeof(Address), sizeof(Address));
                names.push_back(core.readString(pointer, 4096));
            }
        }
        return names;
    };
    const auto name_pointers = [](const auto& names) {
        std::vector<const char*> pointers;
        pointers.reserve(names.size());
        for (const auto& name : names)
            pointers.push_back(name.c_str());
        return pointers;
    };
    bind<unsigned (*)(unsigned, int, const char* const*)>(
        gles, "glCreateShaderProgramv", [this, name_pointers](auto fn, const auto& a) {
            const int count = integer(a[1]);
            if (count > 256)
                throw std::runtime_error("too many GLES program source strings");
            std::vector<std::string> sources;
            if (count > 0) {
                const auto* addresses = readable(a[2], Address(count) * sizeof(Address));
                sources.reserve(count);
                Address total = 0;
                for (int i = 0; i < count; ++i) {
                    Address address;
                    std::memcpy(&address, addresses + i * sizeof(Address), sizeof(Address));
                    auto source = core.readString(address, static_cast<std::size_t>(max_shader_source - total + 1));
                    total += source.size();
                    if (total > max_shader_source)
                        throw std::runtime_error("GLES program source is too large");
                    sources.push_back(std::move(source));
                }
            }
            const auto pointers = name_pointers(sources);
            return fn(static_cast<unsigned>(a[0]), count, pointers.data());
        });
    bind<void (*)(unsigned, int, const char* const*, unsigned)>(
        gles, "glTransformFeedbackVaryings", [shader_names, name_pointers](auto fn, const auto& a) {
            const int count = integer(a[1]);
            const auto names = shader_names(a[2], count);
            const auto pointers = name_pointers(names);
            fn(static_cast<unsigned>(a[0]), count, pointers.data(), static_cast<unsigned>(a[3]));
            return 0;
        });
    bind<void (*)(unsigned, unsigned, int, int*, int*, unsigned*, char*)>(
        gles, "glGetTransformFeedbackVarying", [guest_output](auto fn, const auto& a) {
            const int capacity = integer(a[2]);
            auto* length = guest_output.template operator()<int>(a[3], a[3] != 0);
            auto* count = guest_output.template operator()<int>(a[4], 1);
            auto* type = guest_output.template operator()<unsigned>(a[5], 1);
            auto* name = guest_output.template operator()<char>(a[6], std::max(capacity, 0));
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), capacity, length, count, type, name);
            return 0;
        });
    bind<int (*)(unsigned, const char*)>(gles, "glGetFragDataLocation", [this](auto fn, const auto& a) {
        return resultInt(fn(static_cast<unsigned>(a[0]), core.readString(a[1], 4096).c_str()));
    });
    bind<unsigned (*)(unsigned, const char*)>(gles, "glGetUniformBlockIndex", [this](auto fn, const auto& a) {
        return fn(static_cast<unsigned>(a[0]), core.readString(a[1], 4096).c_str());
    });
    bind<void (*)(unsigned, unsigned, int, int*, char*)>(
        gles, "glGetActiveUniformBlockName", [guest_output](auto fn, const auto& a) {
            const auto capacity = integer(a[2]);
            auto* name = guest_output.template operator()<char>(a[4], std::max(capacity, 0));
            auto* length = guest_output.template operator()<int>(a[3], a[3] != 0);
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), capacity, length, name);
            return 0;
        });
    bind<void (*)(unsigned, unsigned, unsigned, int*)>(
        gles, "glGetActiveUniformBlockiv", [guest_output](auto fn, const auto& a) {
            const auto program = static_cast<unsigned>(a[0]), block = static_cast<unsigned>(a[1]);
            const auto pname = static_cast<unsigned>(a[2]);
            int count = 1;
            if (pname == 0x8a43) { // GL_UNIFORM_BLOCK_ACTIVE_UNIFORM_INDICES
                count = -1;
                fn(program, block, 0x8a42, &count); // GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS
                if (count <= 0)
                    return 0;
            }
            fn(program, block, pname, guest_output.template operator()<int>(a[3], count));
            return 0;
        });
    bind<void (*)(unsigned, int, const char* const*, unsigned*)>(
        gles, "glGetUniformIndices", [guest_output, shader_names, name_pointers](auto fn, const auto& a) {
            const auto program = static_cast<unsigned>(a[0]);
            const auto count = integer(a[1]);
            if (count <= 0) {
                fn(program, count, nullptr, nullptr);
                return 0;
            }
            auto* indices = guest_output.template operator()<unsigned>(a[3], count);
            const auto names = shader_names(a[2], count);
            const auto pointers = name_pointers(names);
            fn(program, count, pointers.data(), indices);
            return 0;
        });
    bind<void (*)(unsigned, int, const unsigned*, unsigned, int*)>(
        gles, "glGetActiveUniformsiv", [this, guest_output](auto fn, const auto& a) {
            const auto count = integer(a[1]);
            auto* values = guest_output.template operator()<int>(a[4], std::max(count, 0));
            std::vector<unsigned> indices(static_cast<std::size_t>(std::max(count, 0)));
            if (count > 0)
                std::memcpy(indices.data(), readable(a[2], Address(count) * sizeof(unsigned)), indices.size() * sizeof(unsigned));
            fn(static_cast<unsigned>(a[0]), count, indices.data(), static_cast<unsigned>(a[3]), values);
            return 0;
        });

    const auto uniformFloat = [this]<class... Float>(const char* name, void (*)(int, Float...)) {
        bindRegisters<void (*)(int, Float...)>(gles, name, [](auto fn, const auto& a, const auto& fp) {
            [&]<std::size_t... I>(std::index_sequence<I...>) {
                fn(integer(a[0]), asFloat(fp[I])...);
            }(std::index_sequence_for<Float...>{});
            return 0;
        });
    };
    const auto constant_attribute = [this]<class... Float>(const char* name, void (*)(unsigned, Float...)) {
        bindRegisters<void (*)(unsigned, Float...)>(gles, name, [](auto fn, const auto& a, const auto& fp) {
            [&]<std::size_t... I>(std::index_sequence<I...>) {
                fn(static_cast<unsigned>(a[0]), asFloat(fp[I])...);
            }(std::index_sequence_for<Float...>{});
            return 0;
        });
    };
    constant_attribute("glVertexAttrib1f", static_cast<void (*)(unsigned, float)>(nullptr));
    constant_attribute("glVertexAttrib2f", static_cast<void (*)(unsigned, float, float)>(nullptr));
    constant_attribute("glVertexAttrib3f", static_cast<void (*)(unsigned, float, float, float)>(nullptr));
    constant_attribute("glVertexAttrib4f", static_cast<void (*)(unsigned, float, float, float, float)>(nullptr));
    constexpr const char* attribute_vectors[] = {"glVertexAttrib1fv", "glVertexAttrib2fv", "glVertexAttrib3fv", "glVertexAttrib4fv"};
    for (std::size_t i = 0; i < std::size(attribute_vectors); ++i) {
        const auto bytes = (i + 1) * sizeof(float);
        bind<void (*)(unsigned, const float*)>(gles, attribute_vectors[i], [this, bytes](auto fn, const auto& a) {
            std::array<float, 4> values{};
            std::memcpy(values.data(), readable(a[1], bytes), bytes);
            fn(static_cast<unsigned>(a[0]), values.data());
            return 0;
        });
    }
    uniformFloat("glUniform1f", static_cast<void (*)(int, float)>(nullptr));
    uniformFloat("glUniform2f", static_cast<void (*)(int, float, float)>(nullptr));
    uniformFloat("glUniform3f", static_cast<void (*)(int, float, float, float)>(nullptr));
    uniformFloat("glUniform4f", static_cast<void (*)(int, float, float, float, float)>(nullptr));
    const auto uniforms = [this]<class T>(const auto& names, T*) {
        for (std::size_t i = 0; i < names.size(); ++i) {
            const Address stride = (i + 1) * sizeof(T);
            bind<void (*)(int, int, const T*)>(gles, names[i], [this, stride](auto fn, const auto& a) {
                const int count = integer(a[1]);
                if (count < 0 || static_cast<Address>(count) > max_buffer_upload / stride)
                    throw std::runtime_error("invalid uniform vector count");
                const auto* values = count ? readable(a[2], count * stride) : nullptr;
                fn(integer(a[0]), count, reinterpret_cast<const T*>(values));
                return 0;
            });
        }
    };
    uniforms(std::array{"glUniform1fv", "glUniform2fv", "glUniform3fv", "glUniform4fv"}, static_cast<float*>(nullptr));
    uniforms(std::array{"glUniform1iv", "glUniform2iv", "glUniform3iv", "glUniform4iv"}, static_cast<int*>(nullptr));
    uniforms(std::array{"glUniform1uiv", "glUniform2uiv", "glUniform3uiv", "glUniform4uiv"},
             static_cast<unsigned*>(nullptr));
    const auto program_scalars = [&scalar]<typename T>(const std::array<const char*, 4>& names, T) {
        scalar(names[0], static_cast<void (*)(unsigned, int, T)>(nullptr));
        scalar(names[1], static_cast<void (*)(unsigned, int, T, T)>(nullptr));
        scalar(names[2], static_cast<void (*)(unsigned, int, T, T, T)>(nullptr));
        scalar(names[3], static_cast<void (*)(unsigned, int, T, T, T, T)>(nullptr));
    };
    program_scalars({"glProgramUniform1i", "glProgramUniform2i", "glProgramUniform3i", "glProgramUniform4i"}, int{});
    program_scalars({"glProgramUniform1ui", "glProgramUniform2ui", "glProgramUniform3ui", "glProgramUniform4ui"}, unsigned{});
    const auto program_float = [this]<typename... Float>(const char* name, void (*)(unsigned, int, Float...)) {
        bindRegisters<void (*)(unsigned, int, Float...)>(gles, name, [](auto fn, const auto& a, const auto& fp) {
            [&]<std::size_t... I>(std::index_sequence<I...>) {
                fn(static_cast<unsigned>(a[0]), integer(a[1]), asFloat(fp[I])...);
            }(std::index_sequence_for<Float...>{});
            return 0;
        });
    };
    program_float("glProgramUniform1f", static_cast<void (*)(unsigned, int, float)>(nullptr));
    program_float("glProgramUniform2f", static_cast<void (*)(unsigned, int, float, float)>(nullptr));
    program_float("glProgramUniform3f", static_cast<void (*)(unsigned, int, float, float, float)>(nullptr));
    program_float("glProgramUniform4f", static_cast<void (*)(unsigned, int, float, float, float, float)>(nullptr));
    const auto program_vectors = [this]<typename T>(const std::array<const char*, 4>& names, T) {
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto width = (i + 1) * sizeof(T);
            bind<void (*)(unsigned, int, int, const T*)>(gles, names[i], [this, width](auto fn, const auto& a) {
                const auto count = integer(a[2]);
                if (count > 0 && Address(count) > max_buffer_upload / width)
                    throw std::runtime_error("invalid GLES program uniform vector count");
                const auto* values = count > 0 ? readable(a[3], Address(count) * width) : nullptr;
                fn(static_cast<unsigned>(a[0]), integer(a[1]), count, reinterpret_cast<const T*>(values));
                return 0;
            });
        }
    };
    program_vectors({"glProgramUniform1iv", "glProgramUniform2iv", "glProgramUniform3iv", "glProgramUniform4iv"}, int{});
    program_vectors({"glProgramUniform1uiv", "glProgramUniform2uiv", "glProgramUniform3uiv", "glProgramUniform4uiv"}, unsigned{});
    program_vectors({"glProgramUniform1fv", "glProgramUniform2fv", "glProgramUniform3fv", "glProgramUniform4fv"}, float{});

    struct MatrixEntry { const char* name; const char* pipeline_name; Address elements; };
    constexpr MatrixEntry matrices[] = {
        {"glUniformMatrix2fv", "glProgramUniformMatrix2fv", 4}, {"glUniformMatrix3fv", "glProgramUniformMatrix3fv", 9}, {"glUniformMatrix4fv", "glProgramUniformMatrix4fv", 16},
        {"glUniformMatrix2x3fv", "glProgramUniformMatrix2x3fv", 6}, {"glUniformMatrix3x2fv", "glProgramUniformMatrix3x2fv", 6},
        {"glUniformMatrix2x4fv", "glProgramUniformMatrix2x4fv", 8}, {"glUniformMatrix4x2fv", "glProgramUniformMatrix4x2fv", 8},
        {"glUniformMatrix3x4fv", "glProgramUniformMatrix3x4fv", 12}, {"glUniformMatrix4x3fv", "glProgramUniformMatrix4x3fv", 12},
    };
    for (const auto& entry : matrices) {
        const auto bytes = sizeof(float) * entry.elements;
        bind<void (*)(int, int, unsigned char, const float*)>(gles, entry.name, [this, bytes](auto fn, const auto& a) {
            const int count = integer(a[1]);
            if (count < 0 || static_cast<Address>(count) > max_buffer_upload / bytes)
                throw std::runtime_error("invalid uniform matrix count");
            const auto* values = count ? readable(a[3], count * bytes) : nullptr;
            fn(integer(a[0]), count, static_cast<unsigned char>(a[2]), reinterpret_cast<const float*>(values));
            return 0;
        });
        bind<void (*)(unsigned, int, int, unsigned char, const float*)>(
            gles, entry.pipeline_name, [this, bytes](auto fn, const auto& a) {
                const auto count = integer(a[2]);
                if (count > 0 && Address(count) > max_buffer_upload / bytes)
                    throw std::runtime_error("invalid GLES program uniform matrix count");
                const auto* values = count > 0 ? readable(a[4], Address(count) * bytes) : nullptr;
                fn(static_cast<unsigned>(a[0]), integer(a[1]), count, static_cast<unsigned char>(a[3]),
                   reinterpret_cast<const float*>(values));
                return 0;
            });
    }

    for (const char* name : {"glGenBuffers", "glGenTextures", "glGenFramebuffers", "glGenRenderbuffers",
                             "glGenVertexArrays", "glGenVertexArraysOES", "glGenSamplers",
                             "glGenQueries", "glGenQueriesEXT", "glGenTransformFeedbacks", "glGenProgramPipelines"})
        bind<void (*)(int, unsigned*)>(gles, name, [this](auto fn, const auto& a) {
            const int count = integer(a[0]);
            if (count < 0 || static_cast<Address>(count) > max_buffer_upload / sizeof(unsigned))
                throw std::runtime_error("invalid GLES object name count");
            auto* output = count ? memory.writable(a[1], count * sizeof(unsigned)) : nullptr;
            if (count && !output)
                throw std::runtime_error("invalid guest GLES object name array");
            fn(count, reinterpret_cast<unsigned*>(output));
            return 0;
        });
    for (const char* name : {"glDeleteBuffers", "glDeleteTextures", "glDeleteFramebuffers", "glDeleteRenderbuffers",
                             "glDeleteVertexArrays", "glDeleteVertexArraysOES", "glDeleteSamplers",
                             "glDeleteQueries", "glDeleteQueriesEXT", "glDeleteTransformFeedbacks", "glDeleteProgramPipelines"}) {
        const bool buffers = std::string_view(name) == "glDeleteBuffers";
        const bool arrays = std::string_view(name).starts_with("glDeleteVertexArrays");
        const bool framebuffers = std::string_view(name) == "glDeleteFramebuffers";
        bind<void (*)(int, const unsigned*)>(gles, name, [this, buffers, arrays, framebuffers](auto fn, const auto& a) {
            const int count = integer(a[0]);
            if (count < 0 || static_cast<Address>(count) > max_buffer_upload / sizeof(unsigned))
                throw std::runtime_error("invalid GLES object name count");
            const auto* names = count ? reinterpret_cast<const unsigned*>(readable(a[1], count * sizeof(unsigned))) : nullptr;
            if (buffers && count) {
                discardBufferMappings(current_context, std::span(names, count));
                if (const auto state = pixel_store.find(current_context); state != pixel_store.end()) {
                    if (std::find(names, names + count, state->second.pack.buffer) != names + count)
                        state->second.pack.buffer = 0;
                    if (std::find(names, names + count, state->second.unpack.buffer) != names + count)
                        state->second.unpack.buffer = 0;
                }
            }
            if (framebuffers && count && !offscreen.empty()) {
                int draw = 0, read = 0;
                get_integer(0x8ca6, &draw);
                get_integer(0x8caa, &read);
                fn(count, names);
                if (draw && std::find(names, names + count, static_cast<unsigned>(draw)) != names + count)
                    bindGuestFramebuffer(0x8ca9, 0);
                if (read && std::find(names, names + count, static_cast<unsigned>(read)) != names + count)
                    bindGuestFramebuffer(0x8ca8, 0);
            } else {
                fn(count, names);
            }
            if (arrays && count) {
                const auto state = client_vertices.find(current_context);
                if (state != client_vertices.end() && state->second.vao &&
                    std::find(names, names + count, state->second.vao) != names + count) {
                    int vao = 0;
                    get_integer(0x85b5, &vao);
                    state->second.vao = static_cast<unsigned>(vao);
                }
            }
            return 0;
        });
    }
    bind<void (*)(unsigned, std::ptrdiff_t, const void*, unsigned)>(gles, "glBufferData", [this](auto fn, const auto& a) {
        if (a[1] > max_buffer_upload)
            throw std::runtime_error("invalid buffer allocation size");
        const auto* data = a[1] && a[2] ? readable(a[2], a[1]) : nullptr;
        const auto target = static_cast<unsigned>(a[0]);
        if (!buffer_mappings.empty()) {
            const auto name = boundBuffer(target);
            if (name)
                discardBufferMappings(current_context, std::span(&name, 1));
        }
        fn(target, static_cast<std::ptrdiff_t>(a[1]), data, static_cast<unsigned>(a[3]));
        return 0;
    });
    bind<void (*)(unsigned, std::ptrdiff_t, std::ptrdiff_t, const void*)>(gles, "glBufferSubData", [this](auto fn, const auto& a) {
        if (a[1] > max_buffer_upload || a[2] > max_buffer_upload - a[1])
            throw std::runtime_error("invalid buffer upload range");
        const auto* data = a[2] ? readable(a[3], a[2]) : nullptr;
        fn(static_cast<unsigned>(a[0]), static_cast<std::ptrdiff_t>(a[1]), static_cast<std::ptrdiff_t>(a[2]), data);
        return 0;
    });
}

void GraphicsBridge::recordClientAttribute(unsigned index, Address pointer, bool integer) {
    if (!current_context || !pointer)
        return;
    auto& state = client_vertices[current_context];
    if (state.vao)
        return;
    int limit = 0;
    get_integer(0x8869, &limit); // GL_MAX_VERTEX_ATTRIBS
    if (index >= static_cast<unsigned>(limit))
        return;
    state.uses_integer_attributes |= integer;
    if (std::find(state.candidates.begin(), state.candidates.end(), index) == state.candidates.end())
        state.candidates.push_back(index);
}

std::vector<GraphicsBridge::ClientAttribute> GraphicsBridge::clientAttributes() {
    const auto state = client_vertices.find(current_context);
    if (state == client_vertices.end() || state->second.vao || state->second.candidates.empty())
        return {};
    using GetAttrib = void (*)(unsigned, unsigned, int*);
    using GetPointer = void (*)(unsigned, unsigned, void**);
    const auto get = reinterpret_cast<GetAttrib>(nativeSymbol(gles, "glGetVertexAttribiv"));
    const auto get_pointer = reinterpret_cast<GetPointer>(nativeSymbol(gles, "glGetVertexAttribPointerv"));
    if (!get || !get_pointer)
        throw std::runtime_error("GLES driver cannot query client vertex arrays");
    std::vector<ClientAttribute> attributes;
    for (const auto index : state->second.candidates) {
        const auto query = [get, index](unsigned pname) {
            int value = 0;
            get(index, pname, &value);
            return value;
        };
        if (!query(0x8622) || query(0x889f)) // ENABLED, ARRAY_BUFFER_BINDING
            continue;
        void* pointer = nullptr;
        get_pointer(index, 0x8645, &pointer);
        if (!pointer)
            continue; // The native driver handles an unset attribute.
        const auto type = static_cast<unsigned>(query(0x8625));
        const auto components = query(0x8623);
        Address size = 0;
        switch (type) {
        case 0x1400: case 0x1401: size = components; break;
        case 0x1402: case 0x1403: case 0x140b: case 0x8d61: size = components * 2; break;
        case 0x1404: case 0x1405: case 0x1406: case 0x140c: size = components * 4; break;
        case 0x8368: case 0x8d9f: size = 4; break;
        }
        if (!size)
            throw std::runtime_error("unsupported GLES client vertex type");
        const auto stride = query(0x8624);
        const auto divisor = state->second.uses_divisors ? static_cast<unsigned>(query(0x88fe)) : 0u;
        const bool integer = state->second.uses_integer_attributes && query(0x88fd); // ARRAY_INTEGER
        attributes.push_back({index, type, divisor, components, stride,
                              static_cast<unsigned char>(query(0x886a)), integer, reinterpret_cast<Address>(pointer), size});
    }
    return attributes;
}

Address GraphicsBridge::lastVertex(int count, unsigned type, const std::byte* data) const {
    const unsigned size = type == 0x1401 ? 1 : type == 0x1403 ? 2 : 4;
    const auto version = reinterpret_cast<const char* (*)(unsigned)>(nativeSymbol(gles, "glGetString"))(0x1f02);
    const auto enabled = reinterpret_cast<unsigned char (*)(unsigned)>(nativeSymbol(gles, "glIsEnabled"));
    const bool restart = version && std::string_view(version).starts_with("OpenGL ES 3") && enabled(0x8d69);
    const auto restart_index = (Address(1) << (size * 8)) - 1;
    Address last = 0;
    for (int i = 0; i < count; ++i) {
        std::uint32_t index = 0;
        std::memcpy(&index, data + Address(i) * size, size);
        if (!restart || index != restart_index)
            last = std::max(last, Address(index));
    }
    return last;
}

void GraphicsBridge::drawFromArrays(Address last, int instances, const std::vector<ClientAttribute>& attributes,
                                    const std::function<void()>& draw) {
    if (instances <= 0 || attributes.empty()) {
        draw();
        return;
    }

    // Resolve every range before installing a host pointer in the driver.
    std::vector<const void*> pointers;
    pointers.reserve(attributes.size());
    for (const auto& a : attributes) {
        const auto stride = a.stride ? Address(a.stride) : a.size;
        const auto index = a.divisor ? Address(instances - 1) / a.divisor : last;
        if (index > (max_buffer_upload - a.size) / stride)
            throw std::runtime_error("invalid GLES client vertex range");
        pointers.push_back(readable(a.address, index * stride + a.size));
    }
    const auto bind_buffer = reinterpret_cast<void (*)(unsigned, unsigned)>(nativeSymbol(gles, "glBindBuffer"));
    const auto set_pointer = reinterpret_cast<void (*)(unsigned, int, unsigned, unsigned char, int, const void*)>(
        nativeSymbol(gles, "glVertexAttribPointer"));
    const auto previous_buffer = boundBuffer(0x8892);
    const auto set_integer_pointer = reinterpret_cast<void (*)(unsigned, int, unsigned, int, const void*)>(
        nativeSymbol(gles, "glVertexAttribIPointer"));
    const auto set = [set_pointer, set_integer_pointer](const ClientAttribute& a, const void* pointer) {
        if (a.integer)
            set_integer_pointer(a.index, a.components, a.type, a.stride, pointer);
        else
            set_pointer(a.index, a.components, a.type, a.normalized, a.stride, pointer);
    };

    bind_buffer(0x8892, 0);
    for (std::size_t i = 0; i < attributes.size(); ++i)
        set(attributes[i], pointers[i]);
    draw();
    for (const auto& a : attributes)
        set(a, reinterpret_cast<const void*>(a.address));
    bind_buffer(0x8892, previous_buffer);
}

void GraphicsBridge::drawElements(int count, unsigned type, Address address, int instances,
                                  const std::function<void(const void*)>& draw) {
    constexpr unsigned element_buffer = 0x8893;
    const auto buffer = boundBuffer(element_buffer);
    if (buffer && address > max_buffer_upload)
        throw std::runtime_error("invalid GLES index buffer offset");

    const auto offset = buffer ? reinterpret_cast<const void*>(address) : nullptr;
    const Address element_size = type == 0x1401 ? 1 : type == 0x1403 ? 2 : type == 0x1405 ? 4 : 0;
    if (count <= 0 || instances <= 0 || !element_size) {
        draw(offset);
        return;
    }
    const auto attributes = clientAttributes();
    const bool needs_indices = std::any_of(attributes.begin(), attributes.end(),
                                           [](const auto& a) { return !a.divisor; });
    Address last = 0;
    const auto size = Address(count) * element_size;
    if (!buffer) {
        if (size > max_buffer_upload)
            throw std::runtime_error("invalid GLES client index range");
        const auto* data = readable(address, size);
        if (needs_indices)
            last = lastVertex(count, type, data);
        drawFromArrays(last, instances, attributes, [&] { draw(data); });
        return;
    }

    if (needs_indices) {
        using Map = void* (*)(unsigned, std::ptrdiff_t, std::ptrdiff_t, unsigned);
        using Unmap = unsigned char (*)(unsigned);
        auto map = reinterpret_cast<Map>(nativeSymbol(gles, "glMapBufferRange"));
        auto unmap = reinterpret_cast<Unmap>(nativeSymbol(gles, "glUnmapBuffer"));
        if (!map) map = reinterpret_cast<Map>(nativeSymbol(gles, "glMapBufferRangeEXT"));
        if (!unmap) unmap = reinterpret_cast<Unmap>(nativeSymbol(gles, "glUnmapBufferOES"));
        if (!map || !unmap || size > max_buffer_upload - address)
            throw std::runtime_error("cannot read GLES index buffer for client vertex arrays");
        const auto* data = static_cast<const std::byte*>(map(element_buffer, address, size, 1)); // GL_MAP_READ_BIT
        if (!data)
            return; // The native driver has set a GL error.
        last = lastVertex(count, type, data);
        if (!unmap(element_buffer))
            throw std::runtime_error("GLES index buffer contents were lost");
    }
    drawFromArrays(last, instances, attributes, [&] { draw(offset); });
}

void GraphicsBridge::bindVertexArrays() {
    for (const char* name : {"glBindVertexArray", "glBindVertexArrayOES"})
        bind<void (*)(unsigned)>(gles, name, [this](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]));
            if (current_context) {
                int vao = 0;
                get_integer(0x85b5, &vao); // GL_VERTEX_ARRAY_BINDING
                client_vertices[current_context].vao = static_cast<unsigned>(vao);
            }
            return 0;
        });
    for (const char* name : {"glVertexAttribDivisor", "glVertexAttribDivisorANGLE", "glVertexAttribDivisorEXT"})
        bind<void (*)(unsigned, unsigned)>(gles, name, [this](auto fn, const auto& a) {
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]));
            if (current_context)
                client_vertices[current_context].uses_divisors = true;
            return 0;
        });

    bind<void (*)(unsigned, int, unsigned, unsigned char, int, const void*)>(
        gles, "glVertexAttribPointer", [this](auto fn, const auto& a) {
            const auto buffer = boundBuffer(0x8892);
            if (buffer && a[5] > max_buffer_upload)
                throw std::runtime_error("invalid GLES vertex buffer offset");
            const auto index = static_cast<unsigned>(a[0]);
            // GLES stores the pointer as state. Only the draw calls give the driver host addresses to read.
            fn(index, integer(a[1]), static_cast<unsigned>(a[2]), static_cast<unsigned char>(a[3]),
               integer(a[4]), reinterpret_cast<const void*>(a[5]));
            if (!buffer)
                recordClientAttribute(index, a[5], false);
            return 0;
        });
    bind<void (*)(unsigned, int, unsigned, int, const void*)>(
        gles, "glVertexAttribIPointer", [this](auto fn, const auto& a) {
            const auto buffer = boundBuffer(0x8892);
            if (buffer && a[4] > max_buffer_upload)
                throw std::runtime_error("invalid GLES integer vertex buffer offset");
            const auto index = static_cast<unsigned>(a[0]);
            fn(index, integer(a[1]), static_cast<unsigned>(a[2]), integer(a[3]), reinterpret_cast<const void*>(a[4]));
            if (!buffer)
                recordClientAttribute(index, a[4], true);
            return 0;
        });
    bind<void (*)(unsigned, unsigned, void**)>(gles, "glGetVertexAttribPointerv", [this](auto fn, const auto& a) {
        void* pointer = nullptr;
        fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), &pointer);
        if (!memory.write(a[2], reinterpret_cast<Address>(pointer)))
            throw std::runtime_error("invalid GLES vertex pointer result");
        return 0;
    });
    bind<void (*)(unsigned, int, int)>(gles, "glDrawArrays", [this](auto fn, const auto& a) {
        const auto first = integer(a[1]), count = integer(a[2]);
        const auto draw = [&] { fn(static_cast<unsigned>(a[0]), first, count); };
        if (first >= 0 && count > 0)
            drawFromArrays(Address(first) + count - 1, 1, clientAttributes(), draw);
        else
            draw();
        return 0;
    });
    for (const char* name : {"glDrawArraysInstanced", "glDrawArraysInstancedANGLE", "glDrawArraysInstancedEXT"})
        bind<void (*)(unsigned, int, int, int)>(gles, name, [this](auto fn, const auto& a) {
            const auto first = integer(a[1]), count = integer(a[2]), instances = integer(a[3]);
            const auto draw = [&] { fn(static_cast<unsigned>(a[0]), first, count, instances); };
            if (first >= 0 && count > 0 && instances > 0)
                drawFromArrays(Address(first) + count - 1, instances, clientAttributes(), draw);
            else
                draw();
            return 0;
        });
    bind<void (*)(unsigned, int, unsigned, const void*)>(gles, "glDrawElements", [this](auto fn, const auto& a) {
        const auto count = integer(a[1]);
        const auto type = static_cast<unsigned>(a[2]);
        drawElements(count, type, a[3], 1, [&](const void* indices) {
            fn(static_cast<unsigned>(a[0]), count, type, indices);
        });
        return 0;
    });
    for (const char* name : {"glDrawElementsInstanced", "glDrawElementsInstancedANGLE", "glDrawElementsInstancedEXT"})
        bind<void (*)(unsigned, int, unsigned, const void*, int)>(gles, name, [this](auto fn, const auto& a) {
            const auto count = integer(a[1]), instances = integer(a[4]);
            const auto type = static_cast<unsigned>(a[2]);
            drawElements(count, type, a[3], instances, [&](const void* indices) {
                fn(static_cast<unsigned>(a[0]), count, type, indices, instances);
            });
            return 0;
        });
    bind<void (*)(unsigned, unsigned, unsigned, int, unsigned, const void*)>(
        gles, "glDrawRangeElements", [this](auto fn, const auto& a) {
            const auto count = integer(a[3]);
            const auto type = static_cast<unsigned>(a[4]);
            drawElements(count, type, a[5], 1, [&](const void* indices) {
                fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), static_cast<unsigned>(a[2]),
                   count, type, indices);
            });
            return 0;
        });
}

Address GraphicsBridge::bufferShareGroup(Address context) const {
    return context ? objects[context - first_object].share_group : 0;
}

void GraphicsBridge::discardBufferMappings(Address context, std::span<const unsigned> names) {
    const auto group = bufferShareGroup(context);
    std::erase_if(buffer_mappings, [&](const auto& mapping) {
        const bool matches = names.empty() ? mapping.context == context :
                             mapping.share_group == group && std::find(names.begin(), names.end(), mapping.name) != names.end();
        if (!matches)
            return false;
        memory.unmapExternal(mapping.guest);
        return true;
    });
}

unsigned GraphicsBridge::boundBuffer(unsigned target) const {
    unsigned pname;
    switch (target) {
    case 0x8892: pname = gl_array_buffer_binding; break;
    case 0x8893: pname = gl_element_array_buffer_binding; break;
    case gl_pixel_pack_buffer: pname = 0x88ed; break;
    case gl_pixel_unpack_buffer: pname = 0x88ef; break;
    case 0x8f36: case 0x8f37: pname = target; break; // copy read/write
    case 0x8a11: pname = 0x8a28; break; // uniform buffer
    case 0x8c8e: pname = 0x8c8f; break; // transform feedback
    case 0x90d2: pname = 0x90d3; break; // shader storage
    case 0x90ee: pname = 0x90ef; break; // dispatch indirect
    case 0x8f3f: pname = 0x8f43; break; // draw indirect
    default: return 0;
    }
    int name = 0;
    if (get_integer)
        get_integer(pname, &name);
    return static_cast<unsigned>(name);
}

Address GraphicsBridge::borrowBuffer(std::byte* data, std::size_t size, unsigned permissions, unsigned name) {
    const auto guest = memory.mapExternal({data, size}, permissions);
    try {
        buffer_mappings.push_back({current_context, bufferShareGroup(current_context), guest, name});
    } catch (...) {
        memory.unmapExternal(guest);
        throw;
    }
    return guest;
}

void GraphicsBridge::bindBufferMapping() {
    using Unmap = unsigned char (*)(unsigned);
    using GetParameter = void (*)(unsigned, unsigned, int*);
    const auto unmap_oes = reinterpret_cast<Unmap>(nativeSymbol(gles, "glUnmapBufferOES"));
    const auto unmap_core = reinterpret_cast<Unmap>(nativeSymbol(gles, "glUnmapBuffer"));
    const auto parameter = reinterpret_cast<GetParameter>(nativeSymbol(gles, "glGetBufferParameteriv"));
    if (unmap_oes && parameter) {
        bind<void* (*)(unsigned, unsigned)>(gles, "glMapBufferOES", [this, unmap_oes, parameter](auto fn, const auto& a) {
            const auto target = static_cast<unsigned>(a[0]);
            const auto name = boundBuffer(target);
            auto* data = static_cast<std::byte*>(fn(target, static_cast<unsigned>(a[1])));
            if (!data)
                return Address{0};
            int size = 0;
            parameter(target, 0x8764, &size); // GL_BUFFER_SIZE
            if (size <= 0 || static_cast<Address>(size) > max_buffer_upload || !name) {
                unmap_oes(target);
                return Address{0};
            }
            try {
                return borrowBuffer(data, static_cast<std::size_t>(size), PF_W, name);
            } catch (...) {
                unmap_oes(target);
                throw;
            }
        });
    }
    if (unmap_core) {
        bind<void* (*)(unsigned, std::ptrdiff_t, std::ptrdiff_t, unsigned)>(
            gles, "glMapBufferRange", [this, unmap_core](auto fn, const auto& a) {
                if (a[1] > max_buffer_upload || a[2] > max_buffer_upload - a[1])
                    throw std::runtime_error("invalid GLES mapping range");
                const auto target = static_cast<unsigned>(a[0]);
                const auto name = boundBuffer(target);
                const auto flags = static_cast<unsigned>(a[3]);
                auto* data = static_cast<std::byte*>(fn(target, a[1], a[2], flags));
                if (!data)
                    return Address{0};
                const unsigned permissions = ((flags & 1) ? PF_R : 0) | ((flags & 2) ? PF_W : 0);
                if (!permissions || !a[2] || !name) {
                    unmap_core(target);
                    return Address{0};
                }
                try {
                    return borrowBuffer(data, a[2], permissions, name);
                } catch (...) {
                    unmap_core(target);
                    throw;
                }
            });
    }
    const auto buffer_parameter = [this]<typename T>(const char* name, T) {
        bind<void (*)(unsigned, unsigned, T*)>(gles, name, [this](auto fn, const auto& a) {
            const auto existing = memory.read<T>(a[2]);
            auto* output = memory.writable(a[2], sizeof(T));
            if (!output)
                throw std::runtime_error("invalid GLES buffer parameter output");
            auto value = existing.value_or(0);
            fn(static_cast<unsigned>(a[0]), static_cast<unsigned>(a[1]), &value);
            std::memcpy(output, &value, sizeof(value));
            return 0;
        });
    };
    buffer_parameter("glGetBufferParameteriv", int{});
    buffer_parameter("glGetBufferParameteri64v", std::int64_t{});
    for (const char* name : {"glGetBufferPointerv", "glGetBufferPointervOES"})
        bind<void (*)(unsigned, unsigned, void**)>(gles, name, [this](auto fn, const auto& a) {
            const auto target = static_cast<unsigned>(a[0]);
            std::byte unchanged;
            void* native = &unchanged;
            fn(target, static_cast<unsigned>(a[1]), &native);
            if (native == &unchanged)
                return 0; // A rejected query leaves the result untouched.
            Address guest = 0;
            if (native) {
                const auto group = bufferShareGroup(current_context);
                const auto buffer = boundBuffer(target);
                const auto mapping = std::find_if(buffer_mappings.begin(), buffer_mappings.end(),
                    [group, buffer](const auto& entry) { return entry.share_group == group && entry.name == buffer; });
                if (mapping != buffer_mappings.end())
                    guest = mapping->guest;
            }
            if (!memory.write(a[2], guest))
                throw std::runtime_error("invalid GLES buffer pointer output");
            return 0;
        });
    bind<void (*)(unsigned, std::ptrdiff_t, std::ptrdiff_t)>(gles, "glFlushMappedBufferRange", [](auto fn, const auto& a) {
        fn(static_cast<unsigned>(a[0]), std::bit_cast<std::int64_t>(a[1]), std::bit_cast<std::int64_t>(a[2]));
        return 0;
    });
    for (const char* name : {"glUnmapBuffer", "glUnmapBufferOES"})
        bind<Unmap>(gles, name, [this](auto fn, const auto& a) {
            const auto target = static_cast<unsigned>(a[0]);
            const auto name = boundBuffer(target);
            if (name)
                discardBufferMappings(current_context, std::span(&name, 1));
            return fn(target);
        });
}

Address GraphicsBridge::stackArgument(Address stack, unsigned index) const {
    // AAPCS64 places integer and pointer arguments after x0-x7 in eight-byte stack slots.
    const auto value = memory.read<Address>(stack + index * sizeof(Address));
    if (!value)
        throw std::runtime_error("invalid ARM64 graphics argument on the stack");
    return *value;
}

Address GraphicsBridge::pixelBytes(const PixelTransfer& state, unsigned alignment_name, int width, int height, int depth,
                                   unsigned format, unsigned type, bool volume) const {
    if (width < 0 || width > 8192 || height < 0 || height > 8192 || depth < 0 || depth > 8192)
        throw std::runtime_error("invalid GLES pixel transfer dimensions");
    if (!width || !height || !depth)
        return 0;

    int alignment = 0;
    if (get_integer)
        get_integer(alignment_name, &alignment);
    const auto texel = texelBytes(format, type);
    if (!texel || (alignment != 1 && alignment != 2 && alignment != 4 && alignment != 8)) {
        char detail[120];
        std::snprintf(detail, sizeof(detail), "unsupported GLES pixel transfer (format 0x%x, type 0x%x, alignment %d)",
                      format, type, alignment);
        throw std::runtime_error(detail);
    }

    // Bound layout values before multiplying, even when the image itself is small.
    constexpr int max_layout_value = 1 << 20;
    if (state.row_length > max_layout_value || state.skip_rows > max_layout_value || state.skip_pixels > max_layout_value ||
        (volume && (state.image_height > max_layout_value || state.skip_images > max_layout_value)))
        throw std::runtime_error("GLES pixel transfer layout exceeds bridge limits");

    const auto row = Address(state.row_length ? state.row_length : width) * texel;
    const auto stride = (row + alignment - 1) & ~Address(alignment - 1);
    const auto rows_per_image = volume && state.image_height ? state.image_height : height;
    const auto last_image = volume ? Address(state.skip_images) + depth - 1 : 0;
    const auto last_row = last_image * rows_per_image + state.skip_rows + height - 1;
    const auto tail = (Address(state.skip_pixels) + width) * texel;
    if (tail > max_buffer_upload || last_row > (max_buffer_upload - tail) / stride)
        throw std::runtime_error("GLES pixel transfer size exceeds bridge limits");
    return last_row * stride + tail;
}

const void* GraphicsBridge::texturePixels(Address address, int width, int height, int depth, unsigned format,
                                          unsigned type, bool allocation, bool volume) {
    const auto& unpack = pixel_store[current_context].unpack;
    if (allocation && !address && !unpack.buffer)
        return nullptr; // ANGLE validates a storage allocation with no source pixels.
    const auto bytes = pixelBytes(unpack, gl_unpack_alignment, width, height, depth, format, type, volume);
    if (unpack.buffer) {
        if (address > max_buffer_upload - bytes)
            throw std::runtime_error("invalid GLES pixel unpack buffer offset");
        return reinterpret_cast<const void*>(address);
    }
    return bytes ? readable(address, bytes) : nullptr;
}

const void* GraphicsBridge::compressedTexturePixels(Address address, int size, bool allocation) const {
    if (size < 0 || static_cast<Address>(size) > max_buffer_upload)
        throw std::runtime_error("invalid compressed texture size");
    const auto state = pixel_store.find(current_context);
    if (state != pixel_store.end() && state->second.unpack.buffer) {
        if (address > max_buffer_upload - static_cast<Address>(size))
            throw std::runtime_error("invalid GLES compressed unpack buffer offset");
        return reinterpret_cast<const void*>(address);
    }
    return size && (address || !allocation) ? readable(address, size) : nullptr;
}

void GraphicsBridge::bindTextures() {
    bind<void (*)(unsigned, int, unsigned, int, int, int, int, const void*)>(
        gles, "glCompressedTexImage2D", [this](auto fn, const auto& a) {
            const auto size = integer(a[6]);
            fn(static_cast<unsigned>(a[0]), integer(a[1]), static_cast<unsigned>(a[2]),
               integer(a[3]), integer(a[4]), integer(a[5]), size, compressedTexturePixels(a[7], size, true));
            return 0;
        });

    using CompressedSubImage2D = void (*)(unsigned, int, int, int, int, int, unsigned, int, const void*);
    bindStack<CompressedSubImage2D>(gles, "glCompressedTexSubImage2D", [this](auto fn, const auto& a, Address stack) {
        const auto size = integer(a[7]);
        fn(static_cast<unsigned>(a[0]), integer(a[1]), integer(a[2]), integer(a[3]), integer(a[4]), integer(a[5]),
           static_cast<unsigned>(a[6]), size, compressedTexturePixels(stackArgument(stack, 0), size, false));
        return 0;
    });

    using CompressedImage3D = void (*)(unsigned, int, unsigned, int, int, int, int, int, const void*);
    for (const char* name : {"glCompressedTexImage3D", "glCompressedTexImage3DOES"})
        bindStack<CompressedImage3D>(gles, name, [this](auto fn, const auto& a, Address stack) {
            const auto size = integer(a[7]);
            fn(static_cast<unsigned>(a[0]), integer(a[1]), static_cast<unsigned>(a[2]), integer(a[3]),
               integer(a[4]), integer(a[5]), integer(a[6]), size, compressedTexturePixels(stackArgument(stack, 0), size, true));
            return 0;
        });

    using CompressedSubImage3D = void (*)(unsigned, int, int, int, int, int, int, int, unsigned, int, const void*);
    for (const char* name : {"glCompressedTexSubImage3D", "glCompressedTexSubImage3DOES"})
        bindStack<CompressedSubImage3D>(gles, name, [this](auto fn, const auto& a, Address stack) {
            const auto format = static_cast<unsigned>(stackArgument(stack, 0));
            const auto size = integer(stackArgument(stack, 1));
            fn(static_cast<unsigned>(a[0]), integer(a[1]), integer(a[2]), integer(a[3]), integer(a[4]),
               integer(a[5]), integer(a[6]), integer(a[7]), format, size,
               compressedTexturePixels(stackArgument(stack, 2), size, false));
            return 0;
        });
    using TexImage = void (*)(unsigned, int, int, int, int, int, unsigned, unsigned, const void*);
    bindStack<TexImage>(gles, "glTexImage2D", [this](auto fn, const auto& a, Address stack) {
        if (!current_context)
            return 0;
        const int width = integer(a[3]), height = integer(a[4]);
        const auto format = static_cast<unsigned>(a[6]), type = static_cast<unsigned>(a[7]);
        const auto* pixels = texturePixels(stackArgument(stack, 0), width, height, 1, format, type, true, false);
        fn(static_cast<unsigned>(a[0]), integer(a[1]), integer(a[2]), width, height, integer(a[5]), format, type, pixels);
        return 0;
    });
    using TexSubImage = void (*)(unsigned, int, int, int, int, int, unsigned, unsigned, const void*);
    bindStack<TexSubImage>(gles, "glTexSubImage2D", [this](auto fn, const auto& a, Address stack) {
        if (!current_context)
            return 0;
        const int width = integer(a[4]), height = integer(a[5]);
        const auto format = static_cast<unsigned>(a[6]), type = static_cast<unsigned>(a[7]);
        const auto* pixels = texturePixels(stackArgument(stack, 0), width, height, 1, format, type, false, false);
        fn(static_cast<unsigned>(a[0]), integer(a[1]), integer(a[2]), integer(a[3]), width, height, format, type, pixels);
        return 0;
    });
    using TexImage3D = void (*)(unsigned, int, int, int, int, int, int, unsigned, unsigned, const void*);
    bindStack<TexImage3D>(gles, "glTexImage3D", [this](auto fn, const auto& a, Address stack) {
        if (!current_context)
            return 0;
        const int width = integer(a[3]), height = integer(a[4]), depth = integer(a[5]);
        const auto format = static_cast<unsigned>(a[7]), type = static_cast<unsigned>(stackArgument(stack, 0));
        const auto* pixels = texturePixels(stackArgument(stack, 1), width, height, depth, format, type, true, true);
        fn(static_cast<unsigned>(a[0]), integer(a[1]), integer(a[2]), width, height, depth, integer(a[6]), format, type, pixels);
        return 0;
    });
    using TexSubImage3D = void (*)(unsigned, int, int, int, int, int, int, int, unsigned, unsigned, const void*);
    bindStack<TexSubImage3D>(gles, "glTexSubImage3D", [this](auto fn, const auto& a, Address stack) {
        if (!current_context)
            return 0;
        const int width = integer(a[5]), height = integer(a[6]), depth = integer(a[7]);
        const auto format = static_cast<unsigned>(stackArgument(stack, 0)), type = static_cast<unsigned>(stackArgument(stack, 1));
        const auto* pixels = texturePixels(stackArgument(stack, 2), width, height, depth, format, type, false, true);
        fn(static_cast<unsigned>(a[0]), integer(a[1]), integer(a[2]), integer(a[3]), integer(a[4]),
           width, height, depth, format, type, pixels);
        return 0;
    });
}

} // namespace megler::arm64
