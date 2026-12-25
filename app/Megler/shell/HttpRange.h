// A file fetched over HTTP a range at a time (Windows.Web.Http), and a download that goes on from where it stopped: Megler's
// own update (ui/Ota.cpp) keeps what had come of its package in the .part file beside it and asks GitHub for the rest with
// a Range header, after a broken connection and at the next start, instead of fetching the whole few hundred MB again
// (issue #105: on a link that breaks, a download that failed at 80% cost all of it again). GitHub's release assets answer a
// Range after the redirect to their CDN with 206 and a Content-Range; one range a request (a header of several is refused,
// "501 Unsupported client range"). Tested by core/tests/mg_shell_windows.cpp against a server of its own that breaks off.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace megler::app::httpRange {

/// The last byte of a range that runs to the end of the file.
constexpr uint64_t toEnd = UINT64_MAX;

/// A response's Content-Range, "bytes 100-199/1000": its first and last byte and the file's size (0 for "/*", not known).
struct ContentRange {
    uint64_t first = 0, last = 0, total = 0;
};

/// "bytes 100-199/1000" (or "/*"), with or without spaces around; nothing for any other value -- "bytes */1000" too, which
/// is a 416's, or a last byte before the first.
inline std::optional<ContentRange> parseContentRange(const std::string& value) {
    size_t at = 0;
    auto spaces = [&] {
        while (at < value.size() && (value[at] == ' ' || value[at] == '\t')) at++;
    };
    auto number = [&](uint64_t& out) {
        const size_t from = at;
        out = 0;
        while (at < value.size() && value[at] >= '0' && value[at] <= '9') {
            const uint64_t digit = uint64_t(value[at] - '0');
            if (out > (UINT64_MAX - digit) / 10) return false;
            out = out * 10 + digit;
            at++;
        }
        return at > from;
    };
    spaces();
    if (value.compare(at, 5, "bytes") != 0) return std::nullopt;
    at += 5;
    spaces();
    ContentRange r;
    if (!number(r.first)) return std::nullopt;
    spaces();
    if (at >= value.size() || value[at] != '-') return std::nullopt;
    at++;
    spaces();
    if (!number(r.last) || r.last < r.first) return std::nullopt;
    spaces();
    if (at >= value.size() || value[at] != '/') return std::nullopt;
    at++;
    spaces();
    if (at < value.size() && value[at] == '*') {
        at++;
    } else if (!number(r.total) || r.total <= r.last) {
        return std::nullopt;
    }
    spaces();
    return at == value.size() ? std::optional<ContentRange>(r) : std::nullopt;
}

/// The Range header's value for bytes `from` to `last` (toEnd: to the end), "bytes=100-" or "bytes=100-199"; empty for the
/// whole file (from 0 to the end), which is asked with no Range at all.
inline std::string rangeValue(uint64_t from, uint64_t last) {
    if (from == 0 && last == toEnd) return {};
    return "bytes=" + std::to_string(from) + "-" + (last == toEnd ? std::string() : std::to_string(last));
}

/// Where a download whose .part holds `have` bytes goes on, for a file of `size` bytes (0: not known): from there, or from
/// the start where the .part is longer than the file can be.
inline uint64_t resumeFrom(uint64_t have, uint64_t size) { return size && have > size ? 0 : have; }

/// How long to wait before attempt `attempt` (1, 2...) of a download after one that broke off and brought nothing:
/// 2, 4, 8, 16, then 30 seconds.
inline uint32_t retryDelayMs(int attempt) {
    if (attempt < 1) return 0;
    if (attempt >= 5) return 30000;
    return 1000u << attempt;
}

/// A client for these requests: its User-Agent, and what says it is to stop (Stop pressed); a stop is looked for every
/// 200 ms while it waits.
struct Client {
    std::string userAgent;
    std::function<bool()> stopped;
};

/// What one request of a range gave.
enum class Got {
    ok,       // the range came whole, as asked
    stopped,  // `stopped` said so, or the sink refused more (no error)
    failed,   // `error` says why: not reached, broke off, an answer that is not the range asked
};

/// One GET of `url`'s bytes `from` to `last` (toEnd: to the end), one range: each piece as it comes to `sink` (false from it
/// stops). A range is taken only from a 206 whose Content-Range starts at `from` and ends where it was asked to (at the
/// file's end for toEnd); the whole file (from 0 to the end) from a 200 as well. `total` is the file's size where the
/// answer says it (Content-Range's or a 200's length), else 0; `status` the HTTP status (0 where none came). A range that
/// came short of what its answer promised is `failed`, with what had come given to `sink`.
Got get(const Client& client, const std::string& url, uint64_t from, uint64_t last,
        const std::function<bool(const uint8_t* data, uint32_t n)>& sink, uint64_t& total, int& status, std::string& error);

/// A file downloaded into `part`, going on from what it already holds: what is there is kept, its SHA-256 counted, and the
/// rest asked for with a Range; a connection that breaks off is asked again from where it stopped, `attempts` times in a row
/// where nothing comes (each attempt that brings bytes starts the count anew), waiting retryDelayMs between. A .part longer
/// than `size`, or a server that answers a range with the whole file, starts it over. Done when the file is `size` bytes
/// (where `size` is 0, when the server says it is over), `sha256` its SHA-256 in lowercase hex. `progress` is told the bytes
/// the file has, now and as they come. What it holds stays in `part` when it fails or is stopped.
struct Download {
    Got outcome = Got::failed;
    uint64_t got = 0;      // the bytes `part` holds
    uint64_t resumedAt = 0; // where this download went on from (0: from the start)
    int requests = 0;      // GETs made
    std::string sha256;    // lowercase hex, when done
    std::string error;
};
Download download(const Client& client, const std::string& url, const std::wstring& part, uint64_t size, int attempts,
                  const std::function<void(uint64_t got)>& progress);

/// A file's SHA-256 in lowercase hex, empty where it could not be read.
std::string sha256OfFile(const std::wstring& path);

} // namespace megler::app::httpRange
