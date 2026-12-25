#include "pch.h"

#include "shell/OwnDelta.h"

#include "shell/Strings.h"

// The zlib Megler.exe carries anyway (the core's, as shell/ZipWriter.cpp has it): AppxBlockMap.xml is deflated.
#include "../../../core/third_party/zlib/zlib.h"

#include <algorithm>
#include <cstring>
#include <tuple>
#include <unordered_map>

namespace megler::app::ownDelta {

namespace {

uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint64_t rd64(const uint8_t* p) { return uint64_t(rd32(p)) | uint64_t(rd32(p + 4)) << 32; }
void put16(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(uint8_t(x));
    v.push_back(uint8_t(x >> 8));
}
void put32(std::vector<uint8_t>& v, uint32_t x) {
    put16(v, x & 0xFFFF);
    put16(v, x >> 16);
}
void put64(std::vector<uint8_t>& v, uint64_t x) {
    put32(v, uint32_t(x));
    put32(v, uint32_t(x >> 32));
}

/// The bytes of an archive's end that hold its end records: the end record, a comment of up to 65535 bytes, ZIP64's locator
/// and end record.
constexpr uint64_t tailSize = 22 + 65535 + 20 + 56;

/// An attribute's value in the tag text `tag` (` Name="..."`), its entities decoded; empty where it has none.
std::string attribute(const std::string& tag, const char* name) {
    const std::string key = std::string(" ") + name + "=\"";
    const size_t at = tag.find(key);
    if (at == std::string::npos) return {};
    const size_t from = at + key.size(), end = tag.find('"', from);
    if (end == std::string::npos) return {};
    std::string value = tag.substr(from, end - from), out;
    for (size_t i = 0; i < value.size(); i++) {
        if (value[i] == '&') {
            static const char* const names[][2] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}};
            bool done = false;
            for (const auto& n : names) {
                const size_t len = strlen(n[0]);
                if (value.compare(i, len, n[0]) == 0) {
                    out += n[1];
                    i += len - 1;
                    done = true;
                    break;
                }
            }
            if (done) continue;
        }
        out += value[i];
    }
    return out;
}

/// A piece of the new package: copied from the base, downloaded, made here, or already read (its end, its central directory,
/// its block map).
struct Piece {
    enum Kind { base, fetched, made, known } kind;
    uint64_t at, length;
    uint64_t from; // base: the base's offset; made: in the made bytes; fetched and known: `at`
};

void add(std::vector<Piece>& pieces, Piece::Kind kind, uint64_t at, uint64_t length, uint64_t from) {
    if (!length) return;
    if (!pieces.empty()) {
        Piece& last = pieces.back();
        if (last.kind == kind && last.at + last.length == at && last.from + last.length == from) {
            last.length += length;
            return;
        }
    }
    pieces.push_back(Piece{kind, at, length, from});
}

/// A file written front to back through a buffer, every byte handed to `written` too.
class Writer {
public:
    Writer(const std::wstring& path, const std::function<void(const uint8_t*, size_t)>& written) : path_(path), written_(written) {
        file_ = CreateFile2(path.c_str(), GENERIC_WRITE, 0, CREATE_ALWAYS, nullptr);
        buffer_.reserve(1u << 20);
    }
    ~Writer() {
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
    }
    bool ok() const { return file_ != INVALID_HANDLE_VALUE; }
    uint64_t at() const { return at_; }
    bool write(const uint8_t* p, size_t n, std::string& error) {
        while (n) {
            const size_t take = std::min(n, buffer_.capacity() - buffer_.size());
            buffer_.insert(buffer_.end(), p, p + take);
            p += take;
            n -= take;
            at_ += take;
            if (buffer_.size() == buffer_.capacity() && !flush(error)) return false;
        }
        return true;
    }
    bool flush(std::string& error) {
        if (buffer_.empty()) return true;
        if (written_) written_(buffer_.data(), buffer_.size());
        DWORD wrote = 0;
        if (!WriteFile(file_, buffer_.data(), DWORD(buffer_.size()), &wrote, nullptr) || wrote != buffer_.size()) {
            error = format("the package could not be written (error %lu)", GetLastError());
            return false;
        }
        buffer_.clear();
        return true;
    }
    void close() {
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
        file_ = INVALID_HANDLE_VALUE;
    }

private:
    std::wstring path_;
    std::function<void(const uint8_t*, size_t)> written_;
    HANDLE file_ = INVALID_HANDLE_VALUE;
    std::vector<uint8_t> buffer_;
    uint64_t at_ = 0;
};

