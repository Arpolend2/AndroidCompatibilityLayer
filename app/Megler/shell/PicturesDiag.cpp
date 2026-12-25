#include "pch.h"

#include "shell/PicturesDiag.h"

#include "shell/AppPackage.h"
#include "shell/Files.h"
#include "shell/Platform.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

using namespace winrt;
using namespace winrt::Windows::Storage;

namespace megler::app::picturesDiag {
namespace {

std::mutex gMutex;
std::condition_variable gReady;
bool gStarted = false, gFlagsDone = false;
StorageFolder gFolder{nullptr}; // the diagnosis's folder, where one asked for this package
std::mutex gCopyMutex;
List gList = List::unread; // the testers' list (gMutex)
std::string gListText;

void apartment() {
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (...) {
    }
}

/// A name a flag may have (core: mg_flag): letters, digits, '-', '_' and '.', as trace-calls-X.0h3 has.
bool flagName(const std::wstring& name) {
    if (name.empty() || name.size() > 120 || name[0] == L'.') return false;
    for (wchar_t c : name)
        if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_' || c == L'.'))
            return false;
    return true;
}

StorageFolder child(StorageFolder const& folder, const std::wstring& name) {
    if (!folder) return nullptr;
    auto item = folder.TryGetItemAsync(name).get();
    return item ? item.try_as<StorageFolder>() : nullptr;
}

std::set<std::wstring> lines(const std::string& text) {
    std::set<std::wstring> out;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::wstring name = widen(text.substr(at, end - at));
        if (flagName(name)) out.insert(name);
        at = end + 1;
    }
    return out;
}

/// The flags the folder's "flags" names, in LocalState\flags; those put there so before and not named now, taken away. A flag
/// that was there already (the portal's) is not written down as the folder's, and stays when the folder goes. Those its
/// "flags-off" names are taken away whoever put them there, and not put there even where "flags" names them too.
void placeFlags(StorageFolder const& folder) {
    const std::wstring local = platform::localStateDirectory();
    const std::wstring dir = local + L"\\flags", record = local + L"\\flags-from-pictures.txt";
    std::set<std::wstring> wanted, off;
    if (auto flags = child(folder, L"flags"))
        for (auto const& file : flags.GetFilesAsync().get())
            if (flagName(std::wstring(file.Name()))) wanted.insert(std::wstring(file.Name()));
    if (auto flags = child(folder, L"flags-off"))
        for (auto const& file : flags.GetFilesAsync().get())
            if (flagName(std::wstring(file.Name()))) off.insert(std::wstring(file.Name()));
    for (const auto& name : off) {
        wanted.erase(name);
        if (files::remove(dir + L"\\" + name))
            shellLog::write("diag: the flag " + narrow(name) + " is off: Pictures\\Megler\\diag's flags-off names it");
    }
    std::string text;
    const std::set<std::wstring> before = files::read(record, text) ? lines(text) : std::set<std::wstring>();
    for (const auto& name : before)
        if (!wanted.count(name) && files::remove(dir + L"\\" + name))
            shellLog::write("diag: the flag " + narrow(name) + " is off: Pictures\\Megler\\diag names it no longer");
    std::string ours, said;
    for (const auto& name : wanted) {
        const std::wstring path = dir + L"\\" + name;
        if (!before.count(name) && files::exists(path)) continue;
        files::makeDirectories(dir);
        if (!files::exists(path)) files::write(path, "x");
        ours += narrow(name) + "\n";
        said += (said.empty() ? "" : ", ") + narrow(name);
    }
    if (ours.empty()) files::remove(record);
    else files::write(record, ours);
    if (!said.empty()) shellLog::write("diag: flags from Pictures\\Megler\\diag: " + said);
}

/// A file of LocalState copied into the folder: the first time as a new file, then written over in place. A file replaced every
/// 10 s is a new object on the phone each time, and a PC's MTP view of the folder lost the log so: its owner saw the pictures,
/// written once, and no log (package 632).
void copyOut(StorageFolder const& folder, const wchar_t* name) {
    static std::atomic<int> failures{0};
    std::lock_guard<std::mutex> lock(gCopyMutex);
    try {
        const std::wstring path = platform::localStateDirectory() + L"\\" + name;
        if (!files::exists(path)) return;
        auto there = folder.TryGetItemAsync(name).get();
        if (auto dest = there ? there.try_as<StorageFile>() : nullptr) {
            std::string bytes;
            if (!files::read(path, bytes)) return;
            auto stream = dest.OpenAsync(FileAccessMode::ReadWrite).get();
            stream.Size(0);
            winrt::Windows::Storage::Streams::DataWriter writer(stream);
            writer.WriteBytes(winrt::array_view<const uint8_t>(reinterpret_cast<const uint8_t*>(bytes.data()),
                                                               reinterpret_cast<const uint8_t*>(bytes.data()) + bytes.size()));
            writer.StoreAsync().get();
            writer.FlushAsync().get();
            writer.DetachStream();
            stream.Close();
            return;
        }
        auto file = StorageFile::GetFileFromPathAsync(path).get();
        file.CopyAsync(folder, name, NameCollisionOption::ReplaceExisting).get();
    } catch (hresult_error const& e) {
        if (failures++ < 3) shellLog::write("diag: " + narrow(name) + " could not be copied to Pictures\\Megler\\diag: " + narrow(e.message()));
    } catch (...) {
        if (failures++ < 3) shellLog::write("diag: " + narrow(name) + " could not be copied to Pictures\\Megler\\diag");
    }
}

/// The pictures the flag trace-views saves in an app's files (megler.ViewRoot: screen-N.png, window-I-N.png), into the folder:
/// each new one once, a file of the same name again when its size changed. What was drawn, where no Device Portal can fetch them.
void copyPictures(StorageFolder const& folder, const std::string& package, std::map<std::wstring, uint64_t>& copied) {
    static std::atomic<int> failures{0};
    if (package.empty()) return;
    const std::wstring dir = platform::localStateDirectory() + L"\\apps\\" + widen(package) + L"\\data\\files";
    for (const wchar_t* pattern : {L"screen-*.png", L"window-*.png"}) {
        for (const auto& name : files::list(dir, pattern)) {
            const uint64_t size = files::size(dir + L"\\" + name);
            auto at = copied.find(name);
            if (size == 0 || (at != copied.end() && at->second == size)) continue;
            std::lock_guard<std::mutex> lock(gCopyMutex);
            try {
                auto file = StorageFile::GetFileFromPathAsync(dir + L"\\" + name).get();
                file.CopyAsync(folder, name, NameCollisionOption::ReplaceExisting).get();
                copied[name] = size;
            } catch (...) {
                if (failures++ < 3) shellLog::write("diag: " + narrow(name) + " could not be copied to Pictures\\Megler\\diag");
                copied[name] = size;
            }
        }
    }
}

/// The logs of Megler's own checks (shell/Checks.cpp: the Self-test's, the probe's, and the core's steps of the Self-test, each
/// line on disk before the next) into the folder, each again when it has grown: megler.log has only their first and last lines,
/// and LocalState is out of reach where no Device Portal is.
void copyChanged(StorageFolder const& folder, std::initializer_list<const wchar_t*> names, std::map<std::wstring, uint64_t>& copied) {
    for (const wchar_t* name : names) {
        const uint64_t size = files::size(platform::localStateDirectory() + L"\\" + name);
        auto at = copied.find(name);
        if (size == 0 || (at != copied.end() && at->second == size)) continue;
        copyOut(folder, name);
        copied[name] = size;
    }
}
void copyChecks(StorageFolder const& folder, std::map<std::wstring, uint64_t>& copied) {
    copyChanged(folder, {L"megler-selftest.log", L"megler-selftest-steps.log", L"megler-probe.log"}, copied);
}

/// Mesa's own logs, which its driver writes beside megler.log under the flag mesa-diag (core/src/ndk/mg_egl.c, mesa_load):
/// fd_kmt's statistics every 2 s and the shared pbuffers it could not make, each again when it has changed; and, with
/// mesa-env-FDKMT_DUMP_HANG=1 too, the command buffers of the first two waits on a hung GPU (fdkmt_hang_<n>.bin).
void copyMesa(StorageFolder const& folder, std::map<std::wstring, uint64_t>& copied) {
    copyChanged(folder, {L"fdkmt.log", L"fd_egl_share.log", L"fdkmt_hang_1.bin", L"fdkmt_hang_2.bin", L"fdkmt-steps.txt",
                         L"fdkmt-steps.prev.txt", L"fdkmt-submit-1.bin", L"fdkmt-submit-2.bin", L"fdkmt-submit-3.bin",
                         L"fdkmt-submit-4.bin", L"fdkmt-submit-5.bin", L"fdkmt-submit-6.bin"},
                copied);
}

/// The newest folder mesa-<n> of the diagnosis's folder (the largest n), copied into LocalState\mesa: Mesa's DLLs for the flag
/// mesa-local (core/src/ndk/mg_egl.c, mesa_load), a build of its driver tried on the phone without a package of Megler's made
/// for it. A new folder for each build, as MTP writes no file over another; copied again only when another is the newest
/// (LocalState\mesa\from.txt names the one there).
void placeMesa(StorageFolder const& folder) {
    if (!folder) return;
    StorageFolder newest{nullptr};
    long best = -1;
    for (auto const& f : folder.GetFoldersAsync().get()) {
        const std::wstring name(f.Name());
        if (name.rfind(L"mesa-", 0) != 0) continue;
        const long n = wcstol(name.c_str() + 5, nullptr, 10);
        if (n > best) {
            best = n;
            newest = f;
        }
    }
    if (!newest) return;
    const std::wstring dir = platform::localStateDirectory() + L"\\mesa", record = dir + L"\\from.txt";
    const std::string from = narrow(std::wstring(newest.Name()));
    std::string had;
    if (files::read(record, had) && had == from) return;
    files::makeDirectories(dir);
    auto target = StorageFolder::GetFolderFromPathAsync(dir).get();
    std::string said;
    for (auto const& file : newest.GetFilesAsync().get()) {
        file.CopyAsync(target, file.Name(), NameCollisionOption::ReplaceExisting).get();
        const std::wstring name(file.Name());
        said += (said.empty() ? "" : ", ") + narrow(name) + format(" (%llu bytes)", (unsigned long long)files::size(dir + L"\\" + name));
    }
    files::write(record, from);
    shellLog::write("diag: Mesa's DLLs of Pictures\\Megler\\diag's " + from + " are in LocalState\\mesa now: " + said);
}

/// The folder looked for and the flags put in place. Whatever goes wrong only costs the diagnosis: this runs at every start of
/// every package of Megler's, and a throw out of a thread would end the app.
StorageFolder lookAndPlace(const std::string& name) {
    StorageFolder folder{nullptr};
    try {
        folder = child(child(child(KnownFolders::PicturesLibrary(), L"Megler"), L"diag"), widen(name));
    } catch (hresult_error const& e) {
        shellLog::write("diag: Pictures\\Megler\\diag could not be looked at: " + narrow(e.message()));
    } catch (...) {
        shellLog::write("diag: Pictures\\Megler\\diag could not be looked at");
    }
    try {
        placeFlags(folder);
    } catch (hresult_error const& e) {
        shellLog::write("diag: the flags in Pictures\\Megler\\diag could not be read: " + narrow(e.message()));
    } catch (...) {
        shellLog::write("diag: the flags in Pictures\\Megler\\diag could not be read");
    }
    try {
        placeMesa(folder);
    } catch (hresult_error const& e) {
        shellLog::write("diag: Mesa's DLLs in Pictures\\Megler\\diag could not be copied: " + narrow(e.message()));
    } catch (...) {
        shellLog::write("diag: Mesa's DLLs in Pictures\\Megler\\diag could not be copied");
    }
    return folder;
}

/// The testers' list, Pictures\Megler\diag\update-after.txt (shell/AfterUpdate.h), read into gList: none where it is not there
/// or cannot be read (64 KB at most).
void readUpdateList() {
    List list = List::none;
    std::string text;
    try {
        StorageFolder diag = child(child(KnownFolders::PicturesLibrary(), L"Megler"), L"diag");
        auto item = diag ? diag.TryGetItemAsync(L"update-after.txt").get() : nullptr;
        if (auto file = item ? item.try_as<StorageFile>() : nullptr) {
            auto buffer = FileIO::ReadBufferAsync(file).get();
            if (buffer.Length() <= 64 * 1024) {
                text.resize(buffer.Length());
                if (!text.empty())
                    Streams::DataReader::FromBuffer(buffer).ReadBytes(
                        winrt::array_view<uint8_t>(reinterpret_cast<uint8_t*>(&text[0]), reinterpret_cast<uint8_t*>(&text[0]) + text.size()));
                list = List::read;
            } else {
                shellLog::write(format("update after: Pictures\\Megler\\diag\\update-after.txt is too big (%u bytes): passed over", unsigned(buffer.Length())));
            }
        }
    } catch (hresult_error const& e) {
        shellLog::write("update after: Pictures\\Megler\\diag\\update-after.txt could not be read: " + narrow(e.message()));
    } catch (...) {
        shellLog::write("update after: Pictures\\Megler\\diag\\update-after.txt could not be read");
    }
    std::lock_guard<std::mutex> lock(gMutex);
    gList = list;
    gListText = std::move(text);
}

} // namespace

