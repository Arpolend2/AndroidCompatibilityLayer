#include "pch.h"

#include "ui/Ota.h"

#include "shell/AppPackage.h"
#include "shell/ExtendedExecution.h"
#include "shell/Files.h"
#include "shell/HttpRange.h"
#include "shell/OwnDelta.h"
#include "shell/OwnUpdate.h"
#include "shell/Platform.h"
#include "shell/Settings.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "shell/Text.h"
#include "ui/AppShell.h"

#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Networking.Connectivity.h>
#include <winrt/Windows.Security.Cryptography.Core.h>
#include <winrt/Windows.Security.Cryptography.h>

#include <ctime>
#include <optional>

namespace megler::app::ui::ota {

using i18n::t;
using namespace winrt;
using namespace winrt::Windows::Data::Json;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Storage::Streams;
using namespace winrt::Windows::Web::Http;

namespace {

constexpr const wchar_t* releasesUrl = L"https://api.github.com/repos/Computershik73/megler-w10m/releases?per_page=30";
/// GitHub is asked at most this often, at start and while Megler is open (its API answers 60 asks an hour from one address
/// without a sign-in). Six hours kept a release from most people for half a day.
constexpr int64_t askEverySeconds = 3600;
/// Room for Windows to install the package once it is here, besides the package itself.
constexpr uint64_t installRoom = uint64_t(1200) << 20;
/// A newer Megler fetched with the browser: Pictures\Megler is looked in for its file this long from Download or Copy
/// Link, and this often.
constexpr uint64_t awaitMs = uint64_t(2) * 3600 * 1000, lookEveryMs = 10 * 1000;
/// What a release's assets' direct links begin with.
constexpr const char* downloadsUrl = "https://github.com/Computershik73/megler-w10m/releases/download/";

/// The newest Megler for this one on GitHub, newer than it.
struct Found {
    std::string version, tag, file, url, certificateUrl, sha256, notes;
    uint64_t size = 0;
};

enum class Step { idle, asking, found, offering, downloading, installing };

std::mutex gMutex;
Step gStep = Step::idle;
std::optional<Found> gFound;
std::string gSummary;           // Settings' line
std::string gDeclined;          // the version "Later" was said to, this start
bool gAskNow = false;           // Check Now: ask at the next poll, and offer even what "Later" was said to
bool gForced = false;           // ... the ask under way is one of those
bool gTidied = false;
std::atomic<uint64_t> gGot{0}, gTotal{0};
std::atomic<uint64_t> gFull{0}, gWritten{0}; // a partial download (shell/OwnDelta.h): the package's size, and how much of it is written
std::atomic<bool> gStop{false}; // the dialog's Stop: the download under way ends at its worker's next look
bool gGaveWay = false;          // ... ended so for the browser's download of it (awaitFile), not by Stop
std::mutex gSpeedMutex;
ownUpdate::Speed gSpeed;        // how fast the package comes (gSpeedMutex)

/// What went wrong with a newer Megler, said in a dialog at the next poll that has none up: it went into Settings' line
/// and the log alone, and a download that failed looked like one that never began.
struct Failure {
    std::string title, text;
    bool download = false; // its download, which can be tried again
    Found f;
};
std::optional<Failure> gFailure;

/// A newer Megler fetched with the browser (In Browser): how is shown, and from Download or Copy Link on its file is
/// looked for in Pictures\Megler (gMutex).
struct Awaited {
    Found f;
    std::wstring folder;          // Pictures\Megler, as the dialog names it
    bool asked = false;           // Download or Copy Link was pressed: the file is looked for,
    uint64_t until = 0, next = 0; // ... until then, and next then (GetTickCount64)
    bool looking = false;         // a look is under way on a worker thread
    bool show = false;            // its dialog is to be shown at the next poll that has none up
    std::string handed;           // the file Windows was asked to install, by its name, size and time: asked once for each
    std::string state;            // where the file stands, as the dialog and the Library's card say it
};
std::optional<Awaited> gAwaited;

std::wstring updateFolder() { return platform::localStateDirectory() + L"\\update"; }
std::wstring askedFile() { return platform::localStateDirectory() + L"\\ota-asked.txt"; }
std::wstring noteFile() { return platform::localStateDirectory() + L"\\update-browser.txt"; }

std::string userAgent() { return "Megler/" + appPackage::meglerVersion() + " (" + platform::deviceFamily() + ")"; }

/// A client that keeps nothing it fetches in Megler's internet cache (its package's AC\INetCache): HttpClient keeps what it
/// can there, and the 373 MB package of 639 that the OTA downloaded stayed in that cache on a Lumia 650 (package 663).
HttpClient uncachedClient() {
    using namespace winrt::Windows::Web::Http::Filters;
    HttpBaseProtocolFilter filter;
    filter.CacheControl().WriteBehavior(HttpCacheWriteBehavior::NoCache);
    filter.CacheControl().ReadBehavior(HttpCacheReadBehavior::MostRecent);
    return HttpClient(filter);
}

std::string clock() {
    const std::time_t now = std::time(nullptr);
    std::tm local = {};
    localtime_s(&local, &now);
    return format("%02d:%02d", local.tm_hour, local.tm_min);
}

void setSummary(const std::string& line) {
    std::lock_guard<std::mutex> lock(gMutex);
    gSummary = line;
}

/// What this Megler is on, as its texts name it.
const char* device() { return platform::deviceFamily() == "Windows.Mobile" ? "phone" : platform::isXbox() ? "console" : "computer"; }

/// Windows's word on an error without the line's end and the full stop it comes with.
std::string said(hresult_error const& e) {
    std::string text = narrow(e.message());
    while (!text.empty() && (text.back() == '\r' || text.back() == '\n' || text.back() == ' ' || text.back() == '.')) text.pop_back();
    return text;
}

/// When GitHub was last asked at start (seconds since 1970), 0 never.
int64_t lastAsked() {
    std::string text;
    return files::read(askedFile(), text) ? _atoi64(text.c_str()) : 0;
}

/// A release's tag, "v0.1.0.637", as its version, "0.1.0.637"; empty when it is not four numbers.
std::string versionOf(const std::string& tag) {
    const std::string v = !tag.empty() && (tag[0] == 'v' || tag[0] == 'V') ? tag.substr(1) : tag;
    unsigned n[4] = {};
    char extra = 0;
    return sscanf_s(v.c_str(), "%u.%u.%u.%u%c", &n[0], &n[1], &n[2], &n[3], &extra, 1) == 4 ? v : std::string();
}

/// Whether a newer Megler can be fetched with the browser: not on an Xbox, where no file gets to Pictures\Megler by hand
/// and the console's Device Portal wants Megler.cer with the package.
bool browserRoute() { return !platform::isXbox(); }

/// Settings' line while a file fetched with the browser is waited for.
std::string waitingLine(const std::string& version) { return t("ota.waiting", {{"version", version}}); }

/// LocalState\update-browser.txt: the Megler fetched with the browser -- its version, its package's name, size and direct
/// link, a line each --, and when Download or Copy Link was pressed (seconds since 1970; 0 not yet). It outlives this
/// start: the next takes the look up, and removes the file from Pictures\Megler once that Megler is installed.
struct Note {
    Found f;
    int64_t asked = 0;
};

std::optional<Note> readNote() {
    std::string text;
    if (!files::read(noteFile(), text)) return std::nullopt;
    std::vector<std::string> lines;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        while (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
        at = end + 1;
    }
    // (Only what Megler itself would have written: a version, this Megler's package of it, a link to a release's asset.)
    if (lines.size() < 5 || lines[0].empty() || versionOf(lines[0]) != lines[0] ||
        ownUpdate::versionInName(lines[1], packageSuffix()) != lines[0] || lines[3].rfind(downloadsUrl, 0) != 0)
        return std::nullopt;
    Note note;
    note.f.version = lines[0];
    note.f.tag = "v" + lines[0];
    note.f.file = lines[1];
    note.f.size = uint64_t(_atoi64(lines[2].c_str()));
    note.f.url = lines[3];
    note.asked = _atoi64(lines[4].c_str());
    return note;
}

void writeNote(const Found& f, int64_t asked) {
    files::write(noteFile(), f.version + "\r\n" + f.file + "\r\n" + std::to_string(f.size) + "\r\n" + f.url + "\r\n" + std::to_string(asked) + "\r\n");
}

/// The newest release (not a draft, not a pre-release) with a package for this Megler, from GitHub's list of them: its
/// asset named Megler_<version>_<suffix>.appx (or .msix), and Megler.cer beside it. Nothing where none has one.
std::optional<Found> newestFor(const std::string& json, const std::string& suffix, std::string& error) {
    JsonArray releases{nullptr};
    if (!JsonArray::TryParse(widen(json), releases)) {
        error = "GitHub's answer could not be read";
        return std::nullopt;
    }
    std::optional<Found> best;
    for (const IJsonValue& value : releases) {
        if (value.ValueType() != JsonValueType::Object) continue;
        const JsonObject release = value.GetObject();
        if (release.GetNamedBoolean(L"draft", false) || release.GetNamedBoolean(L"prerelease", false)) continue;
        Found f;
        f.tag = narrow(release.GetNamedString(L"tag_name", L""));
        f.version = versionOf(f.tag);
        if (f.version.empty() || (best && !appPackage::olderVersion(best->version, f.version))) continue;
        f.notes = narrow(release.GetNamedString(L"body", L""));
        const std::string appx = "Megler_" + f.version + "_" + suffix + ".appx", msix = "Megler_" + f.version + "_" + suffix + ".msix";
        for (const IJsonValue& item : release.GetNamedArray(L"assets", JsonArray())) {
            if (item.ValueType() != JsonValueType::Object) continue;
            const JsonObject asset = item.GetObject();
            const std::string name = narrow(asset.GetNamedString(L"name", L"")), url = narrow(asset.GetNamedString(L"browser_download_url", L""));
            if (name == "Megler.cer") f.certificateUrl = url;
            if (name != appx && name != msix) continue;
            f.file = name;
            f.url = url;
            f.size = uint64_t(asset.GetNamedNumber(L"size", 0));
            // GitHub's own SHA-256 of what was uploaded ("sha256:<hex>"); a release of before it said one has none.
            const IJsonValue digest = asset.GetNamedValue(L"digest", JsonValue::CreateNullValue());
            if (digest.ValueType() == JsonValueType::String) {
                const std::string d = narrow(digest.GetString());
                if (d.rfind("sha256:", 0) == 0) f.sha256 = d.substr(7);
            }
        }
        if (!f.file.empty() && !f.url.empty()) best = f;
    }
    return best;
}

/// What the release says is new: its "What's new" section, bold and list marks taken off, at most about 700 characters.
std::string whatsNew(const std::string& notes) {
    size_t at = notes.find("## What's new");
    if (at == std::string::npos) return {};
    at = notes.find('\n', at);
    if (at == std::string::npos) return {};
    size_t end = notes.find("\n## ", at);
    std::string part = notes.substr(at + 1, end == std::string::npos ? std::string::npos : end - at - 1), out;
    for (size_t i = 0; i < part.size(); i++) {
        if (part.compare(i, 2, "**") == 0) {
            i++;
            continue;
        }
        if (part[i] == '`' || part[i] == '\r') continue;
        out += part[i];
    }
    // A sub-heading ("### Fixed") a line of its own, as a list item is, its marks taken off and a colon after it: the dialog
    // said "### Fixed" as it is written.
    std::string headed;
    for (size_t i = 0; i < out.size();) {
        size_t end = out.find('\n', i);
        if (end == std::string::npos) end = out.size();
        std::string line = out.substr(i, end - i);
        const size_t mark = line.find_first_not_of(' ');
        if (mark != std::string::npos && line[mark] == '#') {
            const size_t words = line.find_first_not_of("# ", mark);
            line = words == std::string::npos ? std::string() : "- " + line.substr(words) + ":";
        }
        headed += line;
        if (end < out.size()) headed += '\n';
        i = end + 1;
    }
    out.swap(headed);
    // Lines of a list item joined, the items one to a line.
    std::string joined;
    for (size_t i = 0; i < out.size(); i++) {
        if (out[i] == '\n') {
            size_t next = i + 1;
            while (next < out.size() && out[next] == ' ') next++;
            if (next < out.size() && out[next] == '-') {
                joined += "\n";
                i = next;
                continue;
            }
            joined += ' ';
            i = next - 1;
            continue;
        }
        joined += out[i];
    }
    while (!joined.empty() && (joined.front() == ' ' || joined.front() == '\n' || joined.front() == '-')) joined.erase(joined.begin());
    if (joined.size() > 700) joined = joined.substr(0, joined.rfind(' ', 700)) + "…";
    return joined;
}

/// GitHub asked (a worker thread): what it has for this Megler, newer than it, or why it could not be asked.
void ask() {
    const std::string suffix = packageSuffix(), current = appPackage::meglerVersion();
    std::string error;
    std::optional<Found> found;
    try {
        HttpClient client = uncachedClient();
        client.DefaultRequestHeaders().UserAgent().TryParseAdd(widen(userAgent()));
        client.DefaultRequestHeaders().Accept().TryParseAdd(L"application/vnd.github+json");
        HttpResponseMessage response = client.GetAsync(Uri(releasesUrl)).get();
        if (!response.IsSuccessStatusCode()) {
            error = format("GitHub answered %d", int(response.StatusCode()));
        } else {
            found = newestFor(narrow(response.Content().ReadAsStringAsync().get()), suffix, error);
        }
    } catch (hresult_error const& e) {
        error = format("GitHub could not be reached (0x%08x %s)", unsigned(e.code()), narrow(e.message()).c_str());
    }
    files::write(askedFile(), std::to_string(int64_t(std::time(nullptr))));
    // flags\ota-again (a test's): the newest is offered though it is not newer than this Megler, so that what follows an
    // offer -- its download, its dialogs, the browser's way -- is tried without a release made for it.
    const bool newer = found && appPackage::olderVersion(current, found->version);
    const bool again = found && !newer && files::exists(platform::localStateDirectory() + L"\\flags\\ota-again");
    if (again) shellLog::write("ota: flags\\ota-again: Megler " + found->version + " is offered though this is " + current);
    std::lock_guard<std::mutex> lock(gMutex);
    if (!error.empty()) {
        shellLog::write("ota: " + error);
        gSummary = t("ota.summary.failed", {{"why", error}, {"time", clock()}});
        gStep = Step::idle;
        return;
    }
    if (!newer && !again) {
        shellLog::write("ota: the newest Megler on GitHub for " + suffix + " is " + (found ? found->version : std::string("none")) + "; this is " + current);
        gSummary = t("ota.summary.newest", {{"version", current}, {"suffix", suffix}, {"time", clock()}});
        gStep = Step::idle;
        return;
    }
    shellLog::write(format("ota: Megler %s is on GitHub for %s (%s, %s%s); this is %s", found->version.c_str(), suffix.c_str(), found->file.c_str(),
                           formattedByteCount(found->size).c_str(), found->sha256.empty() ? ", no SHA-256 said" : "", current.c_str()));
    gSummary = t("ota.summary.found", {{"version", found->version}, {"size", formattedByteCount(found->size)}, {"suffix", suffix}});
    gFound = found;
    gStep = Step::found;
}

/// `op` waited for on this worker thread, a Stop looked for meanwhile: false where one was said (the operation cancelled).
/// (Not C++/WinRT's wait_for in a loop: each call of it sets the operation's Completed handler, which is set once.)
template <typename Async> bool waitFor(Async const& op) {
    struct Ended {
        winrt::handle event{CreateEventExW(nullptr, nullptr, CREATE_EVENT_MANUAL_RESET, EVENT_MODIFY_STATE | SYNCHRONIZE)};
    };
    auto ended = std::make_shared<Ended>();
    op.Completed([ended](auto const&, AsyncStatus) { SetEvent(ended->event.get()); });
    while (WaitForSingleObjectEx(ended->event.get(), 200, FALSE) == WAIT_TIMEOUT) {
        if (!gStop) continue;
        op.Cancel();
        WaitForSingleObjectEx(ended->event.get(), 5000, FALSE);
        return false;
    }
    return !gStop;
}

/// `got` bytes of the package have come: the screens' count and the speed's measure.
void came(uint64_t got) {
    gGot = got;
    std::lock_guard<std::mutex> lock(gSpeedMutex);
    gSpeed.add(GetTickCount64(), got);
}

/// One GET of `url`'s bytes `from` to `last` (inclusive; UINT64_MAX: to the end), one range a request (GitHub's CDN refuses
/// several, and a suffix range), each piece to `sink` (false from it stops): true once the range came whole and was the one
/// asked (shell/HttpRange.h, httpRange::get). False with no `error` where Stop was said or `sink` stopped it. No retries and no
/// waits of its own: a caller that wants them makes them. `total` is the file's size where the answer says it, else 0.
bool getRange(const std::string& url, uint64_t from, uint64_t last, const std::function<bool(const uint8_t*, uint32_t)>& sink,
              uint64_t& total, std::string& error) {
    httpRange::Client client{userAgent(), [] { return gStop.load(); }};
    int status = 0;
    return httpRange::get(client, url, from, last, sink, total, status, error) == httpRange::Got::ok;
}

/// A file downloaded into `path` (a worker thread), as it comes: its size and SHA-256 checked against GitHub's. `counted`:
/// the package itself, whose bytes the screens count (not Megler.cer after it, which set the count back to its 800 bytes).
/// False with no `error` where Stop was said. What had come is kept in `path`.part, and the download goes on from there with
/// a Range (shell/HttpRange.h): after a connection that broke off (asked again five times in a row where nothing comes), and
/// at a later start or check (tidy keeps the .part of a Megler newer than this one), instead of all of it again (issue #105).
/// A file that is whole but not GitHub's SHA-256 after going on from a .part is fetched once more from its start.
bool fetch(const std::string& url, const std::wstring& path, uint64_t size, const std::string& sha256, bool counted, std::string& error) {
    const std::wstring part = path + L".part";
    httpRange::Client client{userAgent(), [] { return gStop.load(); }};
    auto progress = [counted](uint64_t got) {
        if (!counted) return;
        // (Started over: the speed is measured anew, not from what had been counted.)
        if (got < gGot) {
            std::lock_guard<std::mutex> lock(gSpeedMutex);
            gSpeed.reset();
        }
        came(got);
    };
    for (int pass = 0;; pass++) {
        const httpRange::Download d = httpRange::download(client, url, part, size, 5, progress);
        if (d.outcome == httpRange::Got::stopped) {
            shellLog::write(format("ota: %s stopped at %s, kept for later", narrow(part).c_str(), formattedByteCount(d.got).c_str()));
            return false;
        }
        if (d.outcome != httpRange::Got::ok) {
            error = d.error;
            if (d.got) shellLog::write(format("ota: %s keeps %s for the next try", narrow(part).c_str(), formattedByteCount(d.got).c_str()));
            return false;
        }
        if (size && d.got != size) {
            error = format("the file came short: %s of %s", formattedByteCount(d.got).c_str(), formattedByteCount(size).c_str());
            files::remove(part);
            return false;
        }
        if (!sha256.empty() && _stricmp(d.sha256.c_str(), sha256.c_str()) != 0) {
            files::remove(part);
            if (d.resumedAt && pass == 0) {
                shellLog::write(format("ota: %s went on from %s, and its SHA-256 is %s, not GitHub's: fetched again from its start",
                                       narrow(part).c_str(), formattedByteCount(d.resumedAt).c_str(), d.sha256.c_str()));
                continue;
            }
            error = "the file's SHA-256 is " + d.sha256 + ", not GitHub's " + sha256;
            return false;
        }
        files::remove(path);
        if (!files::move(part, path)) {
            error = "the file could not be put in its place";
            return false;
        }
        shellLog::write(format("ota: %s downloaded, %s, SHA-256 %s%s%s", narrow(path).c_str(), formattedByteCount(d.got).c_str(),
                               d.sha256.c_str(), sha256.empty() ? " (GitHub said none)" : ", as GitHub says",
                               d.resumedAt ? format(" (went on from %s; %d requests)", formattedByteCount(d.resumedAt).c_str(), d.requests).c_str()
                                           : d.requests > 1 ? format(" (%d requests)", d.requests).c_str() : ""));
        return true;
    }
}

/// The folder of the package this Megler was installed from, kept as the base of the next update's partial download
/// (shell/OwnDelta.h): LocalState\update\base, one package in it.
std::wstring baseFolder() { return updateFolder() + L"\\base"; }
/// What a partial download needs of free room besides the package: kept, the base is not kept where less is left.
constexpr uint64_t baseRoom = uint64_t(1024) << 20;

/// A package of Megler to download the newer one in part from (a worker thread): of LocalState\update\base, or the one in
/// Pictures\Megler this Megler was installed from (copied there over USB, or fetched with the browser), this Megler's own
/// version first, else the newest (one newer than the release serves as well: flags\ota-again offers an older release). Empty
/// where there is none.
struct Base {
    std::wstring path;
    std::string version, name;
    uint64_t size = 0;
};
std::optional<Base> findBase() {
    const std::string suffix = packageSuffix(), current = appPackage::meglerVersion();
    std::optional<Base> best;
    const auto consider = [&](const std::wstring& folder, const std::string& name, uint64_t size) {
        const std::string v = ownUpdate::versionInName(name, suffix);
        if (v.empty() || !size) return;
        const std::wstring path = folder + L"\\" + widen(name);
        // This Megler's own first; else the newest.
        const bool better = !best || (v == current && best->version != current) ||
                            (best->version != current && appPackage::olderVersion(best->version, v));
        if (better) best = Base{path, v, name, size};
    };
    for (const auto& name : files::list(baseFolder(), L"*.appx")) consider(baseFolder(), narrow(name), files::size(baseFolder() + L"\\" + name));
    if (const std::optional<appPackage::CopiedUpdate> copied = appPackage::copiedUpdate(current); copied && copied->whole)
        consider(copied->folder, copied->name, copied->size);
    return best;
}

/// The base's bytes, read as the file it is: through Windows's storage for Pictures\Megler, which the plain file functions
/// may not reach from an app.
class BaseReader {
public:
    explicit BaseReader(const Base& base) {
        using namespace winrt::Windows::Storage;
        stream_ = StorageFile::GetFileFromPathAsync(base.path).get().OpenReadAsync().get();
        buffer_ = Buffer(1u << 20);
    }
    bool read(uint64_t offset, void* to, size_t size) {
        try {
            uint8_t* out = static_cast<uint8_t*>(to);
            stream_.Seek(offset);
            while (size) {
                const uint32_t want = uint32_t(std::min<size_t>(size, buffer_.Capacity()));
                IBuffer got = stream_.ReadAsync(buffer_, want, InputStreamOptions::None).get();
                const uint32_t n = got.Length();
                if (!n) return false;
                memcpy(out, got.data(), n);
                out += n;
                size -= n;
            }
            return true;
        } catch (hresult_error const&) {
            return false;
        }
    }

private:
    IRandomAccessStream stream_{nullptr};
    Buffer buffer_{nullptr};
};

/// The newer package downloaded in part into `path` (a worker thread; shell/OwnDelta.h): what differs from a package of
/// Megler kept here (findBase), the rest copied from that one, the whole checked against GitHub's SHA-256 as it is written.
/// False where it could not be, said in the log: the whole package is downloaded then (not after Stop).
bool fetchInPart(const Found& f, const std::wstring& path) {
    if (f.sha256.empty()) {
        shellLog::write("ota: GitHub says no SHA-256 of " + f.file + ": downloaded whole, not in part");
        return false;
    }
    const std::optional<Base> base = findBase();
    if (!base) {
        shellLog::write("ota: no package of Megler is kept here to download " + f.file + " in part from: downloaded whole");
        return false;
    }
    const std::wstring part = path + L".delta";
    std::string error;
    ownDelta::Stats stats;
    auto hash = winrt::Windows::Security::Cryptography::Core::HashAlgorithmProvider::OpenAlgorithm(
                    winrt::Windows::Security::Cryptography::Core::HashAlgorithmNames::Sha256())
                    .CreateHash();
    bool ok = false;
    try {
        BaseReader reader(*base);
        came(0);
        gWritten = 0;
        ok = ownDelta::build(
            [&reader](uint64_t offset, void* to, size_t size) { return reader.read(offset, to, size); }, base->size,
            [&f](uint64_t from, uint64_t last, const ownDelta::Sink& sink, std::string& why) {
                uint64_t total = 0;
                if (!getRange(f.url, from, last, sink, total, why)) return false;
                if (total && f.size && total != f.size) {
                    why = format("GitHub's file is %llu bytes, not %llu", static_cast<unsigned long long>(total), static_cast<unsigned long long>(f.size));
                    return false;
                }
                return true;
            },
            f.size, part,
            [&](const ownDelta::Stats& planned) {
                // Not worth it where most of it is to be downloaded anyway.
                if (gStop || planned.download > f.size / 10 * 7) return false;
                gTotal = planned.download;
                gFull = f.size;
                shellLog::write("ota: Megler " + f.version + " downloaded in part, from " + base->name + ": " + planned.line());
                return true;
            },
            [](uint64_t got) { came(got); },
            [&hash](const uint8_t* p, size_t n) {
                hash.Append(winrt::Windows::Security::Cryptography::CryptographicBuffer::CreateFromByteArray(array_view<const uint8_t>(p, p + n)));
                gWritten += n;
            },
            stats, error);
    } catch (hresult_error const& e) {
        error = format("%s could not be read (0x%08x %s)", base->name.c_str(), unsigned(e.code()), said(e).c_str());
        ok = false;
    }
    gFull = 0;
    if (gStop) {
        files::remove(part);
        return false;
    }
    if (!ok) {
        if (stats.download && stats.download > f.size / 10 * 7)
            error = "not worth it: " + stats.line();
        shellLog::write("ota: Megler " + f.version + " could not be downloaded in part from " + base->name + " (" + error + "): downloaded whole");
        files::remove(part);
        return false;
    }
    const std::string sum = narrow(winrt::Windows::Security::Cryptography::CryptographicBuffer::EncodeToHexString(hash.GetValueAndReset()));
    if (_stricmp(sum.c_str(), f.sha256.c_str()) != 0) {
        shellLog::write("ota: Megler " + f.version + " put together from " + base->name + " has the SHA-256 " + sum + ", not GitHub's " + f.sha256 +
                        ": downloaded whole");
        files::remove(part);
        return false;
    }
    files::remove(path);
    if (!files::move(part, path)) {
        shellLog::write("ota: " + narrow(part) + " could not be put in its place: downloaded whole");
        files::remove(part);
        return false;
    }
    shellLog::write(format("ota: %s downloaded in part, %s of %s, SHA-256 %s, as GitHub says", narrow(path).c_str(), formattedByteCount(stats.download).c_str(),
                           formattedByteCount(f.size).c_str(), sum.c_str()));
    return true;
}

/// Where Megler has been installed from the package downloaded into LocalState\update, or fetched with the browser into
/// Pictures\Megler: that package kept as the base of the next update's partial download, in LocalState\update\base, in place
/// of the one there -- not where less than baseRoom would be left of the disk. Whether it was kept.
bool keepBase(const std::wstring& path, const std::string& name, uint64_t size) {
    const std::wstring folder = baseFolder();
    ULARGE_INTEGER free = {};
    files::makeDirectories(folder);
    if (GetDiskFreeSpaceExW(folder.c_str(), &free, nullptr, nullptr) && free.QuadPart < baseRoom) {
        shellLog::write("ota: " + name + " is not kept for the next update's partial download: " + formattedByteCount(free.QuadPart) + " free");
        for (const auto& old : files::list(folder, L"*")) files::remove(folder + L"\\" + old);
        return false;
    }
    bool kept = false;
    if (path.compare(0, updateFolder().size(), updateFolder()) == 0) {
        kept = files::move(path, folder + L"\\" + widen(name));
    } else {
        try {
            using namespace winrt::Windows::Storage;
            StorageFile::GetFileFromPathAsync(path).get().MoveAsync(StorageFolder::GetFolderFromPathAsync(folder).get(), widen(name),
                                                                   NameCollisionOption::ReplaceExisting).get();
            kept = true;
        } catch (hresult_error const& e) {
            shellLog::write(format("ota: %s could not be moved to %s: 0x%08x %s", narrow(path).c_str(), narrow(folder).c_str(), unsigned(e.code()), said(e).c_str()));
        }
    }
    if (!kept) return false;
    for (const auto& old : files::list(folder, L"*"))
        if (narrow(old) != name) files::remove(folder + L"\\" + old);
    shellLog::write("ota: " + name + " (" + formattedByteCount(size) + ") kept in LocalState\\update\\base: the next update downloads what differs from it");
    return true;
}

/// The whole package downloaded, after a partial download that could not be: counted from nothing again.
bool fetchWhole(const Found& f, const std::wstring& path, std::string& error) {
    gTotal = f.size;
    {
        std::lock_guard<std::mutex> lock(gSpeedMutex);
        gSpeed.reset();
    }
    return fetch(f.url, path, f.size, f.sha256, true, error);
}

/// The newer Megler downloaded, checked and installed (a worker thread). Windows's deployment engine closes this Megler.
void downloadAndInstall(Found f) {
    const std::wstring folder = updateFolder(), appx = folder + L"\\" + widen(f.file), certificate = folder + L"\\Megler.cer";
    // (What went wrong is made by `failed`, in the language for the screens and in English for the log; the download's own
    // reasons are as fetch says them.)
    std::string error;
    std::function<std::string()> failed;
    ULARGE_INTEGER free = {};
    files::makeDirectories(folder);
    if (GetDiskFreeSpaceExW(folder.c_str(), &free, nullptr, nullptr) && free.QuadPart < f.size + installRoom) {
        const std::string have = formattedByteCount(free.QuadPart), need = formattedByteCount(f.size + installRoom);
        const std::string key = std::string("ota.noRoom.") + device();
        failed = [key, have, need] { return t(key, {{"free", have}, {"needed", need}}); };
    } else if (!fetchInPart(f, appx) && !gStop && !fetchWhole(f, appx, error)) {
        failed = [version = f.version, error] { return t("ota.notDownloaded", {{"version", version}, {"why", error}}); };
    } else if (!gStop && !f.certificateUrl.empty() && !fetch(f.certificateUrl, certificate, 0, {}, false, error)) {
        failed = [error] { return t("ota.certNotDownloaded", {{"why", error}}); };
    }
    if (failed) error = i18n::english(failed);
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gStop) {
            // Stop, or the browser asked for it instead: it is not offered again by itself this start (Check Now offers it).
            // What had come stays in its .part after a Stop, for Check Now or a later start to go on from (fetch); not where
            // the browser fetches it instead.
            const bool awaited = gGaveWay;
            gGaveWay = false;
            files::remove(appx);
            if (awaited) files::remove(appx + L".part");
            shellLog::write(format("ota: Megler %s: its download stopped %s, at %s of %s", f.version.c_str(),
                                   awaited ? "for the browser's" : "by the user", formattedByteCount(gGot).c_str(),
                                   formattedByteCount(f.size).c_str()));
            gSummary = awaited ? waitingLine(f.version) : t("ota.summary.stopped", {{"version", f.version}});
            gDeclined = f.version;
            gStep = Step::idle;
            return;
        }
        if (!error.empty()) {
            shellLog::write("ota: " + error);
            gSummary = failed();
            gFailure = Failure{t("ota.notDownloaded.title", {{"version", f.version}}), t("ota.staysAsItIs", {{"why", gSummary}}), true, f};
            gStep = Step::idle;
            return;
        }
        gStep = Step::installing;
        gSummary = t("ota.summary.installing", {{"version", f.version}});
    }
    const appPackage::InstallResult result = appPackage::installOwnUpdate(appx, certificate, f.version, "downloaded from GitHub (" + f.tag + ")");
    // Refused for access (Megler has not got packageManagement): the package goes to Pictures\Megler, where the file manager
    // opens it with Windows's own installer and Megler tries it again at each start, and the Library says why and what to do.
    // Left in LocalState\update, it was out of the user's reach, and the next offer would have downloaded it again.
    if (!result.ok && result.accessDenied) appPackage::keepRefusedUpdate(appx, certificate, f.version);
    // Not begun, the battery low and the phone not charging (appPackage::ownUpdateWaitsForPower): kept in Pictures\Megler as
    // well, where the next start with power enough installs it, not downloaded again.
    if (!result.ok && result.waitsForPower) appPackage::keepRefusedUpdate(appx, certificate, f.version, result.said);
    std::lock_guard<std::mutex> lock(gMutex);
    // (Installed, this Megler is closed by Windows before it gets here, as a rule.)
    gSummary = result.ok             ? t("ota.summary.installed", {{"version", f.version}})
               : result.accessDenied ? appPackage::selfUpdateFailure()
               : result.waitsForPower ? result.said
                                     : t("ota.summary.notInstalled", {{"version", f.version}, {"why", result.said}});
    if (!result.ok)
        gFailure = Failure{t(result.waitsForPower ? "ota.waitsForPower.title" : "ota.notInstalled.title", {{"version", f.version}}), gSummary, false, f};
    gStep = Step::idle;
}