/// An archive's end and central directory, read by `read` (offset, size, into).
bool directoryOf(const std::function<bool(uint64_t, uint64_t, std::vector<uint8_t>&)>& read, uint64_t size, uint64_t& directoryAt,
                 std::vector<uint8_t>& end, std::vector<Entry>& entries, const char* which, std::string& error) {
    if (size < 22) {
        error = std::string(which) + " is too short for a ZIP archive";
        return false;
    }
    const uint64_t tailAt = size - std::min<uint64_t>(size, tailSize);
    std::vector<uint8_t> tail;
    if (!read(tailAt, size - tailAt, tail)) return false;
    uint64_t at = 0, length = 0;
    if (!findDirectory(tail.data(), tail.size(), size, at, length, error)) {
        error = std::string(which) + ": " + error;
        return false;
    }
    // The central directory and everything after it, as one run of bytes.
    if (at < tailAt) {
        std::vector<uint8_t> front;
        if (!read(at, tailAt - at, front)) return false;
        front.insert(front.end(), tail.begin(), tail.end());
        end.swap(front);
    } else {
        end.assign(tail.begin() + size_t(at - tailAt), tail.end());
    }
    directoryAt = at;
    if (!readDirectory(end.data(), size_t(length), entries, error)) {
        error = std::string(which) + ": " + error;
        return false;
    }
    return true;
}

std::string blockKey(const std::string& hash, uint32_t size, bool last, uint16_t method) {
    return hash + format("|%u|%d|%u", size, last ? 1 : 0, unsigned(method));
}

/// The compressed size of each block of a file as the block map gives them: a deflated file's from the map, a stored
/// file's 64 KB each but the last; empty where they do not add up to its compressed size.
std::vector<uint32_t> blockSizes(const MappedFile& f, const Entry& e) {
    std::vector<uint32_t> sizes;
    uint64_t sum = 0;
    for (size_t i = 0; i < f.blocks.size(); i++) {
        uint32_t n = f.blocks[i].size;
        if (e.method == 0) n = uint32_t(std::min<uint64_t>(65536, f.size - std::min<uint64_t>(f.size, uint64_t(i) * 65536)));
        if (!n) return {};
        sizes.push_back(n);
        sum += n;
    }
    // makeappx's blocks leave out the deflate stream's end (an empty last block, "03 00"): taken as the last block's.
    if (e.method == 8 && !sizes.empty() && sum < e.compressed && e.compressed - sum <= 16) {
        sizes.back() += uint32_t(e.compressed - sum);
        sum = e.compressed;
    }
    if (sum != e.compressed || f.size != e.size || (e.method != 0 && e.method != 8)) return {};
    return sizes;
}

} // namespace

bool findDirectory(const uint8_t* tail, size_t n, uint64_t fileSize, uint64_t& offset, uint64_t& length, std::string& error) {
    if (n < 22 || n > fileSize) {
        error = "no end record";
        return false;
    }
    const uint64_t base = fileSize - n;
    size_t at = n - 22;
    for (;; at--) {
        if (rd32(tail + at) == 0x06054b50 && at + 22 + rd16(tail + at + 20) == n) break;
        if (!at || n - at > 22 + 65535) {
            error = "no end record";
            return false;
        }
    }
    uint64_t size = rd32(tail + at + 12), start = rd32(tail + at + 16);
    if (at >= 20 && rd32(tail + at - 20) == 0x07064b50) {
        const uint64_t z = rd64(tail + at - 20 + 8);
        if (z < base || z - base + 56 > at - 20 || rd32(tail + size_t(z - base)) != 0x06064b50) {
            error = "a ZIP64 end record that is not where its locator says";
            return false;
        }
        size = rd64(tail + size_t(z - base) + 40);
        start = rd64(tail + size_t(z - base) + 48);
    } else if (size == 0xFFFFFFFF || start == 0xFFFFFFFF) {
        error = "no ZIP64 end record";
        return false;
    }
    if (start > fileSize || size > fileSize - start || start + size > base + at) {
        error = "a central directory outside the file";
        return false;
    }
    offset = start;
    length = size;
    return true;
}

