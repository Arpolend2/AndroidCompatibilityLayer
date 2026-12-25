// A file fetched over HTTP a range at a time, and a download that goes on from where it stopped (shell/HttpRange.h).
#include "pch.h"

#include "shell/HttpRange.h"

#include "shell/Files.h"
#include "shell/Strings.h"

#include <bcrypt.h>

#include <vector>

namespace megler::app::httpRange {

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Storage::Streams;
using namespace winrt::Windows::Web::Http;

namespace {

/// A client that keeps nothing it fetches in the package's internet cache (AC\INetCache: the OTA's 373 MB package stayed
/// there on a Lumia 650, package 663), and takes the bytes as they are sent: a range is of the file's own bytes.
HttpClient uncachedClient(const std::string& userAgent) {
    using namespace winrt::Windows::Web::Http::Filters;
    HttpBaseProtocolFilter filter;
    filter.CacheControl().WriteBehavior(HttpCacheWriteBehavior::NoCache);
    filter.CacheControl().ReadBehavior(HttpCacheReadBehavior::MostRecent);
    filter.AutomaticDecompression(false);
    HttpClient client(filter);
    if (!userAgent.empty()) client.DefaultRequestHeaders().UserAgent().TryParseAdd(widen(userAgent));
    return client;
}

/// `op` waited for, `stopped` looked at every 200 ms: false where it said so (the operation cancelled). (Not C++/WinRT's
/// wait_for in a loop: each call of it sets the operation's Completed handler, which is set once.)
template <typename Async> bool waitFor(Async const& op, const std::function<bool()>& stopped) {
    struct Ended {
        winrt::handle event{CreateEventExW(nullptr, nullptr, CREATE_EVENT_MANUAL_RESET, EVENT_MODIFY_STATE | SYNCHRONIZE)};
    };
    auto ended = std::make_shared<Ended>();
    op.Completed([ended](auto const&, AsyncStatus) { SetEvent(ended->event.get()); });
    while (WaitForSingleObjectEx(ended->event.get(), 200, FALSE) == WAIT_TIMEOUT) {
        if (!stopped || !stopped()) continue;
        op.Cancel();
        WaitForSingleObjectEx(ended->event.get(), 5000, FALSE);
        return false;
    }
    return !(stopped && stopped());
}

std::string said(hresult_error const& e) {
    std::string m = narrow(std::wstring(e.message()));
    while (!m.empty() && (m.back() == '\n' || m.back() == '\r' || m.back() == ' ' || m.back() == '.')) m.pop_back();
    return m;
}

/// SHA-256 counted as the bytes come (BCrypt).
class Sha256 {
public:
    Sha256() { reset(); }
    ~Sha256() { close(); }
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;
    void reset() {
        close();
        if (BCryptOpenAlgorithmProvider(&alg_, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) alg_ = nullptr;
        if (alg_ && BCryptCreateHash(alg_, &hash_, nullptr, 0, nullptr, 0, 0) != 0) hash_ = nullptr;
    }
    bool add(const uint8_t* data, uint32_t n) { return hash_ && BCryptHashData(hash_, const_cast<PUCHAR>(data), n, 0) == 0; }
    std::string hex() {
        uint8_t sum[32];
        if (!hash_ || BCryptFinishHash(hash_, sum, sizeof sum, 0) != 0) return {};
        static const char digits[] = "0123456789abcdef";
        std::string out;
        for (uint8_t b : sum) {
            out += digits[b >> 4];
            out += digits[b & 15];
        }
        return out;
    }

private:
    void close() {
        if (hash_) BCryptDestroyHash(hash_);
        if (alg_) BCryptCloseAlgorithmProvider(alg_, 0);
        hash_ = nullptr;
        alg_ = nullptr;
    }
    BCRYPT_ALG_HANDLE alg_ = nullptr;
    BCRYPT_HASH_HANDLE hash_ = nullptr;
};

/// The first `n` bytes of file `path` counted into `hash`; false where they could not all be read.
bool hashFile(const std::wstring& path, uint64_t n, Sha256& hash) {
    winrt::file_handle in{CreateFile2(path.c_str(), GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, nullptr)};
    if (!in) return false;
    std::vector<uint8_t> buffer(1u << 20);
    while (n) {
        DWORD got = 0;
        const DWORD want = DWORD(n < buffer.size() ? n : buffer.size());
        if (!ReadFile(in.get(), buffer.data(), want, &got, nullptr) || !got) return false;
        if (!hash.add(buffer.data(), got)) return false;
        n -= got;
    }
    return true;
}

/// Waits `ms`, looking at `stopped` every 200 ms: false where it said so.
bool pause(uint32_t ms, const std::function<bool()>& stopped) {
    for (uint32_t waited = 0; waited < ms; waited += 200) {
        if (stopped && stopped()) return false;
        Sleep(200);
    }
    return !(stopped && stopped());
}

} // namespace

std::string sha256OfFile(const std::wstring& path) {
    Sha256 hash;
    return hashFile(path, files::size(path), hash) ? hash.hex() : std::string();
}

Got get(const Client& c, const std::string& url, uint64_t from, uint64_t last,
        const std::function<bool(const uint8_t* data, uint32_t n)>& sink, uint64_t& total, int& status, std::string& error) {
    total = 0;
    status = 0;
    const std::string range = rangeValue(from, last);
    try {
        HttpClient client = uncachedClient(c.userAgent);
        HttpRequestMessage request(HttpMethod::Get(), Uri(widen(url)));
        if (!range.empty() && !request.Headers().TryAppendWithoutValidation(L"Range", widen(range))) {
            error = "the Range header could not be set";
            return Got::failed;
        }
        auto asked = client.SendRequestAsync(request, HttpCompletionOption::ResponseHeadersRead);
        if (!waitFor(asked, c.stopped)) return Got::stopped;
        HttpResponseMessage response = asked.GetResults();
        status = int(response.StatusCode());
        const auto headers = response.Content().Headers();
        uint64_t expected = 0; // the bytes this answer is to bring, 0: not known (a 200 with no length, to its end)
        bool bounded = false;
        if (status == 206) {
            std::optional<ContentRange> got;
            if (headers.HasKey(L"Content-Range")) got = parseContentRange(narrow(std::wstring(headers.Lookup(L"Content-Range"))));
            if (!got) {
                error = "a 206 with no Content-Range that can be read";
                return Got::failed;
            }
            if (got->first != from || (last != toEnd && got->last != last) || (last == toEnd && got->total && got->last + 1 != got->total)) {
                error = format("the server answered bytes %llu-%llu for %s", (unsigned long long)got->first, (unsigned long long)got->last,
                               range.c_str());
                return Got::failed;
            }
            total = got->total;
            expected = got->last - got->first + 1;
            bounded = true;
        } else if (status == 200 && range.empty()) {
            if (auto length = headers.ContentLength()) {
                total = length.Value();
                expected = total;
                bounded = true;
            }
        } else if (status == 200) {
            error = "the server answered the range " + range + " with the whole file";
            return Got::failed;
        } else {
            error = format("the server answered %d", status);
            return Got::failed;
        }
        auto opening = response.Content().ReadAsInputStreamAsync();
        if (!waitFor(opening, c.stopped)) return Got::stopped;
        IInputStream input = opening.GetResults();
        Buffer buffer(1u << 20);
        uint64_t came = 0;
        for (;;) {
            uint32_t want = buffer.Capacity();
            if (bounded && expected - came < want) want = uint32_t(expected - came);
            if (bounded && !want) break;
            auto reading = input.ReadAsync(buffer, want, InputStreamOptions::Partial);
            if (!waitFor(reading, c.stopped)) return Got::stopped;
            IBuffer chunk = reading.GetResults();
            const uint32_t n = chunk.Length();
            if (!n) break;
            came += n;
            if (!sink(chunk.data(), n)) return Got::stopped;
        }
        if (bounded && came < expected) {
            error = format("the answer broke off after %llu of its %llu bytes", (unsigned long long)came, (unsigned long long)expected);
            return Got::failed;
        }
        return Got::ok;
    } catch (hresult_error const& e) {
        if (c.stopped && c.stopped()) return Got::stopped;
        error = format("the download broke off (0x%08x %s)", unsigned(e.code()), said(e).c_str());
        return Got::failed;
    }
}

Download download(const Client& c, const std::string& url, const std::wstring& part, uint64_t size, int attempts,
                  const std::function<void(uint64_t got)>& progress) {
    Download d;
    Sha256 hash;
    uint64_t from = resumeFrom(files::exists(part) ? files::size(part) : 0, size);
    if (from && !hashFile(part, from, hash)) {
        hash.reset();
        from = 0;
    }
    winrt::file_handle out{CreateFile2(part.c_str(), GENERIC_WRITE, FILE_SHARE_READ, OPEN_ALWAYS, nullptr)};
    if (!out) {
        d.error = format("%s could not be made (error %lu)", narrow(part).c_str(), GetLastError());
        return d;
    }
    // (What lies after what is kept goes: a .part longer than the file, or one that is started over.)
    auto cutAt = [&](uint64_t at) {
        LARGE_INTEGER to;
        to.QuadPart = LONGLONG(at);
        return SetFilePointerEx(out.get(), to, nullptr, FILE_BEGIN) && SetEndOfFile(out.get());
    };
    if (!cutAt(from)) {
        d.error = format("%s could not be cut to %llu bytes (error %lu)", narrow(part).c_str(), (unsigned long long)from, GetLastError());
        return d;
    }
    d.got = d.resumedAt = from;
    if (progress) progress(d.got);
    bool startedOver = false;
    std::string writeError;
    int idle = 0; // attempts in a row that brought nothing
    for (;;) {
        if (size && d.got == size) break;
        uint64_t total = 0, before = d.got;
        int status = 0;
        std::string error;
        d.requests++;
        const Got got = get(c, url, d.got, toEnd,
                            [&](const uint8_t* data, uint32_t n) {
                                DWORD written = 0;
                                if (!WriteFile(out.get(), data, n, &written, nullptr) || written != n) {
                                    writeError = format("the file could not be written (error %lu)", GetLastError());
                                    return false;
                                }
                                hash.add(data, n);
                                d.got += n;
                                if (progress) progress(d.got);
                                return true;
                            },
                            total, status, error);
        if (!writeError.empty()) {
            d.error = writeError;
            return d;
        }
        if (got == Got::stopped) {
            d.outcome = Got::stopped;
            return d;
        }
        if (total && size && total != size) {
            d.error = format("the server's file is %llu bytes, not %llu", (unsigned long long)total, (unsigned long long)size);
            return d;
        }
        if (got == Got::ok) {
            if (!size || d.got == size) break;
            error = format("the file came short: %llu of %llu bytes", (unsigned long long)d.got, (unsigned long long)size);
        }
        // A range the server would not give (416: it is past the file's end; 200: it sends the whole file instead): once,
        // the file from its start.
        if ((status == 416 || (status == 200 && before > 0)) && d.got && !startedOver) {
            startedOver = true;
            hash.reset();
            if (!cutAt(0)) {
                d.error = format("%s could not be emptied (error %lu)", narrow(part).c_str(), GetLastError());
                return d;
            }
            d.got = d.resumedAt = 0;
            if (progress) progress(0);
            continue;
        }
        // An answer that will not change by asking again: not found, refused.
        if (status >= 400 && status < 500 && status != 408 && status != 429) {
            d.error = error;
            return d;
        }
        idle = d.got > before ? 1 : idle + 1;
        if (idle > attempts) {
            d.error = error;
            return d;
        }
        if (!pause(retryDelayMs(idle), c.stopped)) {
            d.outcome = Got::stopped;
            return d;
        }
    }
    FlushFileBuffers(out.get());
    d.sha256 = hash.hex();
    d.outcome = Got::ok;
    return d;
}

} // namespace megler::app::httpRange
