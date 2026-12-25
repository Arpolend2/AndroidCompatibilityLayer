#pragma once

#include "guest_imports.h"
#include "megler.h"

namespace megler::arm64 {

class GraphicsBridge;

class JavaGraphicsBridge {
public:
    JavaGraphicsBridge(GuestMemory& memory, GuestImports& imports, const megler_gfx_host& host,
                       const GraphicsBridge* graphics, const std::function<bool()>& can_present);
    ~JavaGraphicsBridge();

    megler_gfx_host callbacks() const { return guest; }

private:
    using Handles = std::unordered_map<Address, void*>;
    GuestMemory& memory;
    const megler_gfx_host& host;
    megler_gfx_host guest{};
    Handles canvases, faces, shaders;
    Address next_handle = 1;

    Address remember(Handles& handles, void* pointer);
    static void* lookup(const Handles& handles, Address token);
    const void* input(Address address, std::uint64_t size) const;
    void* output(Address address, std::uint64_t size);
    megler_gfx_image image(Address address) const;
};

} // namespace megler::arm64