bool readDirectory(const uint8_t* d, size_t n, std::vector<Entry>& out, std::string& error) {
    out.clear();
    size_t p = 0;
    while (p + 46 <= n && rd32(d + p) == 0x02014b50) {
        Entry e;
        e.version = rd16(d + p + 6);
        e.flags = rd16(d + p + 8);
        e.method = rd16(d + p + 10);
        e.time = rd16(d + p + 12);
        e.date = rd16(d + p + 14);
        e.crc = rd32(d + p + 16);
        e.compressed = rd32(d + p + 20);
        e.size = rd32(d + p + 24);
        const size_t nl = rd16(d + p + 28), xl = rd16(d + p + 30), cl = rd16(d + p + 32);
        e.offset = rd32(d + p + 42);
        if (p + 46 + nl + xl + cl > n) break;
        e.name.assign(reinterpret_cast<const char*>(d + p + 46), nl);
        for (size_t x = p + 46 + nl; x + 4 <= p + 46 + nl + xl;) {
            const uint16_t id = rd16(d + x), len = rd16(d + x + 2);
            if (x + 4 + len > p + 46 + nl + xl) break;
            if (id == 1) {
                size_t k = x + 4;
                const size_t end = k + len;
                if (e.size == 0xFFFFFFFF && k + 8 <= end) e.size = rd64(d + k), k += 8;
                if (e.compressed == 0xFFFFFFFF && k + 8 <= end) e.compressed = rd64(d + k), k += 8;
                if (e.offset == 0xFFFFFFFF && k + 8 <= end) e.offset = rd64(d + k), k += 8;
            }
            x += 4 + len;
        }
        out.push_back(std::move(e));
        p += 46 + nl + xl + cl;
    }
    if (p != n || out.empty()) {
        error = format("the central directory could not be read (at byte %zu of %zu)", p, n);
        return false;
    }
    return true;
}

std::map<std::string, MappedFile> readBlockMap(const std::string& xml) {
    std::map<std::string, MappedFile> files;
    size_t at = 0;
    for (;;) {
        at = xml.find("<File ", at);
        if (at == std::string::npos) break;
        const size_t close = xml.find('>', at);
        if (close == std::string::npos) break;
        const std::string tag = xml.substr(at, close - at);
        MappedFile f;
        f.size = _strtoui64(attribute(tag, "Size").c_str(), nullptr, 10);
        f.headerSize = uint32_t(strtoul(attribute(tag, "LfhSize").c_str(), nullptr, 10));
        std::string name = attribute(tag, "Name");
        std::replace(name.begin(), name.end(), '\\', '/');
        at = close + 1;
        if (close > 0 && xml[close - 1] != '/') {
            const size_t end = xml.find("</File>", at);
            const size_t stop = end == std::string::npos ? xml.size() : end;
            for (size_t b = xml.find("<Block ", at); b != std::string::npos && b < stop; b = xml.find("<Block ", b + 1)) {
                const size_t bclose = xml.find('>', b);
                if (bclose == std::string::npos) break;
                const std::string btag = xml.substr(b, bclose - b);
                f.blocks.push_back(Block{attribute(btag, "Hash"), uint32_t(strtoul(attribute(btag, "Size").c_str(), nullptr, 10))});
            }
            at = stop;
        }
        if (!name.empty()) files[name] = std::move(f);
    }
    return files;
}

bool inflateRaw(const uint8_t* in, size_t n, uint64_t size, std::string& out) {
    if (size > (uint64_t(64) << 20) || n > 0xFFFFFFFFu) return false;
    out.assign(size_t(size), '\0');
    z_stream s = {};
    if (inflateInit2(&s, -MAX_WBITS) != Z_OK) return false;
    s.next_in = const_cast<Bytef*>(in);
    s.avail_in = uInt(n);
    s.next_out = reinterpret_cast<Bytef*>(&out[0]);
    s.avail_out = uInt(size);
    const int r = inflate(&s, Z_FINISH);
    const bool ok = r == Z_STREAM_END && s.total_out == size;
    inflateEnd(&s);
    return ok;
}