/// The files of 4 MB or more in Megler's internet cache (AC\INetCache, beside LocalState) removed: the packages HttpClient kept
/// there before the OTA asked it not to (uncachedClient). Windows never let 639's go: 373 MB of a Lumia 650's last 600.
void tidyInternetCache() {
    const std::wstring local = platform::localStateDirectory();
    const size_t slash = local.find_last_of(L'\\');
    if (slash == std::wstring::npos) return;
    const std::wstring cache = local.substr(0, slash) + L"\\AC\\INetCache";
    uint64_t freed = 0;
    int removed = 0;
    for (const auto& folder : files::listFolders(cache, L"*")) {
        const std::wstring dir = cache + L"\\" + folder;
        for (const auto& name : files::list(dir, L"*")) {
            const std::wstring path = dir + L"\\" + name;
            const uint64_t size = files::size(path);
            if (size >= (uint64_t(4) << 20) && files::remove(path)) {
                freed += size;
                removed++;
            }
        }
    }
    if (removed) shellLog::write(format("ota: %d files HttpClient had kept in Megler's internet cache removed, %s", removed, formattedByteCount(freed).c_str()));
}

/// What the last start's downloads left, of this Megler or older (the folder keeps nothing once its Megler is installed),
/// and what Megler's internet cache kept of them.
void tidy() {
    tidyInternetCache();
    const std::wstring folder = updateFolder();
    const std::string current = appPackage::meglerVersion();
    for (const auto& name : files::list(folder, L"*")) {
        const std::string n = narrow(name);
        const size_t under = n.find('_', 7);
        const std::string version = n.rfind("Megler_", 0) == 0 && under != std::string::npos ? n.substr(7, under - 7) : std::string();
        // (A .part of a Megler newer than this one stays: its download goes on from it, fetch. Others go.)
        if (n.size() > 5 && n.compare(n.size() - 5, 5, ".part") == 0 && version.empty()) {
            files::remove(folder + L"\\" + name);
        } else if (n.size() > 6 && n.compare(n.size() - 6, 6, ".delta") == 0) {
            // (A partial download that did not end: begun anew.)
            files::remove(folder + L"\\" + name);
        } else if (version == current && ownUpdate::versionInName(n, packageSuffix()) == current &&
                   keepBase(folder + L"\\" + name, n, files::size(folder + L"\\" + name))) {
            // The package this Megler was installed from: the base of the next update's partial download.
        } else if (!version.empty() && !appPackage::olderVersion(current, version)) {
            files::remove(folder + L"\\" + name);
            shellLog::write("ota: " + n + " removed: this Megler is " + current);
        }
    }
}

