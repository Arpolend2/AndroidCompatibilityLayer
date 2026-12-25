#include "pch.h"

#include "shell/ReportPackage.h"

#include "shell/Files.h"
#include "shell/ReportScrub.h"
#include "shell/Strings.h"
#include "shell/ZipWriter.h"

// (The core's zlib, as shell/ZipWriter.cpp has it: zipEntry inflates.)
#include "../../../core/third_party/zlib/zlib.h"

#include <algorithm>
#include <cstring>
#include <ctime>

namespace megler::app::reports {

namespace {

const std::string partPrefix = "part ";
const std::string cutNoteStart = "[Megler: ";

/// Where the line after `at` begins (the text's end where there is none).
size_t nextLine(const std::string& text, size_t at) {
    const size_t nl = text.find('\n', at);
    return nl == std::string::npos ? text.size() : nl + 1;
}

/// Where a log's head ends: after headLines lines, headBytes at the most (at a line's end below that, where one is).
size_t headEnd(const std::string& text) {
    size_t at = 0;
    for (unsigned i = 0; i < headLines && at < text.size(); i++) {
        const size_t next = nextLine(text, at);
        if (next > headBytes) break;
        at = next;
    }
    return at;
}

/// The line put where lines were left out of a log's middle (it has no time: the worker passes over it).
std::string cutNote(uint64_t leftOut) {
    return cutNoteStart + format("%llu bytes of this log left out here to fit the report]\n", (unsigned long long)leftOut);
}

/// `file`'s middle cut by about `cut` bytes after its head (whole lines), a line saying so where they were. An earlier cut's
/// line, right after the head, goes with what is cut and its count is kept.
bool cutMiddle(ScrubbedFile& file, uint64_t cut) {
    std::string text;
    if (!files::read(file.path, text)) return false;
    const size_t head = headEnd(text);
    uint64_t before = 0;
    size_t from = head;
    if (text.compare(head, cutNoteStart.size(), cutNoteStart) == 0) {
        before = _strtoui64(text.c_str() + head + cutNoteStart.size(), nullptr, 10);
        from = nextLine(text, head);
    }
    if (from >= text.size()) return false;
    size_t to = from + size_t(std::min<uint64_t>(cut, text.size() - from));
    if (to > from) to = nextLine(text, to - 1);
    const std::string kept = text.substr(0, head) + cutNote(before + (to - from)) + text.substr(to);
    if (!files::write(file.path, kept)) return false;
    file.size = kept.size();
    file.trimmed = true;
    return true;
}

std::string segment(std::string s, size_t most) {
    for (char& c : s)
        if (!isalnum((unsigned char)c) && c != '.' && c != '_' && c != '-') c = '_';
    if (s.empty() || !isalnum((unsigned char)s[0])) s = "x" + s;
    return s.substr(0, most);
}

/// The ZIP of the logs, then report.json where there is one, into `out`.
bool makeZip(const std::vector<ScrubbedFile>& logs, const std::string& reportJson, const std::wstring& zipPath, std::string& out,
             std::string& error) {
    {
        ZipWriter zip(zipPath);
        for (const ScrubbedFile& f : logs) {
            std::string text;
            if (!files::read(f.path, text)) return error = "a scrubbed log could not be read back: " + f.name, false;
            if (!zip.add(f.name, text)) break;
        }
        if (zip.ok() && !reportJson.empty()) zip.add("report.json", reportJson);
        if (!zip.finish() || !zip.ok()) return error = "the ZIP could not be made: " + zip.error(), false;
    }
    const bool read = files::read(zipPath, out);
    files::remove(zipPath);
    return read || (error = "the ZIP could not be read back", false);
}

uint64_t blobOverhead(const crypto::RsaPublic& key) { return 2 + (key.bits() + 7) / 8 + 12 + 16; }

size_t partsFor(uint64_t blobBytes) { return size_t((blobBytes + v1::sliceBytes - 1) / v1::sliceBytes); }

} // namespace

std::string zipName(const std::string& name, bool folders) {
    std::vector<std::string> parts;
    size_t at = 0;
    while (at <= name.size()) {
        size_t slash = name.find_first_of("/\\", at);
        if (slash == std::string::npos) slash = name.size();
        if (slash > at) parts.push_back(name.substr(at, slash - at));
        at = slash + 1;
    }
    if (parts.empty()) parts.push_back("log");
    std::string file = parts.back();
    parts.pop_back();
    const auto ends = [&file](const char* tail) {
        const size_t n = strlen(tail);
        return file.size() >= n && _stricmp(file.c_str() + file.size() - n, tail) == 0;
    };
    // (A .log or .txt keeps its name; anything else is a text with .txt after its own: settings.ini.txt.)
    std::string extension = ".txt";
    if (ends(".log") || ends(".txt")) {
        extension = file.substr(file.size() - 4);
        for (char& c : extension) c = char(tolower((unsigned char)c));
        file.resize(file.size() - 4);
    }
    std::string folder;
    for (const std::string& p : parts) folder += (folder.empty() ? "" : ".") + p;
    if (!folders && !folder.empty()) {
        file = folder + "." + file;
        folder.clear();
    }
    std::string out = segment(file, 100 - extension.size()) + extension;
    return folder.empty() ? out : segment(folder, 100) + "/" + out;
}

uint64_t maxBlobBytes(size_t maxParts) { return uint64_t(maxParts) * v1::sliceBytes; }

bool scrubLogs(const std::vector<LogInput>& logs, const std::wstring& folder, std::vector<ScrubbedFile>& out, std::string& error,
               const std::function<void(uint64_t, uint64_t)>& progress) {
    out.clear();
    if (!files::makeDirectories(folder)) return error = format("the report's folder could not be made (error %lu)", GetLastError()), false;
    uint64_t total = 0, done = 0;
    for (const LogInput& log : logs) total += log.path.empty() ? log.text.size() : std::min(files::size(log.path), maxInputBytes);
    unsigned n = 0;
    for (const LogInput& log : logs) {
        ScrubbedFile f;
        f.name = log.name;
        f.keep = log.keep;
        f.path = folder + widen(format("\\%02u.txt", n++));
        std::string text;
        uint64_t skipped = 0;
        size_t head = 0;
        if (log.path.empty()) {
            text = log.text;
            f.originalSize = text.size();
        } else {
            f.originalSize = files::size(log.path);
            if (f.originalSize <= maxInputBytes) {
                if (!files::readRange(log.path, 0, f.originalSize, text)) continue; // gone meanwhile: left out
            } else {
                // Its head, then its end from the first whole line: the middle left out.
                std::string first, last;
                if (!files::readRange(log.path, 0, headBytes, first) || !files::readRange(log.path, f.originalSize - (maxInputBytes - headBytes),
                                                                                         maxInputBytes - headBytes, last))
                    continue;
                head = headEnd(first);
                first.resize(head);
                const size_t at = nextLine(last, 0);
                last.erase(0, at);
                skipped = f.originalSize - head - last.size();
                text = first + last;
            }
        }
        unsigned removed = 0;
        std::string scrubbed;
        if (skipped) {
            // (Scrubbed as one text, so that a value its head gave away is taken out of its end too; the line saying what was
            // left out put in afterwards.)
            std::string all = scrub::text(text, removed);
            const size_t at = headEnd(all);
            scrubbed = all.substr(0, at) + cutNote(skipped) + all.substr(at);
            f.trimmed = true;
        } else {
            scrubbed = scrub::text(text, removed);
        }
        f.removed = removed;
        if (!files::write(f.path, scrubbed)) return error = format("a scrubbed log could not be written (error %lu)", GetLastError()), false;
        f.size = scrubbed.size();
        out.push_back(f);
        done += log.path.empty() ? log.text.size() : std::min(f.originalSize, maxInputBytes);
        if (progress) progress(done, total);
    }
    return true;
}

bool fit(std::vector<ScrubbedFile>& logs, const crypto::RsaPublic& key, const std::wstring& zipPath, bool trim, Fitted& out,
         std::string& error, size_t maxParts) {
    out = Fitted();
    // (report.json is made after this, once the user has answered: room is kept for it.)
    const uint64_t limit = maxBlobBytes(maxParts) - reportReserve, overhead = blobOverhead(key);
    std::string zip;
    for (int round = 0;; round++) {
        if (!makeZip(logs, std::string(), zipPath, zip, error)) return false;
        const uint64_t blob = overhead + zip.size();
        out.zipBytes = zip.size();
        out.blobBytes = blob + 4096; // (with a report.json of some 4 KB)
        out.parts = partsFor(out.blobBytes);
        if (blob <= limit) return true;
        uint64_t plain = 0, trimmable = 0;
        for (const ScrubbedFile& f : logs) {
            plain += f.size;
            if (!f.keep) trimmable += f.size;
        }
        if (!trim || trimmable == 0 || round >= 8) {
            out.tooBig = true;
            return error = format("%llu bytes encrypted, more than %llu", (unsigned long long)blob, (unsigned long long)limit), false;
        }
        // As much plain text left out as the ZIP's ratio says is over, and a tenth more: the last files first while another
        // is left, then the middle of what is.
        const double ratio = double(zip.size()) / double(std::max<uint64_t>(plain, 1));
        uint64_t cut = uint64_t(double(blob - limit) / std::max(ratio, 0.01) * 1.1) + 4096;
        for (size_t i = logs.size(); i-- > 0 && cut > 0;) {
            ScrubbedFile& f = logs[i];
            if (f.keep) continue;
            const auto others = std::count_if(logs.begin(), logs.end(), [](const ScrubbedFile& g) { return !g.keep; });
            if (cut >= f.size && others > 1) {
                cut -= f.size;
                files::remove(f.path);
                logs.erase(logs.begin() + ptrdiff_t(i));
                out.trimmed = true;
                continue;
            }
            const uint64_t here = std::min(cut, f.size);
            if (!cutMiddle(f, here)) continue;
            cut -= here;
            out.trimmed = true;
        }
    }
}

Json filesList(const std::vector<ScrubbedFile>& logs) {
    Json list = Json::array();
    for (const ScrubbedFile& f : logs) {
        std::string text;
        files::read(f.path, text);
        Json entry = Json::object();
        entry["name"] = f.name;
        entry["size"] = (unsigned long long)text.size();
        entry["sha256"] = crypto::hex(crypto::sha256(text));
        list.push(entry);
    }
    return list;
}

bool seal(const std::vector<ScrubbedFile>& logs, const std::string& reportJson, const std::string& reportId, const crypto::RsaPublic& key,
          const std::wstring& zipPath, Sealed& out, std::string& error, size_t maxParts) {
    out = Sealed();
    out.reportId = reportId;
    if (reportJson.size() > (256u << 10)) return error = "report.json is larger than 256 KB", false;
    std::string zip;
    if (!makeZip(logs, reportJson, zipPath, zip, error)) return false;
    out.zipBytes = zip.size();
    if (blobOverhead(key) + zip.size() > maxBlobBytes(maxParts)) {
        out.tooBig = true;
        return error = format("%llu bytes encrypted, more than %llu", (unsigned long long)(blobOverhead(key) + zip.size()),
                              (unsigned long long)maxBlobBytes(maxParts)),
               false;
    }
    // The blob: the AES key wrapped, the nonce, the ZIP encrypted with its tag.
    const std::string aesKey = crypto::randomBytes(32), nonce = crypto::randomBytes(12);
    if (aesKey.size() != 32 || nonce.size() != 12) return error = "Windows gave no random bytes", false;
    std::string wrapped, ciphertext;
    if (!crypto::rsaOaepEncrypt(key, aesKey, wrapped, error) || !crypto::aesGcmEncrypt(aesKey, nonce, zip, ciphertext, error)) return false;
    out.blob.clear();
    out.blob += char((wrapped.size() >> 8) & 0xFF);
    out.blob += char(wrapped.size() & 0xFF);
    out.blob += wrapped + nonce + ciphertext;
    out.ctSha256 = crypto::hex(crypto::sha256(out.blob));
    for (size_t at = 0; at < out.blob.size(); at += v1::sliceBytes) out.parts.push_back(crypto::base64(std::string_view(out.blob).substr(at, v1::sliceBytes)));
    return true;
}

std::string newReportId() {
    const std::string bytes = crypto::randomBytes(16);
    return bytes.size() == 16 ? crypto::hex(bytes) : std::string();
}

std::string utcIso(int64_t seconds) {
    const std::time_t t = std::time_t(seconds);
    std::tm utc = {};
    gmtime_s(&utc, &t);
    return format("%04d-%02d-%02dT%02d:%02d:%02dZ", utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec);
}

std::string signedBytes(const Json& report) {
    Json unsignedReport = report;
    unsignedReport.erase("sig");
    return unsignedReport.dump();
}

Outgoing outgoing(const Json& header, const Sealed& sealed) {
    Outgoing o;
    o.reportId = sealed.reportId;
    o.title = "report v1 " + sealed.reportId;
    o.body = "```json\n" + header.dump() + "\n```";
    const size_t n = sealed.parts.size();
    for (size_t i = 0; i < n; i++) o.comments.push_back(partPrefix + format("%u/%u\n", unsigned(i + 1), unsigned(n)) + sealed.parts[i]);
    return o;
}

bool readBack(const std::string& title, const std::string& body, const std::vector<std::string>& comments, Json& header, std::string& blob,
              std::string& error) {
    if (title.rfind("report v1 ", 0) != 0 || title.size() != 10 + 32 || title.find_first_not_of("0123456789abcdef", 10) != std::string::npos)
        return error = "not a v1 report's title", false;
    const std::string id = title.substr(10);
    // (As the worker reads it: blanks around the block, and \r\n line ends, taken.)
    std::string b = body;
    while (!b.empty() && (b.back() == '\n' || b.back() == '\r' || b.back() == ' ' || b.back() == '\t')) b.pop_back();
    while (!b.empty() && (b.front() == '\n' || b.front() == '\r' || b.front() == ' ' || b.front() == '\t')) b.erase(b.begin());
    const std::string open = "```json", close = "```";
    if (b.rfind(open, 0) != 0 || b.size() < open.size() + close.size() + 2 || b.compare(b.size() - close.size(), close.size(), close) != 0)
        return error = "the body is not one ```json block", false;
    const size_t start = b.find('\n');
    if (start == std::string::npos) return error = "the body is not one ```json block", false;
    if (!Json::parse(std::string_view(b).substr(start + 1, b.size() - close.size() - start - 1), header, &error) || !header.isObject())
        return error = "the header is no JSON object: " + error, false;
    if (header.get("report_id").asString() != id) return error = "the title's report_id is not the header's", false;
    const size_t n = size_t(header.get("log").get("parts").asInt());
    if (n == 0 || n != comments.size()) return error = format("%u parts said, %u there", unsigned(n), unsigned(comments.size())), false;
    blob.clear();
    for (size_t i = 0; i < n; i++) {
        const std::string head = partPrefix + format("%u/%u", unsigned(i + 1), unsigned(n));
        const std::string& c = comments[i];
        if (c.rfind(head, 0) != 0) return error = format("part %u is not where it should be", unsigned(i + 1)), false;
        const size_t line = c.find('\n');
        std::string slice;
        if (line == std::string::npos || !crypto::unbase64(std::string_view(c).substr(line + 1), slice))
            return error = format("part %u is not base64", unsigned(i + 1)), false;
        if (i + 1 < n && slice.size() != v1::sliceBytes) return error = format("part %u is %u bytes", unsigned(i + 1), unsigned(slice.size())), false;
        blob += slice;
    }
    if (crypto::hex(crypto::sha256(blob)) != header.get("log").get("ct_sha256").asString()) return error = "the blob's SHA-256 is not the header's", false;
    return true;
}

bool openBlob(const std::string& blob, const crypto::RsaPrivate& key, std::string& zip, std::string& error) {
    if (blob.size() < 2) return error = "the blob is empty", false;
    const size_t wrappedSize = (size_t((unsigned char)blob[0]) << 8) | (unsigned char)blob[1];
    if (blob.size() < 2 + wrappedSize + 12 + 16) return error = "the blob is cut short", false;
    std::string aesKey;
    if (!crypto::rsaOaepDecrypt(key, std::string_view(blob).substr(2, wrappedSize), aesKey, error)) return false;
    const std::string_view nonce = std::string_view(blob).substr(2 + wrappedSize, 12);
    return crypto::aesGcmDecrypt(aesKey, nonce, std::string_view(blob).substr(2 + wrappedSize + 12), zip, error);
}

bool zipEntry(const std::string& zip, const std::string& name, std::string& out) {
    const auto u16 = [&zip](size_t at) { return uint32_t((unsigned char)zip[at]) | (uint32_t((unsigned char)zip[at + 1]) << 8); };
    const auto u32 = [&](size_t at) { return u16(at) | (u16(at + 2) << 16); };
    if (zip.size() < 22) return false;
    size_t eocd = zip.size() - 22;
    while (eocd > 0 && zip.compare(eocd, 4, "PK\x05\x06") != 0) eocd--;
    if (zip.compare(eocd, 4, "PK\x05\x06") != 0) return false;
    const uint32_t count = u16(eocd + 10);
    size_t at = u32(eocd + 16);
    for (uint32_t i = 0; i < count && at + 46 <= zip.size() && zip.compare(at, 4, "PK\x01\x02") == 0; i++) {
        const uint32_t method = u16(at + 10), compressed = u32(at + 20), size = u32(at + 24), nameLength = u16(at + 28), extra = u16(at + 30),
                       comment = u16(at + 32), local = u32(at + 42);
        if (zip.compare(at + 46, nameLength, name) == 0 && nameLength == name.size()) {
            if (local + 30 > zip.size()) return false;
            const size_t data = local + 30 + u16(local + 26) + u16(local + 28);
            if (data + compressed > zip.size()) return false;
            if (method == 0) {
                out = zip.substr(data, compressed);
                return out.size() == size;
            }
            if (method != 8) return false;
            out.assign(size, '\0');
            z_stream z{};
            if (inflateInit2(&z, -15) != Z_OK) return false;
            z.next_in = (Bytef*)zip.data() + data;
            z.avail_in = uInt(compressed);
            z.next_out = (Bytef*)&out[0];
            z.avail_out = uInt(size);
            const int r = inflate(&z, Z_FINISH);
            inflateEnd(&z);
            return r == Z_STREAM_END && z.total_out == size;
        }
        at += 46 + nameLength + extra + comment;
    }
    return false;
}

} // namespace megler::app::reports