List updateList(std::string* text) {
    std::lock_guard<std::mutex> lock(gMutex);
    if (text) *text = gListText;
    return gList;
}

void start() {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gStarted) return;
        gStarted = true;
    }
    auto work = [] {
        apartment();
        StorageFolder folder{nullptr};
        std::string name = "megler";
        try {
            if (appPackage::isSingleApp()) name = appPackage::single().package;
            folder = lookAndPlace(name);
        } catch (...) {
        }
        {
            std::lock_guard<std::mutex> lock(gMutex);
            gFolder = folder;
            gFlagsDone = true;
        }
        gReady.notify_all();
        // (After the flags: an app's run waits for those, nobody for the list but Megler's Update All by itself.)
        if (name == "megler") readUpdateList();
        if (!folder) return;
        shellLog::write("diag: Pictures\\Megler\\diag\\" + name + " asks for this package's log: it is copied there every 10 s");
        shellLog::flush();
        copyOut(folder, L"megler.prev.log");
        std::map<std::wstring, uint64_t> pictures, checks, mesa;
        for (;;) {
            shellLog::flush();
            copyOut(folder, L"megler.log");
            try {
                if (appPackage::isSingleApp()) copyPictures(folder, name, pictures);
                else copyChecks(folder, checks);
                copyMesa(folder, mesa);
            } catch (...) {
            }
            std::this_thread::sleep_for(std::chrono::seconds(10));
        }
    };
    try {
        std::thread(work).detach();
    } catch (...) {
        // (No thread for it: no diagnosis, and nobody waits for one; no list either.)
        std::lock_guard<std::mutex> lock(gMutex);
        gFlagsDone = true;
        gList = List::none;
    }
}

void waitForFlags() {
    start();
    std::unique_lock<std::mutex> lock(gMutex);
    gReady.wait_for(lock, std::chrono::seconds(5), [] { return gFlagsDone; });
}

void exportNow() {
    StorageFolder folder{nullptr};
    {
        std::lock_guard<std::mutex> lock(gMutex);
        folder = gFolder;
    }
    if (!folder) return;
    try {
        auto done = std::make_shared<std::promise<void>>();
        auto finished = done->get_future();
        std::thread([folder, done] {
            apartment();
            shellLog::flush();
            copyOut(folder, L"megler.log");
            done->set_value();
        }).detach();
        finished.wait_for(std::chrono::seconds(2));
    } catch (...) {
    }
}

} // namespace megler::app::picturesDiag