/// Whether the phone's connection is one that is paid for by the byte.
bool metered() {
    try {
        using namespace winrt::Windows::Networking::Connectivity;
        const ConnectionProfile profile = NetworkInformation::GetInternetConnectionProfile();
        if (!profile) return false;
        const NetworkCostType cost = profile.GetConnectionCost().NetworkCostType();
        return cost == NetworkCostType::Fixed || cost == NetworkCostType::Variable;
    } catch (...) {
        return false;
    }
}

/// Download or Copy Link was pressed: the file is looked for in Pictures\Megler from now on, for two hours, and Megler's
/// own download of it gives way -- two of them at once would share a phone's connection, and its memory.
void awaitFile(AppShell& shell, const Found& f) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (!gAwaited || gAwaited->f.version != f.version) return;
        const uint64_t now = GetTickCount64();
        gAwaited->asked = true;
        gAwaited->until = now + awaitMs;
        gAwaited->next = now + 3000;
        gDeclined = f.version;
        if (gStep == Step::downloading && gFound && gFound->version == f.version) {
            if (!gStop) {
                gGaveWay = true;
                gStop = true;
                shellLog::write("ota: Megler " + f.version + ": its download here gives way to the browser's");
            }
        } else if (gStep == Step::idle) {
            gSummary = waitingLine(f.version);
        }
    }
    shell.runInBackground([f] { writeNote(f, int64_t(std::time(nullptr))); });
}

