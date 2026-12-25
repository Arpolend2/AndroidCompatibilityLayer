#pragma once

#include "guest_elf.h"

#include <array>
#include <stdexcept>
#include <utility>

namespace megler::arm64 {

using HostArguments = std::array<Address, 8>;
using HostFunction = std::function<Address(const HostArguments&)>;
using HostStackFunction = std::function<Address(const HostArguments&, Address)>;
using HostVectorArguments = std::array<std::uint64_t, 8>;
using HostRegisterFunction = std::function<Address(const HostArguments&, const HostVectorArguments&)>;
struct HostResult {
    Address bits;
    bool in_vector = false;
};

// Each resolved function has its own immutable ARM64 thunk. The guest never sees host addresses.
class GuestImports {
public:
    static constexpr std::uint32_t trap = 0x124;

    Address resolve(std::string_view name) {
        const auto existing = indices.find(std::string(name));
        if (existing != indices.end())
            return address(existing->second);

        const auto index = entries.size();
        if (index == max_imports)
            throw std::runtime_error("Too many ARM64 imports for this bridge");

        entries.push_back({std::string(name), {}, {}, {}, false});
        indices.emplace(entries.back().name, index);
        return address(index);
    }

    void bind(std::string_view name, HostFunction function) {
        const auto selected = indices.find(std::string(name));
        if (selected != indices.end())
            entries[selected->second].function = std::move(function);
    }

    void bindRegisters(std::string_view name, HostRegisterFunction function, bool returns_vector = false) {
        const auto selected = indices.find(std::string(name));
        if (selected != indices.end()) {
            auto& entry = entries[selected->second];
            entry.register_function = std::move(function);
            entry.returns_vector = returns_vector;
        }
    }

    void bindStack(std::string_view name, HostStackFunction function) {
        const auto selected = indices.find(std::string(name));
        if (selected != indices.end())
            entries[selected->second].stack_function = std::move(function);
    }

    void mapThunks(GuestMemory& memory) const {
        if (entries.empty())
            return;

        constexpr auto svc = 0xd4000001u | (trap << 5);
        constexpr std::uint32_t ret = 0xd65f03c0;
        const std::vector<std::array<std::uint32_t, 2>> code(entries.size(), {svc, ret});
        memory.map(base, code.size() * bytes_per_thunk, PF_X, std::as_bytes(std::span(code)));
    }

    template<class ReadVectors>
    HostResult invoke(Address instruction, const HostArguments& arguments, Address stack, ReadVectors read_vectors) const {
        if (instruction < base || (instruction - base) % bytes_per_thunk)
            throw std::runtime_error("Host SVC outside an ARM64 import thunk");

        const auto index = (instruction - base) / bytes_per_thunk;
        if (index >= entries.size())
            throw std::runtime_error("Host SVC outside an ARM64 import thunk");

        const auto& entry = entries[index];
        if (!entry.function && !entry.register_function && !entry.stack_function)
            throw std::runtime_error("Unbound ARM64 import " + entry.name);

        try {
            if (entry.stack_function)
                return {entry.stack_function(arguments, stack)};
            if (entry.register_function)
                return {entry.register_function(arguments, read_vectors()), entry.returns_vector};
            return {entry.function(arguments)};
        } catch (const std::exception& error) {
            throw std::runtime_error(entry.name + ": " + error.what());
        }
    }

    std::size_t size() const { return entries.size(); }

private:
    struct Entry {
        std::string name;
        HostFunction function;
        HostRegisterFunction register_function;
        HostStackFunction stack_function;
        bool returns_vector;
    };

    static constexpr Address base = 0x40000;
    static constexpr Address bytes_per_thunk = 2 * sizeof(std::uint32_t);
    static constexpr std::size_t max_imports = 8192;

    static Address address(std::size_t index) { return base + index * bytes_per_thunk; }

    std::vector<Entry> entries;
    std::unordered_map<std::string, std::size_t> indices;
};

} // namespace megler::arm64
