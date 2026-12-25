#include "guest_elf.h"

#include <algorithm>
#include <iterator>
#include <array>
#include <limits>
#include <stdexcept>
#include <utility>

namespace megler::arm64 {
namespace {

constexpr std::uint64_t guest_page_size = 4096;
constexpr std::uint16_t shn_abs = 0xfff1;

bool contains(Address base, std::uint64_t length, Address address, std::uint64_t size) {
    return address >= base && size <= length && address - base <= length - size;
}

bool overlaps(Address base, std::uint64_t length, Address address, std::uint64_t size) {
    return base <= address ? address - base < length : base - address < size;
}

Address add(Address base, std::uint64_t offset) {
    if (offset > std::numeric_limits<Address>::max() - base)
        throw std::runtime_error("ELF address overflow");

    return base + offset;
}

template<class T> T get(std::span<const std::byte> bytes, std::uint64_t offset) {
    if (!contains(0, bytes.size(), offset, sizeof(T)))
        throw std::runtime_error("ELF read outside file");

    T value;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

template<class T> T get(const GuestMemory& memory, Address address) {
    auto value = memory.read<T>(address);
    if (!value)
        throw std::runtime_error("ELF read outside a readable segment");

    return *value;
}

void requireRange(const GuestMemory& memory, Address address, std::uint64_t size) {
    if (size != 0 && !memory.view(address, size))
        throw std::runtime_error("ELF table outside a readable segment");
}

} // namespace

void GuestMemory::removeUnmapped() {
    std::erase_if(segments, [](const Segment& segment) { return segment.bytes.empty(); });
    unmapped_segments = 0;
}

std::vector<GuestMemory::Segment>::iterator GuestMemory::insertionPoint(Address start, Address end) {
    const auto find = [&] {
        return std::lower_bound(segments.begin(), segments.end(), start,
                                [](const Segment& segment, Address address) { return segment.start < address; });
    };
    const auto at = find();
    // A new range may cover a released address, so remove its empty entry before checking overlap.
    if (at != segments.end() && at->start < end && at->bytes.empty()) {
        removeUnmapped();
        return find();
    }
    return at;
}

void GuestMemory::map(Address start, std::uint64_t size, unsigned permissions, std::span<const std::byte> contents) {
    if (size == 0 || size > max_mapped_bytes - mapped || contents.size() > size ||
        (permissions & (PF_W | PF_X)) == (PF_W | PF_X))
        throw std::runtime_error("Invalid guest segment size or permissions");

    const auto end = add(start, size);
    const auto at = insertionPoint(start, end);
    if ((at != segments.end() && at->start < end) ||
        (at != segments.begin() && overlaps((at - 1)->start, (at - 1)->bytes.size(), start, size)))
        throw std::runtime_error("Overlapping guest segments");

    Segment segment{start, permissions, std::vector<std::byte>(static_cast<std::size_t>(size)), {}, {}};
    if (!contents.empty())
        std::memcpy(segment.bytes.data(), contents.data(), contents.size());
    segments.insert(at, std::move(segment));
    mapped += size;
}

std::unique_ptr<GuestMemory> GuestMemory::snapshotPrivate(std::uint64_t remaining_bytes) const {
    if (mapped > remaining_bytes)
        return nullptr;
    try {
        auto child = std::make_unique<GuestMemory>();
        child->segments.reserve(segments.size() - unmapped_segments);
        std::copy_if(segments.begin(), segments.end(), std::back_inserter(child->segments),
                     [](const Segment& segment) { return !segment.bytes.empty(); });
        child->read_only = read_only;
        child->read_only_end = read_only_end;
        child->mapped = mapped;
        // An inherited guest address must never expose a live pointer to the parent's GL driver.
        child->external_next = external_next;
        return child;
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}

bool GuestMemory::reserve(Address start, std::uint64_t size) {
    if (!size || start % page_size || size % page_size || size > max_mapped_bytes - mapped ||
        size > std::numeric_limits<Address>::max() - start)
        return false;
    const auto at = insertionPoint(start, start + size);
    if ((at != segments.end() && at->start < start + size) ||
        (at != segments.begin() && overlaps((at - 1)->start, (at - 1)->bytes.size(), start, size)))
        return false;
    segments.insert(at, Segment{start, 0, std::vector<std::byte>(size), std::vector<std::int8_t>(size / page_size, -1), {}});
    mapped += size;
    return true;
}

GuestMemory::Segment* GuestMemory::pageSegment(Address start, std::uint64_t size) {
    if (!size || start % page_size || size % page_size)
        return nullptr;
    const auto upper = std::upper_bound(segments.begin(), segments.end(), start,
                                        [](Address address, const Segment& segment) { return address < segment.start; });
    if (upper == segments.begin())
        return nullptr;
    auto& segment = *(upper - 1);
    return !segment.pages.empty() && contains(segment.start, segment.bytes.size(), start, size) ? &segment : nullptr;
}

bool GuestMemory::commit(Address start, std::uint64_t size, unsigned permissions) {
    if (permissions > 7 || (permissions & (PF_W | PF_X)) == (PF_W | PF_X))
        return false;
    auto* segment = pageSegment(start, size);
    if (!segment)
        return false;
    const auto first = (start - segment->start) / page_size;
    for (auto i = first; i < first + size / page_size; ++i)
        if (segment->pages[i] < 0)
            segment->pages[i] = static_cast<std::int8_t>(permissions);
    return true;
}

bool GuestMemory::decommit(Address start, std::uint64_t size) {
    auto* segment = pageSegment(start, size);
    if (!segment)
        return false;
    const auto offset = start - segment->start;
    std::fill_n(segment->bytes.begin() + offset, size, std::byte{});
    std::fill_n(segment->pages.begin() + offset / page_size, size / page_size, -1);
    return true;
}

Address GuestMemory::mapExternal(std::span<std::byte> storage, unsigned permissions) {
    if (storage.empty() || !permissions || (permissions & ~(PF_R | PF_W)))
        return 0;
    const auto address = external_next;
    external_next = add(address, (storage.size() + page_size - 1) & ~(page_size - 1));
    external_ranges.push_back({address, storage, permissions});
    return address;
}

void GuestMemory::unmapExternal(Address address) {
    std::erase_if(external_ranges, [address](const auto& range) { return range.address == address; });
}

const GuestMemory::Segment* GuestMemory::findSegment(Address address, std::uint64_t size) const {
    const auto page = address / page_size;
    auto& recent = recent_segments[(page ^ (page / recent_segments.size())) % recent_segments.size()];
    const auto fits = [&](const Segment& segment) {
        return contains(segment.start, segment.bytes.size(), address, size);
    };
    if (!recent || recent > segments.size() || !fits(segments[recent - 1])) {
        const auto upper = std::upper_bound(segments.begin(), segments.end(), address,
                                            [](Address target, const Segment& segment) { return target < segment.start; });
        if (upper == segments.begin() || !fits(*(upper - 1)))
            return nullptr;
        recent = static_cast<std::size_t>(upper - segments.begin());
    }
    return &segments[recent - 1];
}

std::span<const std::byte> GuestMemory::readablePrefix(Address address, std::size_t limit) const {
    if (!limit)
        return {};
    if (address >= external_start && address < external_next) {
        for (const auto& range : external_ranges) {
            if ((range.permissions & PF_R) && contains(range.address, range.storage.size(), address, 1)) {
                const auto offset = address - range.address;
                return range.storage.subspan(offset, std::min(limit, range.storage.size() - offset));
            }
        }
        return {};
    }

    const auto* segment = findSegment(address, 1);
    if (!segment)
        return {};
    const auto offset = address - segment->start;
    if (segment->pages.empty()) {
        if (!(segment->permissions & PF_R))
            return {};
    } else {
        const auto access = segment->pages[offset / page_size];
        if (access < 0 || !(access & PF_R))
            return {};
        limit = std::min(limit, static_cast<std::size_t>(page_size - offset % page_size));
    }
    return {segment->bytes.data() + offset, std::min(limit, segment->bytes.size() - offset)};
}

const std::byte* GuestMemory::view(Address address, std::uint64_t size, unsigned permissions) const {
    if (size == 0)
        return nullptr;
    if (address >= external_start && address < external_next) {
        for (const auto& range : external_ranges)
            if ((range.permissions & permissions) == permissions && contains(range.address, range.storage.size(), address, size))
                return range.storage.data() + (address - range.address);
        return nullptr;
    }
    if ((permissions & PF_W) && address < read_only_end)
        for (const auto& range : read_only)
            if (overlaps(range.start, range.size, address, size))
                return nullptr;

    const auto* selected = findSegment(address, size);
    if (!selected)
        return nullptr;
    const auto& segment = *selected;
    const auto offset = address - segment.start;
    if (segment.pages.empty()) {
        if ((segment.permissions & permissions) != permissions)
            return nullptr;
    } else {
        const auto first = offset / page_size;
        const auto last = (offset + size - 1) / page_size;
        for (auto i = first; i <= last; ++i)
            if (segment.pages[i] < 0 || (static_cast<unsigned>(segment.pages[i]) & permissions) != permissions)
                return nullptr;
    }
    // Dynarmic and the host bridge both ask for a writable range before writing.
    // Mark the entire authorized range, including writes that cross a page boundary.
    if ((permissions & PF_W) && !segment.dirty.empty()) {
        const auto first = offset / page_size;
        const auto last = (offset + size - 1) / page_size;
        std::fill_n(segment.dirty.begin() + first, last - first + 1, 1);
    }
    return segment.bytes.data() + offset;
}

bool GuestMemory::watchWrites(Address start, std::uint64_t size) {
    auto* segment = pageSegment(start, size);
    if (!segment || start != segment->start || size != segment->bytes.size() || !segment->dirty.empty())
        return false;
    try {
        segment->dirty.assign(size / page_size, 0);
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    }
}

std::optional<std::vector<std::uint32_t>> GuestMemory::writtenPages(
    Address start, std::uint64_t size, std::size_t capacity, bool reset) {
    auto* segment = pageSegment(start, size);
    if (!segment || segment->dirty.empty())
        return std::nullopt;
    const auto first = (start - segment->start) / page_size;
    const auto count = size / page_size;
    try {
        std::vector<std::uint32_t> written;
        for (std::uint32_t n = 0; n < count; ++n) {
            if (!segment->dirty[first + n])
                continue;
            if (written.size() == capacity)
                return std::nullopt;
            written.push_back(n);
        }
        if (reset)
            std::fill_n(segment->dirty.begin() + first, count, 0);
        return written;
    } catch (const std::bad_alloc&) {
        return std::nullopt;
    }
}

std::byte* GuestMemory::writable(Address address, std::uint64_t size) {
    return const_cast<std::byte*>(view(address, size, PF_W));
}

bool GuestMemory::protect(Address start, std::uint64_t size, unsigned permissions) {
    if (!size || permissions > 7 || (permissions & (PF_W | PF_X)) == (PF_W | PF_X))
        return false;

    if (auto* segment = pageSegment(start, size)) {
        const auto offset = (start - segment->start) / page_size;
        const auto first = segment->pages.begin() + offset;
        const auto end = first + size / page_size;
        if (std::any_of(first, end, [](auto permission) { return permission < 0; }))
            return false;
        std::fill(first, end, static_cast<std::int8_t>(permissions));
        return true;
    }

    for (auto& segment : segments) {
        if (segment.start == start && segment.bytes.size() == size) {
            segment.permissions = permissions;
            return true;
        }
    }
    return false;
}

bool GuestMemory::unmap(Address start, std::uint64_t size) {
    const auto at = std::lower_bound(segments.begin(), segments.end(), start,
                                     [](const Segment& segment, Address address) { return segment.start < address; });
    if (!size || at == segments.end() || at->start != start || at->bytes.size() != size)
        return false;
    mapped -= size;
    // Release storage now. Compact the address table in batches to avoid moving its tail on each free.
    *at = Segment{start, 0, {}, {}, {}};
    ++unmapped_segments;
    if (unmapped_segments >= 64 && unmapped_segments >= segments.size() / 4)
        removeUnmapped();
    return true;
}

void GuestMemory::sealReadOnly(Address address, std::uint64_t size) {
    if (!size)
        return;

    const Address end = add(address, size);
    // PT_GNU_RELRO can include padding beyond the PT_LOAD range. Seal only mapped bytes.
    for (const auto& segment : segments) {
        const auto first = std::max(address, segment.start);
        const auto last = std::min(end, segment.start + segment.bytes.size());
        if (first < last) {
            read_only.push_back({first, last - first});
            read_only_end = std::max(read_only_end, last);
        }
    }
}

ElfImage loadElf(std::span<const std::byte> file, Address bias, const ImportResolver& resolve) {
    const auto header = get<Elf64_Ehdr>(file, 0);
    if (std::memcmp(header.e_ident, "\x7f" "ELF", 4) != 0 ||
        header.e_ident[4] != ELFCLASS64 || header.e_ident[5] != 1 || header.e_ident[6] != 1 ||
        header.e_type != ET_DYN || header.e_machine != EM_AARCH64 || header.e_version != 1 ||
        header.e_ehsize != sizeof(Elf64_Ehdr) || header.e_phentsize != sizeof(Elf64_Phdr) ||
        !contains(0, file.size(), header.e_phoff, std::uint64_t{header.e_phnum} * sizeof(Elf64_Phdr)) ||
        bias % guest_page_size)
        throw std::runtime_error("Expected a little-endian AArch64 shared object");

    ElfImage image;
    auto& memory = image.memory;
    std::optional<Elf64_Phdr> dynamic;
    std::vector<Elf64_Phdr> relro;
    for (unsigned index = 0; index < header.e_phnum; ++index) {
        const auto segment = get<Elf64_Phdr>(file, header.e_phoff + index * sizeof(Elf64_Phdr));
        switch (segment.p_type) {
        case PT_LOAD:
            if (!contains(0, file.size(), segment.p_offset, segment.p_filesz) ||
                segment.p_filesz > segment.p_memsz ||
                (segment.p_align > 1 &&
                 ((segment.p_align & (segment.p_align - 1)) ||
                  segment.p_vaddr % segment.p_align != segment.p_offset % segment.p_align ||
                  bias % segment.p_align)))
                throw std::runtime_error("Invalid ELF load segment");

            if (segment.p_memsz)
                memory.map(add(bias, segment.p_vaddr), segment.p_memsz, segment.p_flags,
                           file.subspan(segment.p_offset, segment.p_filesz));
            break;
        case PT_DYNAMIC:
            if (dynamic)
                throw std::runtime_error("Multiple ELF dynamic segments");
            dynamic = segment;
            break;
        case PT_GNU_RELRO:
            relro.push_back(segment);
            break;
        case PT_TLS:
            throw std::runtime_error("ELF TLS is unsupported by this loader");
        }
    }

    if (!dynamic || dynamic->p_filesz < sizeof(Elf64_Dyn) || dynamic->p_filesz % sizeof(Elf64_Dyn))
        throw std::runtime_error("Missing or invalid ELF dynamic table");

    const Address dyn = add(bias, dynamic->p_vaddr);
    requireRange(memory, dyn, dynamic->p_filesz);
    std::unordered_map<std::int64_t, std::uint64_t> tags;
    bool terminated = false;
    for (std::uint64_t offset = 0; offset < dynamic->p_filesz; offset += sizeof(Elf64_Dyn)) {
        const auto entry = get<Elf64_Dyn>(memory, dyn + offset);
        if (entry.d_tag == DT_NULL) {
            terminated = true;
            break;
        }
        switch (entry.d_tag) {
        case DT_NEEDED: case DT_TEXTREL: case DT_REL: case DT_RELR:
        case DT_ANDROID_REL: case DT_ANDROID_RELA: case DT_ANDROID_RELR:
            throw std::runtime_error("Unsupported ELF dynamic tag " + std::to_string(entry.d_tag));
        }
        tags.emplace(entry.d_tag, entry.d_val);
    }
    if (!terminated || !tags.contains(DT_HASH) || !tags.contains(DT_STRTAB) || !tags.contains(DT_SYMTAB) ||
        !tags.contains(DT_STRSZ) || !tags.contains(DT_SYMENT) || tags.at(DT_SYMENT) != sizeof(Elf64_Sym))
        throw std::runtime_error("Invalid ELF dynamic symbol or string tables");

    const auto tag = [&](std::int64_t key) -> std::uint64_t {
        auto found = tags.find(key);
        return found != tags.end() ? found->second : 0;
    };
    if (tag(DT_FLAGS) & (DF_TEXTREL | DF_STATIC_TLS))
        throw std::runtime_error("Unsupported ELF text relocations or static TLS");

    const auto hash = get<std::array<std::uint32_t, 2>>(memory, add(bias, tag(DT_HASH)));
    const auto sym_count = hash[1];
    const Address symbols = add(bias, tag(DT_SYMTAB));
    const auto str_size = tag(DT_STRSZ);
    const Address strtab = add(bias, tag(DT_STRTAB));
    const auto* strings = reinterpret_cast<const char*>(memory.view(strtab, str_size));
    if (!strings || sym_count == 0)
        throw std::runtime_error("Missing ELF strings or symbols");
    requireRange(memory, symbols, std::uint64_t{sym_count} * sizeof(Elf64_Sym));

    const auto symbol = [&](std::uint32_t index) {
        if (index >= sym_count)
            throw std::runtime_error("ELF symbol index out of bounds");
        return get<Elf64_Sym>(memory, symbols + std::uint64_t{index} * sizeof(Elf64_Sym));
    };
    const auto name = [&](const Elf64_Sym& sym) -> std::string_view {
        if (sym.st_name >= str_size)
            throw std::runtime_error("ELF string index out of bounds");
        const auto* start = strings + sym.st_name;
        const auto* end = static_cast<const char*>(std::memchr(start, '\0', str_size - sym.st_name));
        if (!end)
            throw std::runtime_error("Unterminated ELF symbol name");
        return {start, static_cast<std::size_t>(end - start)};
    };
    const auto addressOf = [&](std::uint32_t index) -> Address {
        const auto sym = symbol(index);
        if (sym.st_shndx != SHN_UNDEF) {
            if (ELF_ST_TYPE(sym.st_info) == STT_GNU_IFUNC || ELF_ST_TYPE(sym.st_info) == STT_TLS)
                throw std::runtime_error("Unsupported ELF relocation symbol type");
            return sym.st_shndx == shn_abs ? sym.st_value : add(bias, sym.st_value);
        }
        const auto symbol_name = name(sym);
        if (auto target = resolve(symbol_name))
            return *target;
        if (ELF_ST_BIND(sym.st_info) == STB_WEAK)
            return 0;
        throw std::runtime_error("Unresolved ARM64 import " + std::string(symbol_name));
    };

    const auto relocate = [&](std::int64_t start_tag, std::int64_t size_tag) {
        const auto size = tag(size_tag);
        if (!size)
            return;
        if (!tags.contains(start_tag) || size % sizeof(Elf64_Rela))
            throw std::runtime_error("Invalid ELF RELA table");

        const auto start = add(bias, tag(start_tag));
        requireRange(memory, start, size);
        for (Address offset = 0; offset < size; offset += sizeof(Elf64_Rela)) {
            const auto rel = get<Elf64_Rela>(memory, start + offset);
            const auto type = ELF64_R_TYPE(rel.r_info);
            if (type == R_AARCH64_NONE)
                continue;

            const auto index = ELF64_R_SYM(rel.r_info);
            Address base;
            if (type == R_AARCH64_RELATIVE && index == 0)
                base = bias;
            else if (type == R_AARCH64_ABS64 || type == R_AARCH64_GLOB_DAT || type == R_AARCH64_JUMP_SLOT)
                base = addressOf(index);
            else
                throw std::runtime_error("Unsupported AArch64 relocation " + std::to_string(type));

            // AArch64 64-bit dynamic relocation arithmetic is modulo 2^64.
            const Address value = base + static_cast<std::uint64_t>(rel.r_addend);
            const auto target = add(bias, rel.r_offset);
            if (target % sizeof(Address) || !memory.write(target, value))
                throw std::runtime_error("ELF relocation target is not aligned and writable");
        }
    };
    if ((tag(DT_RELASZ) && tag(DT_RELAENT) != sizeof(Elf64_Rela)) ||
        (tag(DT_PLTRELSZ) && tag(DT_PLTREL) != DT_RELA))
        throw std::runtime_error("ELF relocation format is not RELA");
    relocate(DT_RELA, DT_RELASZ);
    relocate(DT_JMPREL, DT_PLTRELSZ);
    for (const auto& segment : relro) {
        if (!segment.p_memsz)
            continue;
        const Address start = add(bias, segment.p_vaddr);
        const Address end = add(start, segment.p_memsz);
        const Address first_page = start & ~(guest_page_size - 1);
        const Address after_pages = add(end, (guest_page_size - end % guest_page_size) % guest_page_size);
        memory.sealReadOnly(first_page, after_pages - first_page);
    }

    const auto addInitializer = [&](Address address) {
        if ((address & 3) || !memory.view(address, sizeof(std::uint32_t), PF_X))
            throw std::runtime_error("ELF initializer is outside an executable segment");
        image.initializers.push_back(address);
    };
    if (tag(DT_INIT))
        addInitializer(add(bias, tag(DT_INIT)));
    const auto init_size = tag(DT_INIT_ARRAYSZ);
    if (init_size) {
        if (!tags.contains(DT_INIT_ARRAY) || init_size % sizeof(Address))
            throw std::runtime_error("Invalid ELF initializer array");
        const Address start = add(bias, tag(DT_INIT_ARRAY));
        requireRange(memory, start, init_size);
        for (std::uint64_t offset = 0; offset < init_size; offset += sizeof(Address)) {
            const Address entry = get<Address>(memory, start + offset);
            if (entry != 0 && entry != std::numeric_limits<Address>::max())
                addInitializer(entry);
        }
    }

    for (std::uint32_t index = 1; index < sym_count; ++index) {
        const auto sym = symbol(index);
        if (sym.st_shndx == SHN_UNDEF || ELF_ST_BIND(sym.st_info) == STB_LOCAL ||
            ELF_ST_TYPE(sym.st_info) != STT_FUNC || (sym.st_other & 3) == 1 || (sym.st_other & 3) == 2)
            continue;

        const auto address = addressOf(index);
        if (!(address & 3) && memory.view(address, sizeof(std::uint32_t), PF_X))
            image.functions.emplace(name(sym), address);
    }
    return image;
}

} // namespace megler::arm64