/// How to get the newer Megler with the browser, in a dialog: its package's direct link, where the file is to be put, and
/// under them where things stand. `did`: what the press before this did.
void showBrowser(AppShell& shell, std::string did = {}) {
    Found f;
    std::wstring folder;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (!gAwaited) return;
        f = gAwaited->f;
        folder = gAwaited->folder;
    }
    if (shell.dialogShown()) return;
    const bool phone = platform::isMobile();
    AppShell::DialogSpec spec;
    spec.title = t("ota.browser.title", {{"version", f.version}});
    spec.message = ownUpdate::browserText(f.file, f.url, f.size, ownUpdate::folderPlace(narrow(folder), phone), phone);
    spec.buttons = {t("common.close"), t("ota.copyLink"), t("ota.download")};
    spec.live = [version = f.version, did](AppShell::DialogSpec::Live& live) {
        live.bar = false;
        bool asked = false, downloading = false;
        std::string state;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            // (Installed by Megler's own download meanwhile, or not waited for any more: closed, -2.)
            if (!gAwaited || gAwaited->f.version != version || gStep == Step::installing) return false;
            asked = gAwaited->asked;
            state = gAwaited->state;
            downloading = gStep == Step::downloading && gFound && gFound->version == version && !gStop;
        }
        if (downloading) {
            const Progress now = progress();
            live.text = t("ota.browser.ownGoesOn", {{"progress", ownUpdate::progressLine(now.got, now.total, now.bytesPerSecond)}});
        } else if (appPackage::selfUpdating()) {
            live.text = t("ota.browser.installing");
        } else {
            live.text = did;
            if (asked && !state.empty()) live.text += (live.text.empty() ? "" : " ") + state + ".";
        }
        return true;
    };
    std::weak_ptr<AppShell> weak = shell.weak_from_this();
    shell.dialog(std::move(spec), [weak, f](int button, std::string) {
        auto self = weak.lock();
        if (!self) return;
        if (button == -2) {
            showProgress(*self);
            return;
        }
        if (button != 1 && button != 2) {
            // Close, Back, a tap beside it. A file looked for is looked for on, and the Library's card shows this again; one
            // never asked for is not waited for.
            std::lock_guard<std::mutex> lock(gMutex);
            if (gAwaited && gAwaited->f.version == f.version && !gAwaited->asked) gAwaited.reset();
            return;
        }
        // (What the press did, in the language for the dialog and in English for the log.)
        std::function<std::string()> did;
        if (button == 2) {
            // Download: the link opened as the browser's own, which saves what it gives as a file.
            try {
                winrt::Windows::System::Launcher::LaunchUriAsync(Uri(widen(f.url)));
                did = [] { return t("ota.browser.asked"); };
            } catch (hresult_error const& e) {
                const std::string why = format("0x%08x %s", unsigned(e.code()), said(e).c_str());
                did = [why] { return t("ota.browser.notAsked", {{"why", why}}); };
            }
        } else {
            try {
                using namespace winrt::Windows::ApplicationModel::DataTransfer;
                DataPackage data;
                data.SetText(hs(f.url));
                Clipboard::SetContent(data);
                did = [] { return t("ota.browser.copied"); };
            } catch (hresult_error const& e) {
                const std::string why = format("0x%08x %s", unsigned(e.code()), said(e).c_str());
                did = [why] { return t("ota.browser.notCopied", {{"why", why}}); };
            }
        }
        shellLog::write("ota: Megler " + f.version + " with the browser: " + i18n::english(did));
        awaitFile(*self, f);
        showBrowser(*self, did());
    });
}

