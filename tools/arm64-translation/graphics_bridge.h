#pragma once

#include "guest_imports.h"

namespace megler::arm64 {

class CoreBridge;

// Bridges EGL and GLES operations from the guest into the native graphics driver.
// Guest pointers are checked as buffers. EGL objects are represented by tokens.
class GraphicsBridge {
public:
    using Resolver = std::function<void*(const char*, const char*)>;
    GraphicsBridge(GuestMemory& memory, GuestImports& imports, const CoreBridge& core, const Resolver& resolve,
                   bool emulate_pbuffers = false);
    void* sharedTexture(Address handle) const;
    void enableWindowTargets();
    void* d3dDevice(Address handle) const;
    Address setWindowTarget(void* texture);

private:
    enum class Kind { Display, Config, Surface, Context, EglSync, GlSync, Image, SharedTexture, KeyedMutex,
                      EglDevice, D3dDevice, WindowTarget };
    struct Object {
        Kind kind;
        void* pointer;
        bool destroy_pending = false;
        Address share_group = 0;
        Address owner = 0;
    };
    struct Symbol {
        Address library;
        Address thunk;
    };

    GuestMemory& memory;
    GuestImports& imports;
    const CoreBridge& core;
    const Resolver& resolve;
    std::unordered_map<std::string, Symbol> symbols;
    std::vector<Object> objects;
    std::unordered_map<std::string, Address> strings;
    Address next_string = 0x80000;
    Address window_target = 0;
    int egl_error = 0;
    int gl_error = 0;
    const bool emulate_pbuffers;
    struct OffscreenSurface {
        Address display = 0, share_group = 0;
        int width = 1, height = 1, depth = 0, stencil = 0;
        unsigned color = 0, depth_stencil = 0;
        std::unordered_map<Address, unsigned> framebuffers;
        bool destroyed = false;
    };
    struct CurrentSurfaces { Address draw = 0, read = 0; };
    std::unordered_map<Address, OffscreenSurface> offscreen;
    std::unordered_map<Address, CurrentSurfaces> current_surfaces;
    Address makeOffscreen(Address display, Address config, std::span<const int> attrs);
    bool ensureOffscreen(OffscreenSurface& surface, Address context);
    void updateOffscreenBindings(Address context, CurrentSurfaces surfaces);
    void reapOffscreen(Address context, bool context_destroyed = false);
    unsigned offscreenFramebuffer(Address surface, Address context) const;
    bool offscreenBound(unsigned target) const;
    void bindGuestFramebuffer(unsigned target, unsigned name);


    using GetInteger = void (*)(unsigned, int*);
    using GetIndexedString = const unsigned char* (*)(unsigned, unsigned);
    GetInteger get_integer = nullptr;
    GetIndexedString get_indexed_string = nullptr;
    bool hasExtensionSupport(std::string_view name) const;
    Address copyExtensions(const char* extensions);
    std::vector<const unsigned char*> indexedExtensions() const;
    struct PixelTransfer {
        int row_length = 0, skip_rows = 0, skip_pixels = 0;
        int image_height = 0, skip_images = 0;
        unsigned buffer = 0;
    };
    struct PixelStore { PixelTransfer pack, unpack; };
    Address current_context = 0;
    std::unordered_map<Address, PixelStore> pixel_store;
    struct ClientVertexState {
        unsigned vao = 0;
        bool uses_divisors = false;
        bool uses_integer_attributes = false;
        std::vector<unsigned> candidates;
    };
    std::unordered_map<Address, ClientVertexState> client_vertices;
    struct ClientAttribute {
        unsigned index, type, divisor;
        int components, stride;
        unsigned char normalized;
        bool integer;
        Address address, size;
    };
    void recordClientAttribute(unsigned index, Address pointer, bool integer);
    std::vector<ClientAttribute> clientAttributes();
    Address lastVertex(int count, unsigned type, const std::byte* data) const;
    void drawFromArrays(Address last, int instances, const std::vector<ClientAttribute>& attributes,
                        const std::function<void()>& draw);
    void drawElements(int count, unsigned type, Address address, int instances,
                      const std::function<void(const void*)>& draw);
    void bindVertexArrays();
    struct BufferMapping {
        Address context, share_group, guest;
        unsigned name;
    };
    std::vector<BufferMapping> buffer_mappings;
    Address bufferShareGroup(Address context) const;
    void discardBufferMappings(Address context, std::span<const unsigned> names = {});
    unsigned boundBuffer(unsigned target) const;
    Address borrowBuffer(std::byte* data, std::size_t size, unsigned permissions, unsigned name);
    void* nativeSymbol(Address library, const char* name) const;

    Address token(Kind kind, void* pointer, Address owner = 0);
    void* object(Kind kind, Address handle) const;
    Address copyString(const char* string);
    std::vector<int> attributes(Address pointer) const;
    void putInt(Address pointer, int value);
    const std::byte* readable(Address address, Address size) const;
    void bindEgl();
    void bindGles();
    unsigned uniformValueCount(unsigned program, int location) const;
    void bindProgrammableGles();
    void bindTextures();
    void bindBufferMapping();
    Address stackArgument(Address stack, unsigned index) const;
    Address pixelBytes(const PixelTransfer& state, unsigned alignment_name, int width, int height, int depth,
                       unsigned format, unsigned type, bool volume) const;
    const void* texturePixels(Address address, int width, int height, int depth, unsigned format,
                              unsigned type, bool allocation, bool volume);

    const void* compressedTexturePixels(Address address, int size, bool allocation) const;

    template<class Fn, class Adapter> void bind(Address library, const char* name, Adapter adapter) {
        if (auto native = reinterpret_cast<Fn>(nativeSymbol(library, name))) {
            const auto thunk = imports.resolve(name);
            imports.bind(name, [adapter = std::move(adapter), native](const HostArguments& args) {
                return adapter(native, args);
            });
            symbols.emplace(name, Symbol{library, thunk});
        }
    }

    template<class Fn, class Adapter> void bindRegisters(Address library, const char* name, Adapter adapter) {
        if (auto native = reinterpret_cast<Fn>(nativeSymbol(library, name))) {
            const auto thunk = imports.resolve(name);
            imports.bindRegisters(name, [adapter = std::move(adapter), native](const auto& args, const auto& vectors) {
                return adapter(native, args, vectors);
            });
            symbols.emplace(name, Symbol{library, thunk});
        }
    }

    template<class Fn, class Adapter> void bindStack(Address library, const char* name, Adapter adapter) {
        if (auto native = reinterpret_cast<Fn>(nativeSymbol(library, name))) {
            const auto thunk = imports.resolve(name);
            imports.bindStack(name, [adapter = std::move(adapter), native](const HostArguments& args, Address stack) {
                return adapter(native, args, stack);
            });
            symbols.emplace(name, Symbol{library, thunk});
        }
    }

    static const char* libraryName(Address id);
};

} // namespace megler::arm64
