// Megler's own update downloaded in part (issue #105; the owner's wish, 2026-12-14): of a newer release's package only what
// differs from a package of Megler this one still has, the rest copied from that one, and the new package put together
// byte for byte as GitHub has it -- then checked whole against GitHub's SHA-256 (ui/Ota.cpp), and downloaded whole where
// anything fails. No server of its own and no change to how releases are published: what it needs is in every package.
//
// A package (.appx) is a ZIP archive whose every file is deflated in 64 KB blocks, each block ended by a flush, so that a
// block's compressed bytes depend on that block's bytes alone; AppxBlockMap.xml, an entry of the package itself, names each
// file's blocks by the SHA-256 of their bytes and their compressed sizes, and its local header's size. So:
//
//   1. The new package's end and central directory are read with HTTP Range requests (GitHub's assets answer one range a
//      request, 206, also after the redirect to its CDN; "bytes=-N" and several ranges in one request are refused), then
//      its AppxBlockMap.xml's entry.
//   2. The base -- the package this Megler was installed from, kept for it (ui/Ota.cpp: LocalState\update\base, or the one
//      copied to Pictures\Megler) -- is read the same way from the disk.
//   3. Each entry of the new package is laid against the base: an entry of the same CRC-32, sizes and compression has the
//      same compressed bytes, which are copied from the base; of a file that changed, each block whose hash, compressed
//      size and place (the file's last block or not) a block of the base has is copied, and the rest downloaded. Its local
//      header and data descriptor are made from the central directory -- where the base's own are made so to the byte; else
//      they are downloaded too. What is downloaded is coalesced into few requests (a gap of up to mergeGap between two
//      pieces is downloaded rather than asked for apart), and the package's end, its central directory and the block map
//      already read are written as they came.
//   4. The file is written in the new package's layout at once (each piece at its place), its size the new package's.
//
// Between 0.1.0.884 and 885 (ARM, 378 MB as Megler counts them) that is 10.1 MB in 12 requests.
//
// Tested by core/tests/mg_shell_windows.cpp on packages made there (entries changed, added, removed, moved, stored and
// deflated, a block changed in a file), a range reader over a file, and the result compared byte for byte.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace megler::app::ownDelta {

/// An entry of a ZIP archive's central directory.
struct Entry {
    std::string name;
    uint16_t version = 0, flags = 0, method = 0, time = 0, date = 0; // version needed to extract; general purpose flags
    uint32_t crc = 0;
    uint64_t compressed = 0, size = 0, offset = 0; // offset: of its local header
};

/// Where an archive's central directory is, from its last bytes (`tail`, `n` of them, which end at the end of a file of
/// `fileSize` bytes): the end record, and ZIP64's where the end record says 0xFFFFFFFF.
bool findDirectory(const uint8_t* tail, size_t n, uint64_t fileSize, uint64_t& offset, uint64_t& length, std::string& error);
/// The central directory's entries (ZIP64's extra field read).
bool readDirectory(const uint8_t* bytes, size_t n, std::vector<Entry>& out, std::string& error);

/// A file of AppxBlockMap.xml: its size, its local header's size, and its blocks (the hash as the map writes it; the
/// compressed size, 0 where the map gives none, a stored file's).
struct Block {
    std::string hash;
    uint32_t size = 0;
};
struct MappedFile {
    uint64_t size = 0;
    uint32_t headerSize = 0;
    std::vector<Block> blocks;
};
/// AppxBlockMap.xml's files by their names in the archive ('/' between folders, as the central directory has them).
std::map<std::string, MappedFile> readBlockMap(const std::string& xml);
/// A raw deflate stream inflated, `size` bytes of it expected.
bool inflateRaw(const uint8_t* in, size_t n, uint64_t size, std::string& out);

/// The local header an entry's central directory record makes, as makeappx writes it: no extra field; the CRC-32 and the
/// sizes 0 where a data descriptor follows the data (general purpose flag 8). Empty where it cannot be made so.
std::vector<uint8_t> localHeader(const Entry& e);
/// The data descriptor of `length` bytes (24: ZIP64's, 16: ZIP's, each with its signature; 20 and 12 without) after an
/// entry's data. Empty for another length.
std::vector<uint8_t> dataDescriptor(const Entry& e, uint64_t length);

/// The base package's bytes at `offset`; false where they cannot be read.
using ReadBase = std::function<bool(uint64_t offset, void* to, size_t size)>;
/// The new package's bytes `from` to `last` (inclusive) handed to `sink` as they come, with one HTTP Range request (ui/Ota.cpp,
/// getRange); `sink` returns false to stop. False with `error` where they did not all come.
using Sink = std::function<bool(const uint8_t*, uint32_t)>;
using Fetch = std::function<bool(uint64_t from, uint64_t last, const Sink& sink, std::string& error)>;

/// Two pieces to download closer than this are one request.
constexpr uint64_t mergeGap = 64 * 1024;

/// What a partial download is, and was.
struct Stats {
    uint64_t size = 0;       // the new package's
    uint64_t download = 0;   // bytes to download, its reading included (the end, the central directory, the block map)
    uint64_t reused = 0;     // bytes copied from the base
    uint64_t made = 0;       // bytes made: local headers and data descriptors
    unsigned requests = 0;   // HTTP requests, its reading's included
    unsigned entries = 0, sameEntries = 0, blockEntries = 0, fetchedEntries = 0;
    bool madeHeaders = false; // local headers made from the central directory (the base's are so to the byte)
    std::string line() const;
};

/// The new package of `size` bytes put together at `out` from the base (`readBase`, `baseSize` bytes) and what `fetch`
/// downloads of the new one. `planned` is told what it will take once the archives are read (it returns false to give it up:
/// the caller's Stop, or a download too big to be worth it); `came` the bytes downloaded so far, its reading's included;
/// `written` every byte of the file in order as it is written (for its SHA-256: not read again after). False with `error`
/// where anything failed (`out` removed then); true leaves the file there unchecked: its SHA-256 is the caller's to compare
/// with GitHub's.
bool build(const ReadBase& readBase, uint64_t baseSize, const Fetch& fetch, uint64_t size, const std::wstring& out,
           const std::function<bool(const Stats&)>& planned, const std::function<void(uint64_t)>& came,
           const std::function<void(const uint8_t*, size_t)>& written, Stats& stats, std::string& error);

} // namespace megler::app::ownDelta