/// In Browser: how to get the newer Megler with the browser is shown. Its download here, where one is under way, goes on
/// until the browser is asked for it.
void inBrowser(AppShell& shell, const Found& f) {
    bool installing = false;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        installing = gStep == Step::installing;
        // (The offer is answered: not made again this start, unless Check Now asks.)
        if (gStep == Step::offering) {
            gStep = Step::idle;
            gDeclined = f.version;
        }
    }
    if (installing) {
        showProgress(shell);
        return;
    }
    shellLog::write("ota: Megler " + f.version + ": how to get it with the browser shown (" + f.url + ")");
    auto folder = std::make_shared<std::wstring>();
    std::weak_ptr<AppShell> weak = shell.weak_from_this();
    shell.runInBackground(
        [f, folder] {
            *folder = appPackage::copiedUpdateFolder();
            // (Written now, with no press yet: a file fetched from what this shows is removed once its Megler is installed.)
            const std::optional<Note> note = readNote();
            writeNote(f, note && note->f.version == f.version ? note->asked : 0);
        },
        [weak, f, folder] {
            auto self = weak.lock();
            if (!self) return;
            {
                std::lock_guard<std::mutex> lock(gMutex);
                if (!gAwaited || gAwaited->f.version != f.version) gAwaited = Awaited{f};
                gAwaited->folder = *folder;
                // (Another dialog came up meanwhile: this one at the next poll that has none.)
                gAwaited->show = self->dialogShown();
                if (gAwaited->show) return;
            }
            showBrowser(*self);
        });
}