std::vector<uint8_t> localHeader(const Entry& e) {
    const bool descriptor = (e.flags & 8) != 0;
    if (e.name.size() > 0xFFFF || (!descriptor && (e.compressed >= 0xFFFFFFFF || e.size >= 0xFFFFFFFF))) return {};
    std::vector<uint8_t> h;
    put32(h, 0x04034b50);
    put16(h, e.version);
    put16(h, e.flags);
    put16(h, e.method);
    put16(h, e.time);
    put16(h, e.date);
    put32(h, descriptor ? 0 : e.crc);
    put32(h, descriptor ? 0 : uint32_t(e.compressed));
    put32(h, descriptor ? 0 : uint32_t(e.size));
    put16(h, uint32_t(e.name.size()));
    put16(h, 0);
    h.insert(h.end(), e.name.begin(), e.name.end());
    return h;
}

std::vector<uint8_t> dataDescriptor(const Entry& e, uint64_t length) {
    std::vector<uint8_t> d;
    if (length == 24 || length == 16) put32(d, 0x08074b50);
    if (length == 24 || length == 20) {
        put32(d, e.crc);
        put64(d, e.compressed);
        put64(d, e.size);
    } else if (length == 16 || length == 12) {
        if (e.compressed >= 0xFFFFFFFF || e.size >= 0xFFFFFFFF) return {};
        put32(d, e.crc);
        put32(d, uint32_t(e.compressed));
        put32(d, uint32_t(e.size));
    } else {
        return {};
    }
    return d;
}

std::string Stats::line() const {
    return format("%s of %s downloaded in %u requests, %s copied from the base, %s made; of %u entries %u the same, %u in part, %u downloaded%s",
                  formattedByteCount(download).c_str(), formattedByteCount(size).c_str(), requests, formattedByteCount(reused).c_str(),
                  formattedByteCount(made).c_str(), entries, sameEntries, blockEntries, fetchedEntries,
                  madeHeaders ? "" : " (local headers downloaded: the base's are not made as its central directory says)");
}