/// Pictures\Megler looked in for the file awaited, on a worker thread: once it is there, whole and of GitHub's size,
/// Windows is asked to install it (once for each file: `handedBefore` is the one it was asked for).
void look(AppShell& shell, const Found& f, const std::string& handedBefore) {
    auto state = std::make_shared<std::string>();
    auto handed = std::make_shared<std::string>(handedBefore);
    shell.runInBackground(
        [f, state, handed] {
            const std::optional<appPackage::CopiedUpdate> at = appPackage::copiedUpdate(f.version);
            if (!at) {
                *state = t("ota.look.notYet", {{"file", f.file}});
                return;
            }
            const std::string identity = format("%s, %llu bytes, changed %llu", at->name.c_str(), static_cast<unsigned long long>(at->size),
                                                static_cast<unsigned long long>(at->changed));
            if (identity == *handed) {
                const std::string failed = appPackage::selfUpdateFailure();
                *state = appPackage::selfUpdating() ? t("ota.installing")
                         : !failed.empty()          ? failed
                                                    : t("ota.look.asked", {{"file", at->name}});
            } else if (f.size && at->size < f.size) {
                *state = t("ota.look.soFar", {{"file", at->name}, {"size", formattedByteCount(at->size)}, {"total", formattedByteCount(f.size)}});
            } else if (f.size && at->size > f.size) {
                // (Not a download of that asset, whatever it is: not handed to Windows by this look.)
                *state = t("ota.look.notGithubs", {{"file", at->name}});
            } else if (!at->whole) {
                *state = t("ota.look.writing", {{"file", at->name}});
            } else if (appPackage::installCopiedUpdate()) {
                *state = t("ota.look.asking", {{"file", at->name}});
                *handed = identity;
                shellLog::write("ota: " + at->name + " has come to Pictures\\Megler (" + formattedByteCount(at->size) +
                                "): Windows is asked to install it");
            } else {
                // (A look there, or an install, is under way: asked at the next look.)
                *state = t("ota.look.there", {{"file", at->name}});
            }
        },
        [f, state, handed] {
            std::lock_guard<std::mutex> lock(gMutex);
            if (!gAwaited || gAwaited->f.version != f.version) return;
            gAwaited->looking = false;
            while (!state->empty() && state->back() == '.') state->pop_back();
            gAwaited->state = *state;
            gAwaited->handed = *handed;
            if (GetTickCount64() < gAwaited->until) return;
            // Two hours on: not looked for any more by this start (the next finds it there all the same).
            const bool was = !gAwaited->handed.empty();
            gAwaited.reset();
            shellLog::write("ota: Megler " + f.version + ": its file is not looked for in Pictures\\Megler any more, two hours on");
            if (gStep == Step::idle && !was)
                gSummary = t("ota.summary.didNotCome", {{"version", f.version}});
        });
}

/// At start (a worker thread), by LocalState\update-browser.txt: once the Megler fetched with the browser is installed, its
/// file is removed from Pictures\Megler; while it is not, the look for it is taken up for what is left of its two hours.
void restoreAwaited() {
    const std::optional<Note> note = readNote();
    if (!note) {
        files::remove(noteFile());
        return;
    }
    const std::string version = note->f.version, current = appPackage::meglerVersion();
    if (!appPackage::olderVersion(current, version)) {
        // The file this Megler was installed from kept as the base of the next update's partial download first.
        if (version == current)
            if (const std::optional<appPackage::CopiedUpdate> copied = appPackage::copiedUpdate(version); copied && copied->whole)
                keepBase(copied->folder + L"\\" + widen(copied->name), copied->name, copied->size);
        const int removed = appPackage::removeCopiedUpdates(version);
        files::remove(noteFile());
        shellLog::write(format("ota: Megler %s was fetched with the browser, and this is %s: %d of its files removed from Pictures\\Megler",
                               version.c_str(), current.c_str(), removed));
        return;
    }
    const int64_t since = int64_t(std::time(nullptr)) - note->asked;
    if (!note->asked || since < 0 || since >= int64_t(awaitMs / 1000)) return;
    const std::wstring folder = appPackage::copiedUpdateFolder();
    std::lock_guard<std::mutex> lock(gMutex);
    if (gAwaited) return;
    const uint64_t now = GetTickCount64();
    Awaited awaited{note->f};
    awaited.folder = folder;
    awaited.asked = true;
    awaited.until = now + (awaitMs - uint64_t(since) * 1000);
    awaited.next = now + lookEveryMs;
    gAwaited = awaited;
    // (Not offered by itself meanwhile.)
    gDeclined = version;
    if (gStep == Step::idle && gSummary.empty()) gSummary = waitingLine(version);
    shellLog::write(format("ota: Megler %s is fetched with the browser, asked for %lld minutes ago: its file is looked for in Pictures\\Megler",
                           version.c_str(), static_cast<long long>(since / 60)));
}

/// The dialog's Stop: the download under way is ended (its worker looks five times a second). False where none is under
/// way: it is being installed by now, which cannot be stopped.
bool stop() {
    std::lock_guard<std::mutex> lock(gMutex);
    if (gStep != Step::downloading) return false;
    gStop = true;
    return true;
}

/// Update, or Try Again: the download begun on its worker thread, and its dialog shown.
void startDownload(AppShell& shell, const Found& f) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gStep != Step::idle && gStep != Step::offering) return;
        gStep = Step::downloading;
        gFound = f;
        gFailure.reset();
        if (gAwaited && gAwaited->f.version != f.version) gAwaited.reset(); // (an older one's file is not waited for)
        gSummary = t("ota.summary.downloading", {{"version", f.version}});
        gStop = false;
        gGaveWay = false;
        gGot = 0;
        gTotal = f.size;
    }
    {
        std::lock_guard<std::mutex> lock(gSpeedMutex);
        gSpeed.reset();
    }
    shellLog::write("ota: Megler " + f.version + " taken: downloading " + f.url);
    /*
     * Megler's own work from the tap on Update to the end of its download and install (shell/ExtendedExecution.h): an extended
     * execution session asked for now, while Megler is shown, so that minimized it downloads on -- suspended, it stopped, and
     * the dialog's download went on from its .part only at the next start --, and let go of at the end, with a line that says
     * how much of it Megler was out of sight and suspended.
     */
    auto work = std::make_shared<extendedExecution::Work>("Megler " + f.version + "'s download from GitHub", [] {
        const Progress now = progress();
        return now.kind == Progress::Kind::installing ? std::string("being installed")
                                                      : formattedByteCount(now.got) + " of " + formattedByteCount(now.total) + " downloaded";
    });
    shell.runInBackground([f, work] {
        downloadAndInstall(f);
        work->end();
    });
    showProgress(shell);
}

void offer(AppShell& shell, const Found& f) {
    const bool phone = platform::deviceFamily() == "Windows.Mobile", route = browserRoute();
    AppShell::DialogSpec spec;
    spec.title = "Megler " + f.version;
    const std::string news = whatsNew(f.notes);
    spec.message = t(std::string("ota.offer.") + device(), {{"version", f.version},
                                                            {"current", appPackage::meglerVersion()},
                                                            {"suffix", packageSuffix()},
                                                            {"size", formattedByteCount(f.size)},
                                                            {"metered", metered() ? t("ota.offer.metered") : std::string()}}) +
                   (route ? " " + t("ota.offer.browser") : std::string()) +
                   (news.empty() ? std::string() : "\n\n" + t("ota.offer.news") + "\n" + news);
    // (The confirming one last; In Browser between them where there is that way.)
    if (route)
        spec.buttons = {t("ota.later"), t("ota.inBrowser"), t("app.update")};
    else
        spec.buttons = {t("ota.later"), t("app.update")};
    std::weak_ptr<AppShell> weak = shell.weak_from_this();
    shell.dialog(std::move(spec), [weak, f, route](int button, std::string) {
        auto self = weak.lock();
        if (self && button == (route ? 2 : 1)) {
            startDownload(*self, f);
            return;
        }
        if (self && route && button == 1) {
            inBrowser(*self, f);
            return;
        }
        // Later (or dismissed): not offered again this start, unless Check Now asks.
        std::lock_guard<std::mutex> lock(gMutex);
        gDeclined = f.version;
        gStep = Step::idle;
        shellLog::write("ota: Megler " + f.version + " not now");
    });
}

/// What went wrong, in a dialog: a download's with Try Again, and with In Browser where there is that way.
void say(AppShell& shell, const Failure& failure) {
    AppShell::DialogSpec spec;
    spec.title = failure.title;
    spec.message = failure.text;
    if (!failure.download) {
        spec.buttons = {t("common.ok")};
        shell.dialog(std::move(spec), nullptr);
        return;
    }
    const bool route = browserRoute();
    if (route)
        spec.buttons = {t("common.close"), t("ota.inBrowser"), t("common.tryAgain")};
    else
        spec.buttons = {t("common.close"), t("common.tryAgain")};
    std::weak_ptr<AppShell> weak = shell.weak_from_this();
    const Found f = failure.f;
    shell.dialog(std::move(spec), [weak, f, route](int button, std::string) {
        auto self = weak.lock();
        if (!self) return;
        if (button == (route ? 2 : 1))
            startDownload(*self, f);
        else if (route && button == 1)
            inBrowser(*self, f);
    });
}

} // namespace

std::string packageSuffix() { return appPackage::ownPackageSuffix(); }

bool atStart() { return settings::megler(settings::otaAtStart).value_or("") != "off"; }

void setAtStart(bool on) {
    settings::setMegler(settings::otaAtStart, on ? "" : "off");
    shellLog::write(std::string("ota: GitHub asked ") + (on ? "at start" : "only when asked"));
}