bool build(const ReadBase& readBase, uint64_t baseSize, const Fetch& fetch, uint64_t size, const std::wstring& out,
           const std::function<bool(const Stats&)>& planned, const std::function<void(uint64_t)>& came,
           const std::function<void(const uint8_t*, size_t)>& written, Stats& stats, std::string& error) {
    stats = Stats();
    stats.size = size;
    uint64_t downloaded = 0;
    // The new package's bytes read whole while it is planned (its end, its block map).
    const auto get = [&](uint64_t from, uint64_t length, std::vector<uint8_t>& into) {
        into.clear();
        if (!length) return true;
        into.reserve(size_t(length));
        stats.requests++;
        std::string why;
        const bool ok = fetch(from, from + length - 1, [&](const uint8_t* p, uint32_t n) {
            if (into.size() + n > length) return false;
            into.insert(into.end(), p, p + n);
            downloaded += n;
            if (came) came(downloaded);
            return true;
        }, why);
        if (!ok || into.size() != length) {
            error = why.empty() ? format("%llu of %llu bytes came", static_cast<unsigned long long>(into.size()), static_cast<unsigned long long>(length)) : why;
            return false;
        }
        return true;
    };
    const auto getBase = [&](uint64_t from, uint64_t length, std::vector<uint8_t>& into) {
        into.assign(size_t(length), 0);
        if (from > baseSize || length > baseSize - from || (length && !readBase(from, into.data(), size_t(length)))) {
            error = format("the base could not be read at %llu", static_cast<unsigned long long>(from));
            return false;
        }
        return true;
    };

    // 1. The archives' central directories.
    uint64_t directoryAt = 0, baseDirectoryAt = 0;
    std::vector<uint8_t> end, baseEnd;
    std::vector<Entry> entries, baseEntries;
    if (!directoryOf(get, size, directoryAt, end, entries, "the new package", error)) return false;
    if (!directoryOf(getBase, baseSize, baseDirectoryAt, baseEnd, baseEntries, "the base", error)) return false;
    const auto byOffset = [](const Entry& a, const Entry& b) { return a.offset < b.offset; };
    std::sort(entries.begin(), entries.end(), byOffset);
    std::sort(baseEntries.begin(), baseEntries.end(), byOffset);
    stats.entries = unsigned(entries.size());

    // 2. The base's entries where they are: their data, and whether their local headers and data descriptors are made from
    // the central directory to the byte, as makeappx writes them.
    std::vector<uint64_t> baseData(baseEntries.size());
    std::map<std::string, size_t> baseByName;
    std::map<std::tuple<uint32_t, uint64_t, uint64_t, uint16_t>, size_t> baseByContent;
    bool madeHeaders = true;
    for (size_t i = 0; i < baseEntries.size(); i++) {
        const Entry& e = baseEntries[i];
        const uint64_t spanEnd = i + 1 < baseEntries.size() ? baseEntries[i + 1].offset : baseDirectoryAt;
        std::vector<uint8_t> head;
        if (spanEnd < e.offset + 30) {
            error = "the base: entries that overlap at " + e.name;
            return false;
        }
        if (!getBase(e.offset, 30, head)) return false;
        if (rd32(head.data()) != 0x04034b50) {
            error = "the base: no local header for " + e.name;
            return false;
        }
        const uint64_t headerSize = 30 + uint64_t(rd16(head.data() + 26)) + rd16(head.data() + 28);
        baseData[i] = e.offset + headerSize;
        if (baseData[i] + e.compressed > spanEnd) {
            error = "the base: entries that overlap at " + e.name;
            return false;
        }
        baseByName[e.name] = i;
        baseByContent.emplace(std::make_tuple(e.crc, e.compressed, e.size, e.method), i);
        if (!madeHeaders) continue;
        const std::vector<uint8_t> made = localHeader(e);
        std::vector<uint8_t> real;
        if (made.size() != headerSize || !getBase(e.offset, headerSize, real) || real != made) {
            madeHeaders = false;
            continue;
        }
        const uint64_t tail = spanEnd - baseData[i] - e.compressed;
        if (!tail) {
            madeHeaders = !(e.flags & 8);
            continue;
        }
        const std::vector<uint8_t> descriptor = (e.flags & 8) ? dataDescriptor(e, tail) : std::vector<uint8_t>();
        if (descriptor.size() != tail || !getBase(baseData[i] + e.compressed, tail, real) || real != descriptor) madeHeaders = false;
    }
    if (!error.empty()) return false;
    stats.madeHeaders = madeHeaders;

    // 3. The block maps: the base's from the disk, the new one's downloaded (all of its entry, which is written as it came).
    const auto findEntry = [](const std::vector<Entry>& list, const char* name) -> const Entry* {
        for (const Entry& e : list)
            if (e.name == name) return &e;
        return nullptr;
    };
    std::map<std::string, MappedFile> baseMap, newMap;
    std::vector<std::pair<uint64_t, std::vector<uint8_t>>> known; // the new package's bytes at hand, by where they are
    known.emplace_back(directoryAt, std::move(end));
    if (const Entry* e = findEntry(baseEntries, "AppxBlockMap.xml")) {
        std::vector<uint8_t> data;
        std::string xml;
        const size_t i = size_t(e - baseEntries.data());
        if (getBase(baseData[i], e->compressed, data) &&
            (e->method == 8 ? inflateRaw(data.data(), data.size(), e->size, xml) : (e->method == 0 && (xml.assign(data.begin(), data.end()), true))))
            baseMap = readBlockMap(xml);
        error.clear();
    }
    if (const Entry* e = findEntry(entries, "AppxBlockMap.xml")) {
        const size_t i = size_t(e - entries.data());
        const uint64_t spanEnd = i + 1 < entries.size() ? entries[i + 1].offset : directoryAt;
        std::vector<uint8_t> span;
        if (spanEnd <= e->offset || spanEnd - e->offset > (uint64_t(64) << 20) || !get(e->offset, spanEnd - e->offset, span)) {
            if (error.empty()) error = "the new package's block map could not be read";
            return false;
        }
        if (span.size() >= 30 && rd32(span.data()) == 0x04034b50) {
            const uint64_t headerSize = 30 + uint64_t(rd16(span.data() + 26)) + rd16(span.data() + 28);
            std::string xml;
            if (headerSize + e->compressed <= span.size() &&
                (e->method == 8 ? inflateRaw(span.data() + headerSize, size_t(e->compressed), e->size, xml)
                                : (e->method == 0 && (xml.assign(span.begin() + size_t(headerSize), span.begin() + size_t(headerSize + e->compressed)), true))))
                newMap = readBlockMap(xml);
        }
        known.emplace_back(e->offset, std::move(span));
    }

    // The base's blocks by their hash, compressed size, place and compression: where their compressed bytes are.
    std::unordered_map<std::string, uint64_t> baseBlocks;
    for (size_t i = 0; i < baseEntries.size(); i++) {
        const Entry& e = baseEntries[i];
        const auto f = baseMap.find(e.name);
        if (f == baseMap.end()) continue;
        const std::vector<uint32_t> sizes = blockSizes(f->second, e);
        uint64_t at = baseData[i];
        for (size_t b = 0; b < sizes.size(); b++) {
            baseBlocks.emplace(blockKey(f->second.blocks[b].hash, sizes[b], b + 1 == sizes.size(), e.method), at);
            at += sizes[b];
        }
    }

    // 4. The new package piece by piece.
    std::vector<Piece> pieces;
    std::vector<uint8_t> made;
    const auto makeOrFetch = [&](uint64_t at, const std::vector<uint8_t>& bytes, uint64_t length) {
        if (madeHeaders && bytes.size() == length) {
            add(pieces, Piece::made, at, length, made.size());
            made.insert(made.end(), bytes.begin(), bytes.end());
        } else {
            add(pieces, Piece::fetched, at, length, at);
        }
    };
    if (!entries.empty()) add(pieces, Piece::fetched, 0, entries[0].offset, 0);
    for (size_t i = 0; i < entries.size(); i++) {
        const Entry& e = entries[i];
        const uint64_t spanEnd = i + 1 < entries.size() ? entries[i + 1].offset : directoryAt;
        if (spanEnd < e.offset) {
            error = "the new package: entries out of order at " + e.name;
            return false;
        }
        const auto mapped = newMap.find(e.name);
        const uint64_t headerSize = mapped != newMap.end() && mapped->second.headerSize ? mapped->second.headerSize : 30 + e.name.size();
        // (Not laid out as the block map says, or a local header of a size nothing says -- the base's are not as their central
        // directory: downloaded whole.)
        if (e.offset + headerSize + e.compressed > spanEnd || (!madeHeaders && (mapped == newMap.end() || !mapped->second.headerSize))) {
            add(pieces, Piece::fetched, e.offset, spanEnd - e.offset, e.offset);
            stats.fetchedEntries++;
            continue;
        }
        const uint64_t data = e.offset + headerSize, tail = spanEnd - data - e.compressed;
        makeOrFetch(e.offset, localHeader(e), headerSize);
        // Its data: the base's entry of the same content; else the blocks of it the base has; else downloaded.
        const auto content = std::make_tuple(e.crc, e.compressed, e.size, e.method);
        const auto named = baseByName.find(e.name);
        size_t same = SIZE_MAX;
        if (named != baseByName.end() && std::make_tuple(baseEntries[named->second].crc, baseEntries[named->second].compressed,
                                                         baseEntries[named->second].size, baseEntries[named->second].method) == content)
            same = named->second;
        else if (const auto any = baseByContent.find(content); any != baseByContent.end())
            same = any->second;
        if (same != SIZE_MAX) {
            add(pieces, Piece::base, data, e.compressed, baseData[same]);
            stats.sameEntries++;
        } else {
            std::vector<uint32_t> sizes;
            if (mapped != newMap.end()) sizes = blockSizes(mapped->second, e);
            bool any = false;
            uint64_t at = data;
            for (size_t b = 0; b < sizes.size(); b++) {
                const auto found = baseBlocks.find(blockKey(mapped->second.blocks[b].hash, sizes[b], b + 1 == sizes.size(), e.method));
                if (found != baseBlocks.end()) {
                    add(pieces, Piece::base, at, sizes[b], found->second);
                    any = true;
                } else {
                    add(pieces, Piece::fetched, at, sizes[b], at);
                }
                at += sizes[b];
            }
            if (sizes.empty()) add(pieces, Piece::fetched, data, e.compressed, data);
            (any ? stats.blockEntries : stats.fetchedEntries)++;
        }
        if (tail) makeOrFetch(data + e.compressed, (e.flags & 8) ? dataDescriptor(e, tail) : std::vector<uint8_t>(), tail);
    }
    add(pieces, Piece::fetched, directoryAt, size - directoryAt, directoryAt);

    // What is at hand already is not downloaded again.
    for (Piece& p : pieces) {
        if (p.kind != Piece::fetched) continue;
        for (const auto& k : known)
            if (p.at >= k.first && p.at + p.length <= k.first + k.second.size()) p.kind = Piece::known;
    }
    // The rest in few requests.
    std::vector<std::pair<uint64_t, uint64_t>> requests; // [from, end)
    for (const Piece& p : pieces) {
        if (p.kind == Piece::base) stats.reused += p.length;
        if (p.kind == Piece::made) stats.made += p.length;
        if (p.kind != Piece::fetched) continue;
        if (!requests.empty() && p.at - requests.back().second <= mergeGap)
            requests.back().second = p.at + p.length;
        else
            requests.emplace_back(p.at, p.at + p.length);
    }
    stats.download = downloaded;
    for (const auto& r : requests) stats.download += r.second - r.first;
    stats.requests += unsigned(requests.size());
    if (planned && !planned(stats)) {
        if (error.empty()) error = "given up";
        return false;
    }

    // 5. The file written front to back: what the base and this have between the requests, each request as it comes.
    Writer writer(out, written);
    if (!writer.ok()) {
        error = format("the package could not be made (error %lu)", GetLastError());
        return false;
    }
    bool ok = true;
    std::vector<uint8_t> buffer(1u << 20);
    size_t next = 0; // the first piece not written yet
    const auto writeUpTo = [&](uint64_t until) {
        while (ok && next < pieces.size() && pieces[next].at < until) {
            const Piece& p = pieces[next];
            const uint64_t from = std::max(p.at, writer.at()), to = std::min(p.at + p.length, until);
            if (from < to) {
                if (p.kind == Piece::fetched) {
                    error = "a piece to download outside every request";
                    ok = false;
                    break;
                }
                if (p.kind == Piece::made) {
                    ok = writer.write(made.data() + (p.from + (from - p.at)), size_t(to - from), error);
                } else if (p.kind == Piece::known) {
                    for (const auto& k : known)
                        if (from >= k.first && to <= k.first + k.second.size()) {
                            ok = writer.write(k.second.data() + (from - k.first), size_t(to - from), error);
                            break;
                        }
                } else {
                    for (uint64_t at = from; ok && at < to;) {
                        const size_t n = size_t(std::min<uint64_t>(buffer.size(), to - at));
                        if (!readBase(p.from + (at - p.at), buffer.data(), n)) {
                            error = format("the base could not be read at %llu", static_cast<unsigned long long>(p.from + (at - p.at)));
                            ok = false;
                            break;
                        }
                        ok = writer.write(buffer.data(), n, error);
                        at += n;
                    }
                }
                if (ok && writer.at() != to) {
                    error = "a piece at hand could not be found";
                    ok = false;
                }
            }
            if (p.at + p.length > until) break;
            next++;
        }
    };
    for (const auto& r : requests) {
        writeUpTo(r.first);
        if (!ok) break;
        if (writer.at() != r.first) {
            error = "the pieces do not meet";
            ok = false;
            break;
        }
        std::string why;
        const bool came_ = fetch(r.first, r.second - 1, [&](const uint8_t* p, uint32_t n) {
            if (writer.at() + n > r.second || !writer.write(p, n, error)) return false;
            downloaded += n;
            if (came) came(downloaded);
            return true;
        }, why);
        if (!came_ || writer.at() != r.second) {
            if (error.empty())
                error = !why.empty() ? why : format("%llu of %llu bytes came", static_cast<unsigned long long>(writer.at() - r.first),
                                                    static_cast<unsigned long long>(r.second - r.first));
            ok = false;
            break;
        }
        while (next < pieces.size() && pieces[next].at + pieces[next].length <= r.second) next++;
    }
    if (ok) writeUpTo(size);
    if (ok && writer.at() != size) {
        error = format("the package came to %llu bytes, not %llu", static_cast<unsigned long long>(writer.at()), static_cast<unsigned long long>(size));
        ok = false;
    }
    if (ok) ok = writer.flush(error);
    writer.close();
    if (!ok) DeleteFileW(out.c_str());
    return ok;
}

} // namespace megler::app::ownDelta