void checkNow() {
    std::lock_guard<std::mutex> lock(gMutex);
    gAskNow = true;
    if (gStep == Step::idle) gSummary = t("ota.summary.asking");
}

std::string summary() {
    std::lock_guard<std::mutex> lock(gMutex);
    if (!gSummary.empty()) return gSummary;
    return packageSuffix().empty() ? t("ota.summary.none")
                                   : t("ota.summary.takes", {{"version", appPackage::meglerVersion()}, {"file", "Megler_<version>_" + packageSuffix() + ".appx"}});
}

Progress progress() {
    Progress now;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if ((gStep != Step::downloading && gStep != Step::installing) || !gFound) {
            // (Its file fetched with the browser and waited for; taken by Windows, it is the Library's other card.)
            if (gAwaited && gAwaited->asked && !appPackage::selfUpdating()) {
                now.kind = Progress::Kind::waiting;
                now.version = gAwaited->f.version;
                now.file = gAwaited->f.file;
                now.state = gAwaited->state;
            }
            return now;
        }
        now.kind = gStep == Step::downloading ? Progress::Kind::downloading : Progress::Kind::installing;
        now.version = gFound->version;
        now.file = gFound->file;
    }
    now.got = gGot;
    now.total = gTotal;
    now.full = gFull;
    now.written = gWritten;
    std::lock_guard<std::mutex> lock(gSpeedMutex);
    now.bytesPerSecond = gSpeed.at(GetTickCount64());
    return now;
}

void showProgress(AppShell& shell) {
    const Progress at = progress();
    // (A file fetched with the browser and waited for: that way's dialog.)
    if (at.kind == Progress::Kind::waiting) {
        showBrowser(shell);
        return;
    }
    if (at.kind == Progress::Kind::none || shell.dialogShown()) return;
    const bool installing = at.kind == Progress::Kind::installing, phone = platform::deviceFamily() == "Windows.Mobile";
    const bool route = browserRoute();
    AppShell::DialogSpec spec;
    spec.title = "Megler " + at.version;
    if (installing) {
        spec.message = t(platform::isXbox() ? "ota.progress.installing.xbox" : phone ? "ota.progress.installing.phone" : "ota.progress.installing",
                         {{"file", at.file}});
        spec.buttons = {t("common.hide")};
    } else {
        spec.message = t(phone ? "ota.progress.coming.phone" : "ota.progress.coming", {{"file", at.file}}) +
                       (route ? " " + t("ota.progress.browser") : std::string());
        if (route)
            spec.buttons = {t("ota.stop"), t("ota.inBrowser"), t("common.hide")};
        else
            spec.buttons = {t("ota.stop"), t("common.hide")};
    }
    // The dialog is of one step: over, it closes by itself (-2), and the next step's is shown in its place.
    spec.live = [kind = at.kind, version = at.version](AppShell::DialogSpec::Live& live) {
        const Progress now = progress();
        if (now.kind != kind || now.version != version) return false;
        if (kind == Progress::Kind::installing) {
            live.text = t("ota.installing");
            return true;
        }
        if (now.full && now.got >= now.total) {
            // Downloaded in part, all of it here: the package put together from it and the base.
            live.fraction = double(now.written) / double(now.full);
            live.text = t("ota.delta.assembling", {{"percent", std::to_string(unsigned(now.written * 100 / now.full))}});
            return true;
        }
        live.fraction = now.total ? double(now.got) / double(now.total) : -1;
        live.text = ownUpdate::progressLine(now.got, now.total, now.bytesPerSecond);
        if (now.full) live.text += "\n" + t("ota.delta.part", {{"size", formattedByteCount(now.total)}, {"full", formattedByteCount(now.full)}});
        return true;
    };
    std::weak_ptr<AppShell> weak = shell.weak_from_this();
    shell.dialog(std::move(spec), [weak, installing, route](int button, std::string) {
        auto self = weak.lock();
        if (!self) return;
        if (button == -2) {
            // Closed by itself: installing is shown in its turn; what went wrong is said at the next poll (tick).
            showProgress(*self);
        } else if (button == 0 && !installing) {
            // Stop; too late for it where the package is being installed by now, which is shown then.
            if (!stop()) showProgress(*self);
        } else if (button == 1 && !installing && route) {
            // In Browser: this download goes on until the browser is asked for the file.
            std::optional<Found> f;
            {
                std::lock_guard<std::mutex> lock(gMutex);
                f = gFound;
            }
            if (f) inBrowser(*self, *f);
        }
        // (Hide, Back, a tap beside it: the download goes on, and the Library's card and Settings' Check Now show this again.)
    });
}

bool busy() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gStep == Step::downloading || gStep == Step::installing;
}

void tick(AppShell& shell) {
    if (appPackage::isSingleApp() || packageSuffix().empty()) return;
    if (!gTidied) {
        gTidied = true;
        shell.runInBackground([] {
            tidy();
            restoreAwaited();
        });
    }
    std::unique_lock<std::mutex> lock(gMutex);
    if (gFailure && !shell.dialogShown()) {
        const Failure failure = *gFailure;
        gFailure.reset();
        lock.unlock();
        say(shell, failure);
        return;
    }
    if (gAwaited && gAwaited->show && !shell.dialogShown()) {
        gAwaited->show = false;
        lock.unlock();
        showBrowser(shell);
        return;
    }
    // A file fetched with the browser: Pictures\Megler looked in every ten seconds -- not while Megler's own download of it
    // goes on, nor while Windows installs one.
    if (gAwaited && gAwaited->asked && !gAwaited->looking && gStep != Step::downloading && gStep != Step::installing &&
        !appPackage::selfUpdating() && GetTickCount64() >= gAwaited->next) {
        gAwaited->looking = true;
        gAwaited->next = GetTickCount64() + lookEveryMs;
        const Found f = gAwaited->f;
        const std::string handed = gAwaited->handed;
        lock.unlock();
        look(shell, f, handed);
        return;
    }
    switch (gStep) {
    case Step::idle: {
        const bool now = gAskNow;
        if (!now && (!atStart() || std::time(nullptr) - lastAsked() < askEverySeconds)) return;
        // (Not while Megler's own update from Pictures\Megler is being installed.)
        if (appPackage::selfUpdating()) return;
        gAskNow = false;
        gForced = now;
        gStep = Step::asking;
        lock.unlock();
        shell.runInBackground([] { ask(); });
        return;
    }
    case Step::found: {
        if (shell.dialogShown() || appPackage::selfUpdating() || !gFound) return;
        if (gFound->version == gDeclined && !gForced) {
            gStep = Step::idle;
            return;
        }
        // Not downloaded again by itself where Windows refused its last try for access: its package waits in Pictures\Megler,
        // tried at each start (appPackage::keepRefusedUpdate). Check Now offers it all the same.
        // Nor where it waits there for power (appPackage::ownUpdateWaitsForPower).
        if ((appPackage::updateRefusedForAccess(gFound->version) || appPackage::updateWaitsForPower(gFound->version)) && !gForced) {
            // (What the Library says, where this start's try from Pictures\Megler said it; else the way round without it.)
            const std::string failed = appPackage::selfUpdateFailure();
            gSummary = !failed.empty() ? failed : appPackage::ownUpdateRefusedText(gFound->version, gFound->file, false);
            gStep = Step::idle;
            return;
        }
        gStep = Step::offering;
        const Found f = *gFound;
        lock.unlock();
        offer(shell, f);
        return;
    }
    default:
        return;
    }
}

} // namespace megler::app::ui::ota
