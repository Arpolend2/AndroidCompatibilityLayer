// The shell's start and its copies, tested on a PC: tools/build-tests.sh win builds this program (mg_shell_tests.exe)
// from the very files the phone's package is built from -- shell/Files.cpp, ShellLog.cpp, Startup.cpp, BundledApks.cpp,
// Placement.cpp, SharedApks.cpp, Settings.cpp, Strings.cpp and player/PermissionRules.cpp -- with the few stand-ins below
// for the rest of the shell, and runs it on a scratch folder of its own:
//
//   - paths that are not absolute (made from a folder Windows gave none of: a package on a memory card may have no shared
//     folder) refused by every function of shell/Files.cpp, nothing made, written, listed or removed at a drive's root, and
//     no drive's or volume's root removed whole;
//   - files::same; files::copyWhole through Windows's cache and past it (COPY_FILE_NO_BUFFERING, from 8 MB), with what
//     its progress is told; files::mend of a copy with a byte wrong; files::treeSize of a folder with folders in it;
//   - the log: the core's word on a process about to end ("host: ..." at the error level) and writeNow's line are in the
//     file the moment they are said, not at the writer's next turn; a write of the file made to stand holds up no other
//     thread's line, and what was said meanwhile follows it in the file;
//   - the start's steps and its watch (shell/Startup.h): a step said at once, the watch's lines while the window is not
//     shown, and none after it is;
//   - bundledApks::plan on a library and a shared folder in each state a phone's can be in (a first start's, all copied,
//     the stamp missing, a copy that is not the package's, microG's of another size, an installed app whose package
//     is gone), and bundledApks::start's copies made on their thread, each said in the log before it begins and after,
//     then the once-a-build check, which leaves out the copies just made;
//   - which folders of the shared folder's apks an installed package reads and which go (shell/SharedApks.h): a package
//     installed by Windows's own installer (Open the Package) or by Windows after Megler gave up on it, one waiting for
//     Windows's installer, Megler's own installs, Update All, Google Play services from Megler's newer APK, packages made
//     before Megler wrote down which folder a package reads; and on the disk, make's records, a listing read, decided and
//     carried out, a folder whose APK an app has open left whole, each decision said once;
//   - an app's permissions (player/PermissionRules.cpp): the user's answers kept in its settings and forgotten, what the app
//     is told of each kind of group -- a refused group Megler has nothing behind, Megler's no over Windows' yes, a group
//     asked every time --, the groups a manifest asks for, and Google Play services' own location in Megler's settings;
//   - the versions of the apps' own packages (shell/PackageVersions.h): which Megler made one, the next one a build makes
//     of an app (Aurora Store's update of an app made its package again with the same version, 0x80073CFB), Windows' order;
//   - Megler's own update as its screens tell of it (shell/OwnUpdate.h): how fast its download comes -- not known at
//     first, the mean of its last five seconds, nothing coming, anew after a pause --, how long it has left, and the line
//     that says how far it is; and of the file fetched with the browser instead, the names in Pictures\Megler that are
//     Megler's packages for one Windows and processor, a whole package's end, the folder as its owner finds it, the text;
//   - its download going on from where it stopped (shell/HttpRange.cpp, issue #105): Content-Range read, the Range asked, and
//     downloads from a server of the tests' own on 127.0.0.1 -- cut off and asked again from there, going on from an earlier
//     start's .part, a server that ignores Range, a .part longer than the file, Stop, a missing file;
//   - Megler's own update downloaded in part (shell/OwnDelta.h): a newer package put together byte for byte from an older
//     one and ranges of the new one, on packages made here as makeappx makes them -- entries the same, moved, removed,
//     added, renamed, a block changed in a deflated file and in a stored one --, its SHA-256 as it was written; local headers
//     that are not as the central directory says, a base with a bit flipped, a connection that breaks off, files that are
//     no ZIP archives, a download given up once planned;
//   - the phone's picker and camera for an app (player/PickerHost.cpp): Windows' picker's filter, start and view for the
//     MIME types an app asks for, the flags that answer a request in place of the user (pick-cancel, pick-file-<name>), and
//     files handed over copied into the request's folder -- a name already there made unique, one missing a failure -- with
//     the core told (megler_pick_done, stood in for below), and the thunk answering from the flags with no window to show a
//     picker over. The pickers themselves need a user and an app's window: not here;
//   - Graphics (shell/Graphics.cpp): which files of a package are Mesa's freedreno, an app's choice of ANGLE or Mesa from
//     its own setting, Megler's and the package's default, what its process starts with where its package lacks Mesa, and
//     the record of which packages were made with Mesa;
//   - the screen saver (shell/ScreenSaver.h): its delay as Megler's Settings keep it, the time without input that shows it,
//     and the path of Megler's mark -- within the screen, edge to edge at one speed, another colour at each bounce, over
//     the whole screen in time. Its drawing needs a window: not here;
//   - Megler kept running out of sight (shell/ExtendedExecution.h): which extended execution session is asked for, kept, let
//     go of or changed for whom -- the unconstrained one for Megler's own work where it may be had, the ordinary one for an
//     app's Keeps Running, a kind changed only while Megler is shown, none asked again after a refusal until it is --; the
//     time a work took, out of sight and suspended, and the time Megler ran (what its waits count), and the line at its end.
//     The session itself is Windows's to give: not here;
//   - Update All by itself after Megler updated itself (shell/AfterUpdate.h): when it starts, once for each version and
//     again after a start closed in the middle, what it waits for (the battery, an app running in Megler, the list, other
//     installs) and what it says then;
//   - the phone's network for an app's ConnectivityManager (player/NetworkState.cpp): Windows' profiles as the core is told of
//     them -- the Internet, a captive portal, a Wi-Fi network without the Internet, none; Wi-Fi, cellular, Ethernet; metered by
//     cost, roaming or a data limit --, the log's words, and this PC's own network told to the core (megler_set_network, stood
//     in for below) once, and at no second watch.
//   - an app's own package that ends to be started again where Windows restarts no package (shell/Relaunch.h): the file its
//     process holds while it ends, unshared, and Megler's wait for its end -- not over while the file is held, over at once
//     when it is let go of (as at the process's end), the file removed then -- and names that are no package's refused.
//   - Windows' volume, which Android's media volume is (player/WindowsVolume.cpp): the phone's volumes read from the bytes
//     of the state its audio policy service publishes (a Lumia 650's), and state that is not volumes refused; which volume
//     is followed where -- a phone's Media + apps volume, never a phone's endpoint volume (the call's, which refuses every
//     change), a PC's endpoint volume --; Android's 15 steps of a level; and this PC's own endpoint volume asked once
//     through ActivateAudioInterfaceAsync, nothing set (a desktop process's answer, not an app container's);
//   - the Probe's TPM step through the Windows Runtime (shell/TpmHello.cpp) without its flag: what it says of the system's
//     id and of Windows Hello's keys, and that it makes no key and shows no dialog; and a device's own certificate names
//     with their long runs of hex or base64 taken out.
//
// A Lumia 630's Megler 0.1.0.671 was ended at every start while it made those copies on its UI thread before its window
// was shown (library/Library.cpp); what is tested here is the way they are made since.
//
// Usage: mg_shell_tests <scratch folder>. Each check is a line; the last line counts them, and the exit code is 1 when one
// failed. Not an app container: what Windows's broker refuses an app is not found out here.
#include "pch.h"

#include "library/Library.h"
#include "player/NetworkState.h"
#include "player/PermissionHost.h"
#include "player/PickerHost.h"
#include "player/WindowsVolume.h"
#include "shell/AfterUpdate.h"
#include "shell/AppPackage.h"
#include "shell/BundledApks.h"
#include "shell/ExtendedExecution.h"
#include "shell/Files.h"
#include "shell/Graphics.h"
#include "shell/HttpRange.h"
#include "shell/OwnDelta.h"
#include "shell/OwnUpdate.h"
#include "shell/PackageVersions.h"
#include "shell/Placement.h"
#include "shell/Platform.h"
#include "shell/Relaunch.h"
#include "shell/ScreenSaver.h"
#include "shell/Settings.h"
#include "shell/SharedApks.h"
#include "shell/ShellLog.h"
#include "shell/Startup.h"
#include "shell/Strings.h"
#include "shell/Text.h"
#include "shell/TpmHello.h"

#include "megler.h"

#include <winsock2.h>
#pragma comment(lib, "ws2_32.lib")
// (The core's zlib, which shell/OwnDelta.cpp inflates with: the packages the partial download is tried on are made with it.)
#include "../third_party/zlib/zlib.h"

#include <bcrypt.h>

#include <atomic>
#include <cstdio>
#include <thread>

namespace megler::app {

namespace {
std::wstring gLocal, gInstall, gShared;
} // namespace

// What the copies' code asks of the rest of the shell: the folders, the tests' own; no app's own package; no report of an
// APK (the core is not in this program), and what a report says of a permission as library/Library.cpp says it.
ApkReport ApkReport::parse(const std::string&) { return ApkReport(); }
bool ApkReport::asks(const std::string& permission) const {
    if (!permissionsKnown) return true;
    for (size_t i = 0; i < permissions.size(); ++i)
        if (permissions[i] == permission) return i >= permissionMaxSdk.size() || permissionMaxSdk[i] == 0 || permissionMaxSdk[i] >= 34;
    return false;
}

namespace platform {
const std::wstring& localStateDirectory() { return gLocal; }
const std::wstring& installDirectory() { return gInstall; }
std::string packageVersion() { return "0.1.0.0"; }
bool isMobile() { return false; }
} // namespace platform

namespace appPackage {
std::wstring sharedFolder() { return gShared; }
const SingleApp& single() {
    static const SingleApp none;
    return none;
}
} // namespace appPackage

} // namespace megler::app

extern "C" char* megler_apk_report(const char*) { return nullptr; }
extern "C" void megler_free(void*) {}

// The core's side of the picker (player/PickerHost.cpp answers it): each answer kept for the tests, from whatever thread.
namespace {
struct PickDone {
    unsigned id = 0;
    int status = -1;
    std::vector<std::string> names;
};
std::mutex gPickMutex;
std::vector<PickDone> gPicksDone;
} // namespace
extern "C" void megler_pick_done(unsigned id, int status, int count, const char* const* names) {
    PickDone d;
    d.id = id;
    d.status = status;
    for (int i = 0; i < count; ++i) d.names.push_back(names[i]);
    std::lock_guard<std::mutex> lock(gPickMutex);
    gPicksDone.push_back(d);
}

// The core's side of the network (player/NetworkState.cpp tells it): each state it was told, from whatever thread.
namespace {
std::mutex gNetworkMutex;
std::vector<megler_network> gNetworksTold;
} // namespace
extern "C" void megler_set_network(const megler_network* now) {
    std::lock_guard<std::mutex> lock(gNetworkMutex);
    gNetworksTold.push_back(now ? *now : megler_network{});
}

using namespace megler::app;

namespace {

int gChecks = 0, gFailed = 0;

void check(bool ok, const std::string& what) {
    gChecks++;
    if (!ok) gFailed++;
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    fflush(stdout);
}

/// `n` bytes of a sequence of its own (`seed`), into `path`.
bool makeFile(const std::wstring& path, uint64_t n, uint32_t seed) {
    std::string data(size_t(n), '\0');
    uint32_t x = seed * 2654435761u + 1;
    for (char& c : data) {
        x = x * 1664525u + 1013904223u;
        c = char(x >> 24);
    }
    return files::write(path, data);
}

/// The byte at `at` of `path` made another.
bool spoil(const std::wstring& path, uint64_t at) {
    HANDLE h = CreateFile2(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER pos = {};
    pos.QuadPart = LONGLONG(at);
    char c = 0;
    DWORD n = 0;
    bool ok = SetFilePointerEx(h, pos, nullptr, FILE_BEGIN) && ReadFile(h, &c, 1, &n, nullptr) && n == 1;
    c = char(c ^ 0x5A);
    ok = ok && SetFilePointerEx(h, pos, nullptr, FILE_BEGIN) && WriteFile(h, &c, 1, &n, nullptr) && n == 1 && FlushFileBuffers(h);
    CloseHandle(h);
    return ok;
}

/// The log's file as it is: what is in it without the writer's next turn.
std::string logText() {
    std::string text;
    files::read(gLocal + L"\\megler.log", text);
    return text;
}

/// The log's file once every line said is written out.
std::string writtenLog() {
    shellLog::flush();
    return logText();
}

size_t count(const std::string& text, const std::string& what) {
    size_t n = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + what.size())) n++;
    return n;
}

/// What a copy's progress was told: the stages in the order they came, the last of each.
struct Told {
    std::vector<files::Stage> stages;
    uint64_t lastDone = 0, lastTotal = 0;
    files::Progress progress() {
        return [this](files::Stage stage, uint64_t done, uint64_t total) {
            if (stages.empty() || stages.back() != stage) stages.push_back(stage);
            lastDone = done;
            lastTotal = total;
        };
    }
};

/// Paths that are not absolute -- what is made from a folder Windows gave none of, as a package on a memory card may have no
/// shared folder ("" + L"\\apks\\...") -- are refused, and nothing is made, written, listed or removed at a drive's root.
void testPaths(const std::wstring& root) {
    printf("paths that are not absolute\n");
    const std::wstring atRoot = L"\\megler-shell-tests-" + std::to_wstring(GetCurrentProcessId());
    check(!files::makeDirectories(atRoot + L"\\apks\\x") && GetLastError() == ERROR_BAD_PATHNAME,
          "makeDirectories refuses a folder at the drive's root (as \"\" + \"\\apks\\...\" would be)");
    check(!files::makeDirectory(atRoot) && GetLastError() == ERROR_BAD_PATHNAME, "makeDirectory refuses one");
    check(!files::write(atRoot + L".txt", "x") && GetLastError() == ERROR_BAD_PATHNAME, "write refuses a file at the drive's root");
    check(!files::append(atRoot + L".txt", "x") && GetLastError() == ERROR_BAD_PATHNAME, "append refuses one");
    files::write(gLocal + L"\\paths.txt", "x");
    check(!files::copy(gLocal + L"\\paths.txt", atRoot + L".txt") && GetLastError() == ERROR_BAD_PATHNAME, "copy refuses one");
    uint64_t mended = 0;
    check(!files::copyWhole(gLocal + L"\\paths.txt", atRoot + L".txt", mended) && GetLastError() == ERROR_BAD_PATHNAME, "copyWhole refuses one");
    check(!files::move(gLocal + L"\\paths.txt", atRoot + L".txt") && GetLastError() == ERROR_BAD_PATHNAME && files::exists(gLocal + L"\\paths.txt"),
          "move refuses one, and the file stays where it was");
    check(GetFileAttributesW(atRoot.c_str()) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW((atRoot + L".txt").c_str()) == INVALID_FILE_ATTRIBUTES,
          "nothing was made at the drive's root");
    // (Should any of it have been made after all, it goes.)
    DeleteFileW((atRoot + L".txt").c_str());
    RemoveDirectoryW((atRoot + L"\\apks\\x").c_str());
    RemoveDirectoryW((atRoot + L"\\apks").c_str());
    RemoveDirectoryW(atRoot.c_str());
    // What is at the drive's root is not looked at either: Windows's own folder, there on this PC's drive.
    std::string text;
    check(!files::exists(L"\\Windows") && files::size(L"\\Windows\\win.ini") == 0 && !files::read(L"\\Windows\\win.ini", text),
          "exists, size and read do not look at the drive's root (\\Windows)");
    check(files::list(L"", L"*").empty() && files::listFolders(L"", L"*").empty() && files::listFolders(L"\\", L"*").empty() &&
              files::list(L"\\Windows", L"*.ini").empty(),
          "the lists of no folder and of the drive's root are empty");
    check(!files::removeTree(L"") && GetLastError() == ERROR_BAD_PATHNAME && !files::removeTree(atRoot) && GetLastError() == ERROR_BAD_PATHNAME,
          "removeTree refuses no folder and a folder at the drive's root");
    // A drive's root is not removed whole: tried on a letter no drive has, so that nothing could go were it not refused.
    wchar_t letter = 0;
    const DWORD drives = GetLogicalDrives();
    for (wchar_t c = L'Z'; c >= L'D' && !letter; c--)
        if (!(drives & (1u << (c - L'A')))) letter = c;
    if (letter) {
        const std::wstring drive = std::wstring(1, letter) + L":\\";
        bool refused = true;
        for (const std::wstring& r : {drive, drive.substr(0, 2), L"\\\\?\\" + drive, std::wstring(L"\\\\?\\Volume{00000000-0000-0000-0000-000000000000}\\"),
                                      std::wstring(L"\\\\no-such-server\\share")}) {
            SetLastError(0);
            refused = !files::removeTree(r) && GetLastError() == ERROR_BAD_PATHNAME && refused;
        }
        check(refused, "removeTree refuses a drive's root, a volume's and a share's (" + narrow(drive) + ", " + narrow(drive.substr(0, 2)) +
                           ", \\\\?\\" + narrow(drive) + ", \\\\?\\Volume{...}\\, \\\\server\\share)");
    }
    check(count(writtenLog(), "files: a path that is not absolute was refused") == 1 &&
              writtenLog().find("\"" + narrow(atRoot) + "\\apks\\x\"") != std::string::npos,
          "the log says the first path refused, once");
    // An absolute path is as it was.
    check(files::makeDirectories(root + L"\\paths\\a\\b") && files::write(root + L"\\paths\\a\\b\\c.txt", "c") && files::removeTree(root + L"\\paths") &&
              !files::exists(root + L"\\paths"),
          "an absolute path is made, written and removed as before");
}

/// The package volume every package Megler installs goes to: the one its own install folder is on (shell/Placement.h,
/// volumeHolding), as Windows's package manager would list them on a PC, on a phone (the data volume mounted at C:\Data,
/// perhaps also called U:), and with a memory card.
void testPlacement(const std::wstring& root) {
    printf("placement\n");
    using placement::Volume;
    using placement::volumeHolding;
    const std::vector<Volume> pc = {{L"\\\\?\\Volume{11111111-0000-0000-0000-000000000000}", L"C:\\Program Files\\WindowsApps", L"C:\\"},
                                    {L"\\\\?\\Volume{22222222-0000-0000-0000-000000000000}", L"D:\\WindowsApps", L"D:\\"}};
    check(volumeHolding(pc, L"C:\\Program Files\\WindowsApps\\Megler_0.1.0.673_x64__7p434m16tbgc6") == 0, "a PC: Megler on the system's volume");
    check(volumeHolding(pc, L"D:\\WindowsApps\\Megler_0.1.0.673_x64__7p434m16tbgc6") == 1, "a PC: Megler on another drive's");
    check(volumeHolding(pc, L"d:\\windowsapps\\MEGLER_0.1.0.673_x64__7p434m16tbgc6\\") == 1 &&
              volumeHolding(pc, L"\\\\?\\D:\\WindowsApps\\Megler_0.1.0.673_x64__7p434m16tbgc6") == 1 &&
              volumeHolding(pc, L"D:/WindowsApps/Megler_0.1.0.673_x64__7p434m16tbgc6") == 1,
          "names compared without regard to case, \"\\\\?\\\", '/' or a separator at the end");
    // A phone: its packages in C:\Data\Programs\WindowsApps (C:\data, as Windows gives Megler its install folder), a card's on D:.
    const std::vector<Volume> phone = {{L"\\\\?\\Volume{aaaaaaaa-0000-0000-0000-000000000000}", L"C:\\Data\\Programs\\WindowsApps", L"C:\\Data\\"},
                                       {L"\\\\?\\Volume{bbbbbbbb-0000-0000-0000-000000000000}", L"D:\\WPSystem\\Apps", L"D:\\"}};
    check(volumeHolding(phone, L"C:\\data\\Programs\\WindowsApps\\Megler_0.1.0.673_arm__7p434m16tbgc6") == 0, "a phone: Megler in its memory");
    check(volumeHolding(phone, L"D:\\WPSystem\\Apps\\Megler_0.1.0.673_arm__7p434m16tbgc6") == 1, "a phone: Megler on its memory card");
    // A store path is a folder: one whose name begins as another's is not in it; the mount point is then what holds it.
    check(volumeHolding(phone, L"D:\\WPSystem\\AppsOld\\Megler_0.1.0.673_arm__7p434m16tbgc6") == 1, "a folder named as a store path begins is not in it");
    // The store path named by another drive than the install folder's (a phone's data volume as U:): its volume's name, as the
    // folder's own handle gives it, says which; without it, the longest mount point the folder is under.
    const std::vector<Volume> lettered = {{L"\\\\?\\Volume{aaaaaaaa-0000-0000-0000-000000000000}\\", L"U:\\Programs\\WindowsApps", L"U:\\"},
                                          {L"\\\\?\\Volume{cccccccc-0000-0000-0000-000000000000}", L"C:\\Programs\\WindowsApps", L"C:\\"},
                                          {L"\\\\?\\Volume{bbbbbbbb-0000-0000-0000-000000000000}", L"D:\\WPSystem\\Apps", L"D:\\"}};
    check(volumeHolding(lettered, L"C:\\data\\Programs\\WindowsApps\\Megler_0.1.0.673_arm__7p434m16tbgc6",
                        L"\\\\?\\Volume{AAAAAAAA-0000-0000-0000-000000000000}\\") == 0,
          "a store path named by another drive: the volume the folder's handle names");
    check(volumeHolding(lettered, L"C:\\data\\Programs\\WindowsApps\\Megler_0.1.0.673_arm__7p434m16tbgc6") == 1,
          "without the folder's volume, the mount point it is under");
    const std::vector<Volume> mounted = {{L"", L"", L"C:\\"}, {L"", L"", L"C:\\Data\\"}};
    check(volumeHolding(mounted, L"C:\\Data\\Programs\\WindowsApps\\Megler_0.1.0.673_arm__7p434m16tbgc6") == 1, "the longest mount point it is under");
    check(volumeHolding(phone, L"E:\\Apps\\Megler_0.1.0.673_arm__7p434m16tbgc6") == -1 && volumeHolding({}, L"C:\\Program Files\\WindowsApps\\Megler") == -1 &&
              volumeHolding(pc, L"") == -1 && volumeHolding(pc, L"WindowsApps\\Megler") == -1 && volumeHolding({{L"", L"", L""}}, L"C:\\x") == -1,
          "none where no volume holds it, there are none, or the folder is none or not absolute");
    // Where the apps are kept: the volume the user chose, by its name; Megler's own until then, and the question where there
    // is more than one to choose of.
    using placement::appsPlace;
    using placement::volumeNamed;
    check(volumeNamed(phone, L"\\\\?\\Volume{BBBBBBBB-0000-0000-0000-000000000000}\\") == 1 && volumeNamed(phone, L"") == -1 &&
              volumeNamed(phone, L"\\\\?\\Volume{dddddddd-0000-0000-0000-000000000000}") == -1 && volumeNamed(mounted, L"") == -1,
          "a volume by its name, without regard to case or a separator at the end; none for no name");
    placement::AppsPlace place = appsPlace(phone, L"", 1);
    check(place.volume == 1 && !place.chosen && place.ask, "nothing chosen, a phone with a card: Megler's own volume, and the user is asked");
    place = appsPlace(phone, L"\\\\?\\Volume{aaaaaaaa-0000-0000-0000-000000000000}", 1);
    check(place.volume == 0 && place.chosen && !place.ask, "the phone's memory chosen, Megler on the card: the phone's memory, no question");
    place = appsPlace(phone, L"\\\\?\\Volume{bbbbbbbb-0000-0000-0000-000000000000}", 0);
    check(place.volume == 1 && place.chosen && !place.ask, "the card chosen, Megler in the phone's memory: the card");
    const std::vector<Volume> alone = {phone[0]};
    place = appsPlace(alone, L"", 0);
    check(place.volume == 0 && !place.chosen && !place.ask, "one volume: nothing to ask");
    place = appsPlace(alone, L"\\\\?\\Volume{bbbbbbbb-0000-0000-0000-000000000000}", 0);
    check(place.volume == 0 && !place.chosen && !place.ask, "the card chosen and taken out for good: Megler's own, nothing to ask with one left");
    std::vector<Volume> cardOut = phone;
    cardOut[1].offline = true;
    place = appsPlace(cardOut, L"\\\\?\\Volume{bbbbbbbb-0000-0000-0000-000000000000}", 0);
    check(place.volume == 0 && !place.chosen && !place.ask, "the card chosen and not there now: Megler's own, and no question while one is left");
    std::vector<Volume> otherCard = phone;
    otherCard[1].name = L"\\\\?\\Volume{eeeeeeee-0000-0000-0000-000000000000}";
    place = appsPlace(otherCard, L"\\\\?\\Volume{bbbbbbbb-0000-0000-0000-000000000000}", 0);
    check(place.volume == 0 && !place.chosen && place.ask, "another card than the one chosen: the user is asked again");
    place = appsPlace(phone, L"", -1);
    check(place.volume == -1 && place.ask, "Megler's own volume not known: Windows is told none, and the user is asked");
    place = appsPlace(mounted, L"", 1);
    check(place.volume == 1 && !place.ask, "volumes without names, by which no choice could be kept: no question");
    place = appsPlace({}, L"\\\\?\\Volume{bbbbbbbb-0000-0000-0000-000000000000}", -1);
    check(place.volume == -1 && !place.chosen && !place.ask, "no volumes listed: none, no question");
    std::vector<Volume> titled = phone;
    titled[0].system = true;
    check(placement::volumeTitle(titled[0], true) == "The phone's memory" && placement::volumeTitle(titled[1], true) == "The memory card (D:)" &&
              placement::volumeTitle({L"\\\\?\\Volume{x}", L"", L""}, true) == "The memory card",
          "a phone's volumes as Megler's screens call them");
    check(placement::volumeTitle({pc[0].name, pc[0].storePath, pc[0].mountPoint, true}, false) == "Drive C: (Windows's)" &&
              placement::volumeTitle(pc[1], false) == "Drive D:" && placement::volumeTitle({L"\\\\?\\Volume{x}", L"", L""}, false) == "\\\\?\\Volume{x}",
          "a PC's: " + placement::volumeTitle(pc[1], false));
    // The drives the log says.
    check(placement::driveOf(L"C:\\Data\\Users") == L"C:" && placement::driveOf(L"d:/WPSystem") == L"D:" && placement::driveOf(L"\\\\?\\e:\\x") == L"E:" &&
              placement::driveOf(L"\\\\?\\Volume{abc}\\x") == L"\\\\?\\Volume{abc}" && placement::driveOf(L"\\\\server\\share\\x") == L"\\\\server\\share" &&
              placement::driveOf(L"\\\\?\\UNC\\server\\share\\x") == L"\\\\server\\share" && placement::driveOf(L"\\apks\\x").empty() &&
              placement::driveOf(L"").empty() && placement::driveOf(L"C:").empty(),
          "the drive of a path, of a volume's name, of a share; none of a path that is not absolute");
    // This PC's own: the scratch folder's volume as its handle names it, and the system's drive.
    const std::wstring volume = placement::volumeOf(root);
    check(volume.rfind(L"\\\\?\\Volume{", 0) == 0 && volume.back() == L'}', "the scratch folder's volume, from its handle: " + narrow(volume));
    check(placement::volumeOf(L"").empty() && placement::volumeOf(root + L"\\none").empty(), "no volume for no folder, nor for one that is not there");
    wchar_t system[MAX_PATH] = {};
    GetSystemDirectoryW(system, MAX_PATH);
    check(placement::onSystemDrive(system) && placement::onSystemDrive(L"") && !placement::onSystemDrive(system[0] == L'Q' ? L"R:\\x" : L"Q:\\x"),
          "the system's drive is told from another");
    check(placement::summary(root, gLocal, std::wstring()).find(", no shared folder") != std::string::npos &&
              placement::summary(root, gLocal, gShared).find("the shared folder on " + narrow(placement::driveOf(gShared))) != std::string::npos,
          "the log's summary: " + placement::summary(root, gLocal, gShared));
}

/// What an app's own package lacks of what Megler put in the shared folder for it (shell/Placement.h, missingFor): none, an
/// APK or Android's files not there -- a shared folder of another storage's has nothing of Megler's -- and what its screen says.
void testMissing(const std::wstring& root) {
    printf("an app's own package's files in the shared folder\n");
    using placement::Missing;
    const std::wstring shared = root + L"\\missing\\shared", folder = shared + L"\\apks\\MeglerApp.x\\0123", apk = folder + L"\\app.apk",
                       android = shared + L"\\android\\0.1.0.0";
    check(files::makeDirectories(folder) && files::makeDirectories(android) && files::write(apk, std::string("PK\3\4", 4) + "the rest") &&
              files::write(android + L"\\complete", "0.1.0.0"),
          "a shared folder as Megler fills it for an app");
    check(placement::missingFor(shared, apk, android) == Missing::nothing, "all there: nothing missing");
    check(placement::missingFor(std::wstring(), apk, android) == Missing::sharedFolder, "no shared folder");
    check(placement::missingFor(shared, std::wstring(), android) == Missing::apk, "no APK to look for");
    check(placement::missingFor(shared, apk, std::wstring()) == Missing::nothing, "no Android files named: not looked for");
    files::remove(android + L"\\complete");
    check(placement::missingFor(shared, apk, android) == Missing::androidFiles, "Android's files without their file complete");
    files::write(android + L"\\complete", "0.1.0.0");
    files::write(apk, "not a ZIP");
    check(placement::missingFor(shared, apk, android) == Missing::apk, "an APK that is no ZIP");
    files::remove(apk);
    check(placement::missingFor(shared, apk, android) == Missing::apk, "an APK that is not there");
    const std::wstring card = root + L"\\missing\\card-shared";
    files::makeDirectories(card);
    check(placement::missingFor(card, card + L"\\apks\\MeglerApp.x\\0123\\app.apk", card + L"\\android\\0.1.0.0") == Missing::apk,
          "a shared folder with nothing of Megler's in it");
    for (const Missing missing : {Missing::sharedFolder, Missing::apk, Missing::androidFiles}) {
        const std::string text = placement::missingText(missing, "Telegram", shared, true);
        check(text.rfind("Telegram can't start: ", 0) == 0 && text.find("nstall the app again") != std::string::npos &&
                  text.find("Moving the app changes nothing of this") != std::string::npos &&
                  text.find("whether an app is there or on the memory card") != std::string::npos &&
                  text.find("Apps' Storage") == std::string::npos && text.find("Settings › System › Storage") == std::string::npos &&
                  text.find("different storage") == std::string::npos,
              "its screen says what it lacks and what to do, and not to move the app: " + text);
    }
    check(placement::missingText(Missing::nothing, "Telegram", shared, true).empty(), "nothing missing, nothing said");
    check(placement::missingText(Missing::androidFiles, "Telegram", shared, true).find("install the app again from its Library") != std::string::npos &&
              placement::missingText(Missing::sharedFolder, "Telegram", shared, true).find("install the app again from its Library") != std::string::npos &&
              placement::missingText(Missing::apk, "Telegram", shared, true).find("its APK opened with Megler again") != std::string::npos &&
              placement::missingText(Missing::apk, "Telegram", shared, true).find("from its Library") == std::string::npos,
          "Android's files come back with an install from the Library; an APK that is gone has to be brought again");
    const std::string onPc = placement::missingText(Missing::apk, "Telegram", shared, false);
    check(onPc.find("whichever drive an app is on") != std::string::npos && onPc.find("memory card") == std::string::npos &&
              onPc.find("phone") == std::string::npos,
          "on desktop Windows, drives, and no phone or memory card: " + onPc);
    // What Megler says of itself at its start: nothing with a shared folder, wherever it is -- its apps find the one shared
    // folder from either storage -- and that no app can be installed where Windows gave it none.
    check(placement::meglerOnCardText(false, false, true).empty() && placement::meglerOnCardText(true, false, false).empty() &&
              placement::meglerOnCardText(true, false, true).empty(),
          "Megler with a shared folder says nothing: in the phone's memory, on a PC's other drive, on the memory card");
    const std::string none = placement::meglerOnCardText(true, true, true), pc = placement::meglerOnCardText(false, true, false),
                      inMemory = placement::meglerOnCardText(false, true, true);
    check(none.find("Megler is installed on the memory card") != std::string::npos && none.find("no shared folder there") != std::string::npos &&
              none.find("Settings › System › Storage") != std::string::npos && pc.find("no shared folder") != std::string::npos &&
              pc.find("system drive") != std::string::npos && inMemory.find("no shared folder") != std::string::npos &&
              inMemory.find("is installed on the memory card") == std::string::npos,
          "with no shared folder, on a phone's card, in its memory and on a PC: " + none);
}

void testFiles(const std::wstring& root) {
    printf("files\n");
    const std::wstring dir = root + L"\\files";
    files::makeDirectories(dir);
    const std::wstring a = dir + L"\\a.bin", b = dir + L"\\b.bin";
    check(makeFile(a, 300 * 1024 + 7, 1) && makeFile(b, 300 * 1024 + 7, 1), "two files of one sequence made");
    check(files::same(a, b), "same: alike files are the same");
    spoil(b, 200 * 1024);
    check(!files::same(a, b), "same: a byte changed in the middle is seen");
    makeFile(b, 300 * 1024 + 8, 1);
    check(!files::same(a, b), "same: files of two sizes are not the same");
    check(!files::same(a, dir + L"\\none.bin"), "same: a file that is not there is not the same");

    // Through Windows's cache: under unbufferedFrom.
    {
        Told told;
        uint64_t mended = 99;
        const bool ok = files::copyWhole(a, dir + L"\\small.copy", mended, told.progress());
        check(ok && mended == 0 && files::same(a, dir + L"\\small.copy"), "copyWhole: a small file copied whole, nothing mended");
        check(told.stages == std::vector<files::Stage>{files::Stage::copying, files::Stage::flushing, files::Stage::comparing},
              format("copyWhole: its progress told copying, putting on the disk, comparing, in that order (%u stages)", unsigned(told.stages.size())));
        check(told.lastDone == files::size(a) && told.lastTotal == files::size(a), "copyWhole: the comparing told of every byte");
    }
    // Past the cache: unbufferedFrom and more, of a size no whole number of sectors.
    const std::wstring big = dir + L"\\big.bin", bigCopy = dir + L"\\big.copy";
    const uint64_t bigSize = files::unbufferedFrom + 5 * 1024 * 1024 + 123;
    check(makeFile(big, bigSize, 2), format("a file of %llu bytes made", (unsigned long long)bigSize));
    {
        Told told;
        uint64_t mended = 99;
        const ULONGLONG began = GetTickCount64();
        const bool ok = files::copyWhole(big, bigCopy, mended, told.progress());
        check(ok && mended == 0 && files::same(big, bigCopy),
              format("copyWhole: a large file copied past the cache, whole, in %llu ms", (unsigned long long)(GetTickCount64() - began)));
        check(!told.stages.empty() && told.stages.front() == files::Stage::copying && told.stages.back() == files::Stage::comparing &&
                  told.lastDone == bigSize,
              "copyWhole: its progress told of the copy and of every byte compared");
    }
    // A byte wrong in the copy: its chunk written again from the source.
    {
        const uint64_t at = 5 * 1024 * 1024 + 4097;
        check(spoil(bigCopy, at) && !files::same(big, bigCopy), "a byte of the large copy changed");
        uint64_t mended = 0;
        std::vector<uint64_t> chunks;
        Told told;
        const bool ok = files::mend(big, bigCopy, mended, &chunks, told.progress());
        check(ok && mended == files::DiskFile::chunk && chunks.size() == 1 && chunks[0] == (at & ~uint64_t(files::DiskFile::chunk - 1)),
              format("mend: the chunk with the byte written again (%llu bytes mended, %u chunks)", (unsigned long long)mended, unsigned(chunks.size())));
        check(files::same(big, bigCopy), "mend: the copy is the source's byte for byte again");
        check(told.lastDone == bigSize, "mend: its progress told of every byte compared");
    }
    uint64_t none = 0;
    check(!files::copyWhole(dir + L"\\none.bin", dir + L"\\none.copy", none) && !files::exists(dir + L"\\none.copy"),
          "copyWhole: a file that is not there is not copied, and nothing is made");

    // A folder's APKs copied beside a copy of an APK, as Google Play services' splits are beside its shared copy
    // (appPackage::registerServiceApk): each whole through a .part of its own, those there of the same size kept, nothing else of
    // the folder taken (a cut resource table the core keeps beside a split, an .apk.part of a copy that never ended).
    {
        const std::wstring splits = dir + L"\\app.apk.splits", beside = dir + L"\\GmsCore.apk.splits";
        files::makeDirectories(splits);
        check(makeFile(splits + L"\\split_config.xhdpi.apk", 70 * 1024 + 3, 3) && makeFile(splits + L"\\split_config.ru.apk", 9 * 1024, 4) &&
                  files::write(splits + L"\\split_config.ru.apk.0a1b2c3d-ru-en.arsc", "cut") && files::write(splits + L"\\split_config.en.apk.part", "torn"),
              "a folder of two splits, a cut table and a torn copy made");
        int copied = -1;
        check(files::copyFilesWhole(splits, beside, L".apk", copied) && copied == 2 && files::same(splits + L"\\split_config.xhdpi.apk", beside + L"\\split_config.xhdpi.apk") &&
                  files::same(splits + L"\\split_config.ru.apk", beside + L"\\split_config.ru.apk"),
              "copyFilesWhole: the two APKs copied whole");
        check(files::list(beside, L"*").size() == 2, "copyFilesWhole: and nothing else of the folder, no .part left");
        check(files::copyFilesWhole(splits, beside, L".apk", copied) && copied == 0, "copyFilesWhole: again, those there of the same size kept");
        check(makeFile(splits + L"\\split_config.ru.apk", 9 * 1024 + 1, 5) && files::copyFilesWhole(splits, beside, L".apk", copied) && copied == 1 &&
                  files::same(splits + L"\\split_config.ru.apk", beside + L"\\split_config.ru.apk"),
              "copyFilesWhole: one of another size copied again");
        check(files::copyFilesWhole(dir + L"\\no-splits", dir + L"\\no-splits-beside", L".apk", copied) && copied == 0 && !files::exists(dir + L"\\no-splits-beside"),
              "copyFilesWhole: no folder, nothing to copy: no failure, and no folder made");
    }

    // A memory card's file system, as CopyFile2 is refused there for what it copies besides the bytes (ERROR_NOT_SUPPORTED,
    // ERROR_ENCRYPTION_FAILED): the bytes read and written, the time of writing kept. Not where reading and writing cannot help.
    {
        files::testing::refuseCopyFile2(ERROR_NOT_SUPPORTED);
        const std::wstring streamed = dir + L"\\streamed.copy";
        check(files::copy(a, streamed) && files::same(a, streamed) && files::lastWrite(a) == files::lastWrite(streamed),
              "copy: CopyFile2 refused, the bytes read and written, the time of writing kept");
        Told told;
        uint64_t mended = 99;
        const std::wstring bigStreamed = dir + L"\\big-streamed.copy";
        check(files::copyWhole(big, bigStreamed, mended, told.progress()) && mended == 0 && files::same(big, bigStreamed) &&
                  told.stages == std::vector<files::Stage>{files::Stage::copying, files::Stage::flushing, files::Stage::comparing} &&
                  told.lastDone == bigSize,
              "copyWhole: likewise, CopyFile2 past the cache and through it refused; then put on the disk and compared");
        files::testing::refuseCopyFile2(ERROR_ENCRYPTION_FAILED);
        check(files::copy(a, dir + L"\\decrypted.copy") && files::same(a, dir + L"\\decrypted.copy"), "copy: CopyFile2 refused for encryption, likewise");
        files::testing::refuseCopyFile2(ERROR_DISK_FULL);
        check(!files::copy(a, dir + L"\\full.copy") && GetLastError() == ERROR_DISK_FULL && !files::exists(dir + L"\\full.copy"),
              "copy: a full disk is not gone round, and says so");
        files::testing::refuseCopyFile2(0);
        check(count(writtenLog(), "files: CopyFile2 refused to copy") == 1, "the way round CopyFile2 is said once");
    }
    // Reads past the cache refused (a memory card's file system whose sectors are larger than a page, or that has no such
    // reads): read through the cache.
    {
        files::testing::refuseUncachedReads(ERROR_INVALID_PARAMETER);
        files::DiskFile disk(big);
        const bool wasUncached = disk.uncached();
        char head[4096];
        check(wasUncached && disk.read(0, head, sizeof(head)) && !disk.uncached(), "DiskFile: a read refused past the cache is made through it");
        uint64_t mended = 0;
        check(spoil(bigCopy, 3 * 1024 * 1024 + 5) && files::mend(big, bigCopy, mended) && mended == files::DiskFile::chunk && files::same(big, bigCopy),
              "mend: so, a byte wrong found and written again");
        files::testing::refuseUncachedReads(0);
        check(count(writtenLog(), "could not be read past Windows's cache") == 1, "the way round is said once");
    }
}

void testLog() {
    printf("log\n");
    shellLog::core(3, "host: abort() was called on thread 1 (the shell's tests say it); Windows ends the process now", nullptr);
    check(logText().find("host: abort() was called on thread 1 (the shell's tests say it)") != std::string::npos,
          "the core's word on a process about to end is in the file at once");
    shellLog::writeNow("a line the shell's tests write out at once");
    check(logText().find("shell: a line the shell's tests write out at once") != std::string::npos, "writeNow's line is in the file at once");
    shellLog::core(1, "an ordinary line of the shell's tests", nullptr);
    Sleep(600);
    check(logText().find("an ordinary line of the shell's tests") != std::string::npos, "an ordinary line is in the file at the writer's turn");

    // A write of the file that stands holds up no other thread's line: lines go into the buffer under a lock of their own,
    // and the file is written with that one let go. A fault's report wrote its trace lines one by one so, each under the
    // log's locks, while Tuya Smart's main thread waited in the core's mg_logv (0.1.0.671).
    static std::atomic<int> stage{0};
    shellLog::setWriteHook([] {
        if (stage.load() != 1) return;
        stage.store(2);
        for (int i = 0; i < 300 && stage.load() == 2; i++) Sleep(10);
    });
    stage.store(1);
    std::thread reporter([] { shellLog::core(3, "fault: a fault's report of the shell's tests, written out at once", nullptr); });
    for (int i = 0; i < 300 && stage.load() != 2; i++) Sleep(10);
    check(stage.load() == 2, "a fault's line is being written out, its write made to stand");
    const ULONGLONG began = GetTickCount64();
    shellLog::core(1, "a line said while a write of the file stands", nullptr);
    std::vector<std::string> ring;
    shellLog::take(0, ring);
    const ULONGLONG took = GetTickCount64() - began;
    check(took < 1000 && stage.load() == 2 && !ring.empty() && ring.back().find("a line said while a write of the file stands") != std::string::npos,
          format("a line said meanwhile, and the ring read, at once (%llu ms), the write still standing", (unsigned long long)took));
    stage.store(3);
    reporter.join();
    shellLog::setWriteHook(nullptr);
    check(logText().find("fault: a fault's report of the shell's tests, written out at once") != std::string::npos,
          "the fault's line is in the file as its thread goes on");
    const std::string written = writtenLog();
    const size_t fault = written.find("fault: a fault's report of the shell's tests"), meanwhile = written.find("a line said while a write of the file stands");
    check(fault != std::string::npos && meanwhile != std::string::npos && fault < meanwhile, "the line said meanwhile is in the file after it");
}

void testStartup() {
    printf("start\n");
    const char* const notShown = "the window is not shown yet: still testing the start; the UI thread: a place of the tests'";
    startup::launched([](unsigned) { return std::string("a place of the tests'"); }, {150, 300, 2500});
    startup::step("testing the start");
    check(logText().find("start: testing the start") != std::string::npos, "a step is in the file the moment it is said");
    check(startup::current() == "testing the start", "the step is the one said");
    // (Its two first marks passed, the third not: given a PC busy with other builds the time it needs.)
    for (int i = 0; i < 40 && count(logText(), notShown) < 2; i++) Sleep(50);
    check(count(logText(), notShown) == 2, format("the watch spoke at its two marks before the window was shown (%u times)", unsigned(count(logText(), notShown))));
    startup::shown();
    check(startup::isShown() && logText().find("start: the window is shown, ") != std::string::npos, "the window shown is said");
    Sleep(2700);
    check(count(logText(), notShown) == 2, "the watch says nothing once the window is shown, at its third mark either");
    check(startup::processAge() > 0, format("the process's age is known (%llu ms)", (unsigned long long)startup::processAge()));
}

namespace shared {

using sharedApks::App;
using sharedApks::Installed;
using sharedApks::Plan;
using sharedApks::Token;

constexpr uint64_t kMinute = 600000000ull, kHour = 60 * kMinute, kDay = 24 * kHour;
// A time of 2026's, as GetSystemTimeAsFileTime gives one.
constexpr uint64_t kNow = 0x01dd50e000000000ull;

const std::wstring kCandy = L"MeglerApp.com.king.candycrushsaga.2a041e0408f22f6b";
std::string full(const std::wstring& identity, const char* version) { return narrow(identity) + "_" + version + "_arm__7p434m16tbgc6"; }

/// A folder's name as keepInShared makes it: the time its copy was begun at, then a process's id.
std::wstring tokenAt(uint64_t time) {
    return widen(format("%08lx%08lx-%08lx", (unsigned long)(time >> 32), (unsigned long)(time & 0xffffffffu), 0x1a2bul));
}

/// A folder begun at `begun`, whose made.txt names `made` and was written at `madeTime`.
Token recorded(uint64_t begun, std::vector<std::string> made, uint64_t madeTime) {
    Token t;
    t.name = tokenAt(begun);
    t.recorded = true;
    t.made = std::move(made);
    t.madeTime = madeTime;
    return t;
}

/// A folder made up to 0.1.0.675, with no made.txt.
Token unrecorded(uint64_t begun) {
    Token t;
    t.name = tokenAt(begun);
    return t;
}

const sharedApks::Verdict* verdictOf(const Plan& p, const std::wstring& token) {
    for (const auto& v : p.verdicts)
        if (v.token == token) return &v;
    return nullptr;
}
bool kept(const Plan& p, const std::wstring& token) { return verdictOf(p, token) && verdictOf(p, token)->keep; }
bool removed(const Plan& p, const std::wstring& token) { return verdictOf(p, token) && !verdictOf(p, token)->keep; }
std::string why(const Plan& p, const std::wstring& token) { return verdictOf(p, token) ? verdictOf(p, token)->why : std::string("(no verdict)"); }
bool knownAs(const Plan& p, const std::wstring& token, const std::string& fullName, bool waitingDone) {
    return p.known.size() == 1 && p.known[0].token == token && p.known[0].fullName == fullName && p.known[0].waitingDone == waitingDone;
}

} // namespace shared

/*
 * Which folders of the shared folder's apks an installed package reads, and which go (shell/SharedApks.h). Up to 0.1.0.675
 * a folder installed.txt and the library did not name was removed an hour after it was begun, though a package Windows's
 * own installer installed read it: a user's Candy Crush Saga (673), installed through Open the Package after Windows refused
 * Megler's install, found no APK from 17:41 on. That case first; then each other way a package comes to be installed, and
 * what still goes.
 */
void testSharedApks(const std::wstring& root) {
    printf("the apps' APKs in the shared folder\n");
    using namespace shared;
    const std::string f676 = full(kCandy, "0.1.0.676"), f677 = full(kCandy, "0.1.0.677"), f673 = full(kCandy, "0.1.0.673");

    check(sharedApks::begunAt(tokenAt(kNow - 3 * kHour)) == kNow - 3 * kHour && sharedApks::begunAt(L"01dd50e0") == 0 &&
              sharedApks::begunAt(L"01dd50e00000000g-00001a2b") == 0 && sharedApks::begunAt(L"") == 0,
          "a folder's time from its name; none from a name that has none");

    // Open the Package: Megler made the package (the folder's made.txt names it) and Windows refused Megler's install; the
    // library's entry is still Megler's own copy, and installed.txt names nothing. The package waits in LocalState\packages.
    App candy;
    candy.identity = kCandy;
    candy.tokens = {recorded(kNow - 8 * kHour, {f676}, kNow - 8 * kHour)};
    candy.waiting = true;
    candy.waitingToken = candy.tokens[0].name;
    candy.waitingFullName = f676;
    const std::wstring opened = candy.tokens[0].name;
    Plan p = sharedApks::plan({candy}, {}, kNow);
    check(kept(p, opened) && why(p, opened).find("waits in LocalState\\packages for Windows's own installer") != std::string::npos && p.known.empty(),
          "refused, not yet opened: the folder of the package waiting for Windows's installer is kept, eight hours on: " + why(p, opened));
    // Windows's own installer installed it.
    p = sharedApks::plan({candy}, {{narrow(kCandy), f676}}, kNow);
    check(kept(p, opened) && why(p, opened) == "the installed " + f676 + " was made with it",
          "Open the Package: the folder its made.txt names for the installed package is kept, eight hours on (" + why(p, opened) + ")");
    check(knownAs(p, opened, f676, true) && p.forget.empty(),
          "Open the Package: the installed package's folder is known (installed.txt to name it, the library to read it), and the package that "
          "waited is the one installed (it goes)");
    // Once installed.txt names it and the package made has gone, as apply leaves them.
    App settled = candy;
    settled.waiting = false;
    settled.waitingToken.clear();
    settled.waitingFullName.clear();
    settled.installedToken = opened;
    settled.installedTime = kNow;
    p = sharedApks::plan({settled}, {{narrow(kCandy), f676}}, kNow + kDay);
    check(kept(p, opened) && knownAs(p, opened, f676, false), "Open the Package, a day on: still the installed package's");
    // The same without any record, as 673 left it: the installed package is kept whatever it reads (the code before removed it).
    App old;
    old.identity = kCandy;
    old.tokens = {unrecorded(kNow - 8 * kHour)};
    p = sharedApks::plan({old}, {{narrow(kCandy), f673}}, kNow);
    check(kept(p, old.tokens[0].name) && why(p, old.tokens[0].name).find("may read this one") != std::string::npos && p.known.empty(),
          "a package made up to 675, installed by another than Megler: the folder it may read is kept (" + why(p, old.tokens[0].name) + ")");
    // An install Windows finished after Megler had given up on it (no record waiting: Megler's run ended), or one from a file
    // manager: the same, by made.txt.
    App late = candy;
    late.waiting = false;
    late.waitingToken.clear();
    late.waitingFullName.clear();
    p = sharedApks::plan({late}, {{narrow(kCandy), f676}}, kNow);
    check(kept(p, opened) && knownAs(p, opened, f676, false), "installed after Megler gave up on it: known by made.txt alone");

    // Megler's own install, then a newer APK of the app installed by Megler with the same Megler: the first folder's package
    // was replaced by the second's (installed.txt written after it), so the first goes, though its made.txt names the same
    // full name.
    {
        App app;
        app.identity = kCandy;
        app.tokens = {recorded(kNow - 10 * kHour, {f676}, kNow - 10 * kHour), recorded(kNow - 2 * kHour, {f676}, kNow - 2 * kHour)};
        app.tokens[1].read = true;
        app.installedToken = app.tokens[1].name;
        app.installedTime = kNow - 2 * kHour + 5 * kMinute;
        p = sharedApks::plan({app}, {{narrow(kCandy), f676}}, kNow);
        check(removed(p, app.tokens[0].name) && why(p, app.tokens[0].name).find("before Megler installed that package from") != std::string::npos &&
                  kept(p, app.tokens[1].name) && knownAs(p, app.tokens[1].name, f676, false),
              "a newer APK installed by Megler: the older folder of the same full name goes (" + why(p, app.tokens[0].name) + ")");
        // And one made after Megler's install of the same full name, which Windows's installer may have installed since, stays.
        app.tokens.push_back(recorded(kNow - 90 * kMinute, {f676}, kNow - 90 * kMinute));
        p = sharedApks::plan({app}, {{narrow(kCandy), f676}}, kNow);
        check(kept(p, app.tokens[1].name) && kept(p, app.tokens[2].name) && p.known.empty() &&
                  why(p, app.tokens[2].name).find("which of them it reads cannot be told") != std::string::npos,
              "one made of the same full name after Megler's install: both kept, neither known for sure");
    }

    // Update All refused: the package of before is still installed and reads the same folder, which the new package waits with.
    {
        App app;
        app.identity = kCandy;
        app.tokens = {recorded(kNow - 5 * kDay, {f676, f677}, kNow - kHour)};
        app.tokens[0].read = true;
        app.installedToken = app.tokens[0].name;
        app.installedTime = kNow - 5 * kDay + kMinute;
        app.waiting = true;
        app.waitingToken = app.tokens[0].name;
        app.waitingFullName = f677;
        p = sharedApks::plan({app}, {{narrow(kCandy), f676}}, kNow);
        check(kept(p, app.tokens[0].name) && knownAs(p, app.tokens[0].name, f676, false), "Update All refused: the folder is the installed package's");
        p = sharedApks::plan({app}, {{narrow(kCandy), f677}}, kNow);
        check(kept(p, app.tokens[0].name) && knownAs(p, app.tokens[0].name, f677, true),
              "then opened in Windows's installer: still that folder, and the package that waited is the one installed");
    }

    // Google Play services' package made from Megler's newer APK (a folder of its own), refused, then installed by Windows's
    // installer: its folder is the installed package's; the one of before stays while the library reads it, and goes after.
    {
        const std::wstring gms = L"MeglerApp.com.google.android.gms.d1e2f3a4b5c6d7e8";
        const std::string oldGms = full(gms, "0.1.0.676"), newGms = full(gms, "0.1.0.677");
        App app;
        app.identity = gms;
        app.tokens = {recorded(kNow - 3 * kDay, {oldGms}, kNow - 3 * kDay), recorded(kNow - 3 * kHour, {newGms}, kNow - 3 * kHour)};
        app.tokens[0].read = true;
        app.installedToken = app.tokens[0].name;
        app.installedTime = kNow - 3 * kDay + 3 * kMinute;
        app.waiting = true;
        app.waitingToken = app.tokens[1].name;
        app.waitingFullName = newGms;
        p = sharedApks::plan({app}, {{narrow(gms), newGms}}, kNow);
        check(kept(p, app.tokens[1].name) && knownAs(p, app.tokens[1].name, newGms, true) && kept(p, app.tokens[0].name) &&
                  why(p, app.tokens[0].name) == "the library reads it",
              "Google Play services from Megler's newer APK, installed by Windows's installer: its folder known, the old one kept while the "
              "library reads it");
        app.tokens[0].read = false;
        p = sharedApks::plan({app}, {{narrow(gms), newGms}}, kNow);
        check(removed(p, app.tokens[0].name), "the old one goes once the library reads the new: " + why(p, app.tokens[0].name));
    }

    // Two folders made for the same full name, neither installed by Megler: which one the package reads cannot be told, and
    // both stay.
    {
        App app;
        app.identity = kCandy;
        app.tokens = {recorded(kNow - 6 * kHour, {f676}, kNow - 6 * kHour), recorded(kNow - 4 * kHour, {f676}, kNow - 4 * kHour)};
        p = sharedApks::plan({app}, {{narrow(kCandy), f676}}, kNow);
        check(kept(p, app.tokens[0].name) && kept(p, app.tokens[1].name) && p.known.empty(), "two folders of the same full name: both kept, neither known");
    }

    // Packages made up to 0.1.0.675 (no made.txt): installed.txt's folder and any begun after it stay, one begun before it goes;
    // with no installed.txt, all stay.
    {
        App app;
        app.identity = kCandy;
        app.tokens = {unrecorded(kNow - 3 * kDay), unrecorded(kNow - 2 * kDay), unrecorded(kNow - kDay)};
        app.installedToken = app.tokens[1].name;
        app.installedTime = kNow - 2 * kDay + 5 * kMinute;
        p = sharedApks::plan({app}, {{narrow(kCandy), f673}}, kNow);
        check(removed(p, app.tokens[0].name) && kept(p, app.tokens[1].name) && kept(p, app.tokens[2].name) && p.known.empty(),
              "made up to 675, installed by Megler: the folder of before its install goes (" + why(p, app.tokens[0].name) +
                  "), installed.txt's and the later one stay");
        app.installedToken.clear();
        app.installedTime = 0;
        p = sharedApks::plan({app}, {{narrow(kCandy), f673}}, kNow);
        check(kept(p, app.tokens[0].name) && kept(p, app.tokens[1].name) && kept(p, app.tokens[2].name),
              "made up to 675, no installed.txt: every folder stays");
        // A package Megler made since and Windows refused, waiting: kept too; and the old ones still, the installed one not
        // being known.
        app.tokens.push_back(recorded(kNow - 2 * kHour, {f677}, kNow - 2 * kHour));
        app.waiting = true;
        app.waitingToken = app.tokens[3].name;
        app.waitingFullName = f677;
        p = sharedApks::plan({app}, {{narrow(kCandy), f673}}, kNow);
        check(kept(p, app.tokens[0].name) && kept(p, app.tokens[3].name), "made up to 675, a newer package refused since: all stay");
        // Once the newer one is installed, it is known, and the old ones go.
        p = sharedApks::plan({app}, {{narrow(kCandy), f677}}, kNow);
        check(knownAs(p, app.tokens[3].name, f677, true) && removed(p, app.tokens[0].name) && removed(p, app.tokens[1].name) &&
                  removed(p, app.tokens[2].name),
              "and once it is installed, the old ones go");
        // A package made up to 675 waits (no record beside it), its app not installed: what it may read stays.
        App waiting;
        waiting.identity = kCandy;
        waiting.tokens = {unrecorded(kNow - 3 * kDay), unrecorded(kNow - kDay)};
        waiting.waiting = true;
        p = sharedApks::plan({waiting}, {}, kNow);
        check(kept(p, waiting.tokens[0].name) && kept(p, waiting.tokens[1].name), "a package made up to 675 waiting, with no record: every folder stays");
    }

    // What goes: an app not installed, its installed.txt with it; but the library's, one begun within the hour, and one whose
    // made.txt cannot be read stay. A copy that never finished goes.
    {
        App app;
        app.identity = kCandy;
        app.tokens = {recorded(kNow - 2 * kDay, {f676}, kNow - 2 * kDay), recorded(kNow - 30 * kMinute, {}, 0), unrecorded(kNow - 3 * kDay),
                      unrecorded(kNow - 5 * kHour), recorded(kNow - 4 * kDay, {f676}, kNow - 4 * kDay)};
        app.tokens[2].read = true;
        app.tokens[3].name += L".part";
        app.tokens[4].recorded = false;
        app.tokens[4].made.clear();
        app.tokens[4].unreadable = true;
        app.installedToken = app.tokens[0].name;
        app.installedTime = kNow - 2 * kDay;
        p = sharedApks::plan({app}, {}, kNow);
        check(removed(p, app.tokens[0].name) && why(p, app.tokens[0].name).find("is not installed") != std::string::npos && p.forget.size() == 1 &&
                  p.known.empty(),
              "not installed: its folder goes, and its installed.txt (" + why(p, app.tokens[0].name) + ")");
        check(kept(p, app.tokens[1].name) && why(p, app.tokens[1].name).find("within the hour") != std::string::npos, "one begun within the hour stays");
        check(kept(p, app.tokens[2].name) && why(p, app.tokens[2].name) == "the library reads it", "the library's stays");
        check(removed(p, app.tokens[3].name) && why(p, app.tokens[3].name) == "a copy that never finished", "a copy that never finished goes");
        check(kept(p, app.tokens[4].name) && why(p, app.tokens[4].name).find("could not be read") != std::string::npos,
              "one whose made.txt cannot be read stays");
        // Installed now as another package than any folder was made for (a package made by another Megler): the installed
        // one is recognised nowhere, so what it may read stays.
        p = sharedApks::plan({app}, {{narrow(kCandy), full(kCandy, "0.1.0.680")}}, kNow);
        check(kept(p, app.tokens[0].name) && p.forget.empty(), "installed as a package no folder names: installed.txt's folder stays");
    }

    // On the disk: the records make writes, then a listing read, decided and carried out (look, plan, apply).
    {
        const std::wstring disk = root + L"\\shared-apks", apks = disk + L"\\apks", packages = root + L"\\shared-apks-packages";
        files::removeTree(disk);
        files::removeTree(packages);
        files::makeDirectories(packages);
        FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        const uint64_t now = (uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
        const std::wstring other = L"MeglerApp.com.example.gone.0123456789abcdef";
        const std::wstring opened = tokenAt(now - 8 * kHour), older = tokenAt(now - 9 * kHour), open = tokenAt(now - 7 * kHour),
                           gone = tokenAt(now - 2 * kDay), left = tokenAt(now - 3 * kHour) + L".part";
        // (A folder of Candy Crush's, and one of the other app's.)
        const auto ofCandy = [&](const std::wstring& token) { return apks + L"\\" + kCandy + L"\\" + token; };
        const auto ofOther = [&](const std::wstring& token) { return apks + L"\\" + other + L"\\" + token; };
        bool madeAll = true;
        for (const std::wstring& folder : {ofCandy(opened), ofCandy(older), ofCandy(open), ofOther(gone), ofOther(left)})
            madeAll = files::makeDirectories(folder) && makeFile(folder + L"\\app.apk", 4096, 7) && madeAll;
        const std::wstring split = ofCandy(opened) + L"\\app.apk.splits\\split_config.armeabi_v7a.apk";
        madeAll = files::makeDirectories(ofCandy(opened) + L"\\app.apk.splits") && makeFile(split, 1024, 8) && madeAll;
        check(madeAll, "the folders made");
        // make's records: made.txt, with a second package made with the same folder (Update All), and the record beside the
        // package made.
        const bool recordedAll = sharedApks::recordMade(ofCandy(opened), f676) && sharedApks::recordMade(ofCandy(opened), f677) &&
                                 sharedApks::recordMade(ofCandy(opened), f676) && sharedApks::recordMade(ofCandy(older), f673) &&
                                 sharedApks::recordMade(ofCandy(open), full(kCandy, "0.1.0.670")) &&
                                 sharedApks::recordMade(ofOther(gone), full(other, "0.1.0.676"));
        std::string text;
        check(recordedAll && files::read(ofCandy(opened) + L"\\made.txt", text) && text == f676 + "\r\n" + f677 + "\r\n" &&
                  !files::exists(ofCandy(opened) + L"\\made.txt.part"),
              "recordMade: each full name once, a line each, written whole");
        const std::wstring appx = packages + L"\\" + kCandy + L".appx";
        makeFile(appx, 2048, 9);
        check(sharedApks::recordWaiting(appx, L"apks\\" + kCandy + L"\\" + opened, f677) && files::read(appx + L".txt", text) &&
                  text == "apk=apks\\" + narrow(kCandy) + "\\" + narrow(opened) + "\r\npackage=" + f677 + "\r\n",
              "recordWaiting: the folder and the full name beside the package made");
        // The library reads nothing here (its entries are Megler's own copies), and installed.txt names nothing: Windows's own
        // installer installed 677's package. One folder's APK is open in an app.
        const HANDLE held = CreateFile2((ofCandy(open) + L"\\app.apk").c_str(), GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, nullptr);
        std::vector<sharedApks::App> apps = sharedApks::look(disk, packages, {});
        const auto found = std::find_if(apps.begin(), apps.end(), [&](const App& a) { return a.identity == kCandy; });
        check(apps.size() == 2 && found != apps.end() && found->tokens.size() == 3 && found->waiting && found->waitingToken == opened &&
                  found->waitingFullName == f677 && found->installedToken.empty(),
              "look: both apps' folders, their records, and the package that waits");
        // (The open folder was made for 670's package, which is not installed: it is to go, and stays whole while its APK is open.)
        const Plan plan = sharedApks::plan(apps, {{narrow(kCandy), f677}}, now);
        check(removed(plan, open) && removed(plan, older) && kept(plan, opened), "plan: the open folder and the older one go, the installed one stays");
        sharedApks::apply(plan, disk, packages);
        if (held != INVALID_HANDLE_VALUE) CloseHandle(held);
        check(files::exists(ofCandy(opened) + L"\\app.apk") && files::exists(split), "apply: the installed package's folder is there, its splits with it");
        check(!files::exists(ofCandy(older)), "apply: a folder made for a package no longer installed is gone");
        check(held != INVALID_HANDLE_VALUE && files::exists(ofCandy(open) + L"\\app.apk") && files::exists(ofCandy(open) + L"\\made.txt"),
              "apply: a folder whose APK an app has open stays whole, made.txt with it, for the next time");
        check(!files::exists(apks + L"\\" + other), "apply: an app not installed has nothing left, its folder neither");
        check(files::read(apks + L"\\" + kCandy + L"\\installed.txt", text) && text == narrow(opened),
              "apply: installed.txt names the installed package's folder");
        check(!files::exists(appx) && !files::exists(appx + L".txt"), "apply: the package that waited, installed now, is gone with its record");
        const std::string log = writtenLog(), at = "app package: apks\\" + narrow(kCandy) + "\\";
        check(log.find(at + narrow(opened) + " kept: the installed " + f677 + " was made with it") != std::string::npos &&
                  log.find(at + narrow(older) + " removed (4 KB): the installed " + f677 + " was not made with it") != std::string::npos &&
                  log.find(at + "installed.txt names " + narrow(opened) + " now") != std::string::npos &&
                  log.find("its APK being open in an app") != std::string::npos &&
                  log.find("folders of apps' APKs that nothing reads removed") != std::string::npos,
              "the log says each folder kept or removed and why, and installed.txt written");
        // A listing again: the open folder goes now, nothing else, and what was said is not said again.
        apps = sharedApks::look(disk, packages, {});
        sharedApks::apply(sharedApks::plan(apps, {{narrow(kCandy), f677}}, now), disk, packages);
        const std::string again = writtenLog();
        check(!files::exists(ofCandy(open)) && files::exists(ofCandy(opened) + L"\\app.apk"), "a listing again: the folder let go of goes, the installed one stays");
        check(count(again, at + narrow(opened) + " kept: ") == 1 && count(again, "\\installed.txt names ") == 1, "a listing again: a decision said once a run");
        files::removeTree(disk);
        files::removeTree(packages);
    }
}

using Kind = bundledApks::Task::Kind;

std::string describe(const std::vector<bundledApks::Task>& tasks) {
    std::string text;
    for (const auto& t : tasks) {
        const char* kind = t.kind == Kind::service ? "service" : t.kind == Kind::offer ? "offer" : t.kind == Kind::again ? "again" : "recover";
        text += (text.empty() ? "" : ", ") + std::string(kind) + " " + (t.id.empty() ? narrow(t.target.substr(t.target.find_last_of(L'\\') + 1)) : t.id);
    }
    return text.empty() ? "none" : text;
}

void testBundled() {
    printf("bundled apks\n");
    const std::wstring bitgapps = gInstall + L"\\bitgapps", library = gLocal + L"\\apks";
    files::makeDirectories(bitgapps);
    files::makeDirectories(library);
    files::makeDirectories(gShared);
    const struct {
        const wchar_t* name;
        uint64_t size;
    } apks[] = {{L"GoogleServicesFramework.apk", 200 * 1024 + 3},
                {L"PrebuiltGmsCore.apk", files::unbufferedFrom + 2 * 1024 * 1024 + 4567},
                {L"Phonesky.apk", 3 * 1024 * 1024 + 89},
                {L"MicroGGmsCore.apk", files::unbufferedFrom + 123}};
    bool made = true;
    uint32_t seed = 10;
    for (const auto& apk : apks) made = makeFile(bitgapps + L"\\" + apk.name, apk.size, seed++) && made;
    check(made, "the package's four Google APKs made");
    const auto never = [](const std::string&) { return false; };

    // A first start: everything to copy, Google Services Framework first and microG's last.
    std::vector<bundledApks::Task> tasks = bundledApks::plan(library, gShared, never);
    check(describe(tasks) == "service GoogleServicesFramework.apk, offer bitgapps-PrebuiltGmsCore.apk, offer bitgapps-Phonesky.apk, service GmsCore.apk",
          "plan at a first start: " + describe(tasks));
    check(!files::exists(library + L"\\bitgapps.added"), "plan at a first start: the offers' stamp is not written before they are made");

    // Made on their own thread, each said before it begins and after it ends.
    std::vector<std::pair<std::string, bool>> done;
    std::mutex doneMutex;
    bundledApks::start(tasks, [&](const bundledApks::Task& task, bool copied) {
        std::lock_guard<std::mutex> lock(doneMutex);
        done.emplace_back(task.what, copied);
    });
    check(bundledApks::copying(), "start: the copies are being made when it returns");
    bool sawProgress = false;
    for (int i = 0; i < 1200 && bundledApks::copying(); i++) {
        sawProgress = sawProgress || bundledApks::progress().active;
        Sleep(50);
    }
    check(!bundledApks::copying(), "start: the copies are made within a minute");
    {
        std::lock_guard<std::mutex> lock(doneMutex);
        bool all = done.size() == 4;
        for (const auto& d : done) all = all && d.second;
        check(all && done.front().first == "Google Services Framework" && done.back().first == "microG's Google Play services",
              format("start: each copy told, in order, made (%u told)", unsigned(done.size())));
    }
    bool alike = true;
    for (const auto& task : tasks) alike = alike && files::same(task.source, task.target) && !files::exists(task.target + L".part");
    check(alike, "start: each copy is its source byte for byte, and no .part is left");
    check(!bundledApks::progress().active, "start: no copy is in progress once they are made");
    const std::string log = writtenLog();
    const size_t before = log.find("bundled apks: copying Google Play services, package\\bitgapps\\PrebuiltGmsCore.apk"),
                 after = log.find("bundled apks: Google Play services copied to LocalState\\apks\\bitgapps-PrebuiltGmsCore.apk in ");
    check(before != std::string::npos && after != std::string::npos && before < after,
          "the log says a copy before it begins and after it ends, with its times");
    check(log.find("bundled apks: 4 of 4 copies made in ") != std::string::npos, "the log says all four were made");
    // Then the once-a-build check, which leaves out the copies just made.
    bool checked = false;
    for (int i = 0; i < 600 && !checked; i++) {
        std::string version;
        checked = files::read(gLocal + L"\\bundled-apks-checked.txt", version) && version == "0.1.0.0";
        if (!checked) Sleep(50);
    }
    check(checked, "the once-a-build check ran after the copies, and wrote its stamp");
    check(writtenLog().find("(4 made at this start, and compared then, left out)") != std::string::npos, "the check left out the four copies just made");

    // All there, the stamp not: nothing to copy, and the stamp written.
    tasks = bundledApks::plan(library, gShared, never);
    check(tasks.empty() && files::exists(library + L"\\bitgapps.added"), "plan with every copy there: " + describe(tasks) + ", and the offers' stamp written");
    tasks = bundledApks::plan(library, gShared, never);
    check(tasks.empty(), "plan again: " + describe(tasks));

    // A library's copy that is not the package's (its end differs), and microG's of another size.
    spoil(library + L"\\bitgapps-Phonesky.apk", files::size(library + L"\\bitgapps-Phonesky.apk") - 10);
    files::append(gShared + L"\\services\\microg\\GmsCore.apk", "x");
    tasks = bundledApks::plan(library, gShared, never);
    check(describe(tasks) == "again bitgapps-Phonesky.apk, service GmsCore.apk", "plan with a copy not the package's and microG's of another size: " + describe(tasks));

    // An app installed from the library's copy whose package is gone, and one whose package is there.
    files::remove(library + L"\\bitgapps-PrebuiltGmsCore.apk");
    files::write(library + L"\\bitgapps-PrebuiltGmsCore.apk.installed", "MeglerApp.com.google.android.gms_1.0.0.0_arm__x\r\n");
    tasks = bundledApks::plan(library, gShared, [](const std::string& marker) { return marker.find("MeglerApp.com.google.android.gms") == 0; });
    check(describe(tasks) == "again bitgapps-Phonesky.apk, recover bitgapps-PrebuiltGmsCore.apk, service GmsCore.apk",
          "plan with an installed app's package gone: " + describe(tasks));
    tasks = bundledApks::plan(library, gShared, never);
    check(describe(tasks) == "again bitgapps-Phonesky.apk, service GmsCore.apk", "plan with that package there: " + describe(tasks));

    // No shared folder (Windows gives a Megler on a memory card none): the library's offers alone, no service copied anywhere.
    {
        const std::wstring lone = gLocal + L"\\apks-no-shared";
        files::makeDirectories(lone);
        tasks = bundledApks::plan(lone, std::wstring(), never);
        check(describe(tasks) == "offer bitgapps-PrebuiltGmsCore.apk, offer bitgapps-Phonesky.apk", "plan with no shared folder: " + describe(tasks));
    }

    // A copy of what is not there: refused, said, and nothing left.
    check(!bundledApks::copy(bitgapps + L"\\None.apk", library + L"\\bitgapps-None.apk", "an APK the tests have not") &&
              !files::exists(library + L"\\bitgapps-None.apk") && !files::exists(library + L"\\bitgapps-None.apk.part"),
          "copy: an APK that is not there is not copied, and nothing is left");
    check(writtenLog().find("bundled apks: an APK the tests have not could not be copied to") != std::string::npos, "copy: the log says why not");
}

/// The versions of an app's own packages (shell/PackageVersions.h): what made one, the next one a build makes, Windows' order.
void testPackageVersions() {
    printf("package versions\n");
    namespace pv = packageVersions;
    check(pv::madeBy("0.1.0.681") == "0.1.0.681", "a package made before 682 was made by its own version");
    check(pv::madeBy("0.1.682.0") == "0.1.0.682" && pv::madeBy("0.1.682.7") == "0.1.0.682", "0.1.682.n was made by 0.1.0.682");
    check(pv::next("0.1.0.682", "") == "0.1.682.0", "a first package of an app: 0.1.682.0");
    check(pv::next("0.1.0.682", "0.1.0.681") == "0.1.682.0", "over a package 681 made: 0.1.682.0");
    check(pv::next("0.1.0.682", "0.1.682.0") == "0.1.682.1", "made again by the same build: 0.1.682.1 (Aurora Store's update, 0x80073CFB before)");
    check(pv::next("0.1.0.682", "0.1.682.4") == "0.1.682.5", "made again once more: 0.1.682.5");
    check(pv::next("0.1.0.683", "0.1.682.4") == "0.1.683.0", "the next build's first: 0.1.683.0");
    check(pv::next("1.2.3.4", "1.2.4.0") == "1.2.3.4", "a Megler whose third place is taken makes its own version");
    check(pv::older("0.1.0.681", "0.1.682.0") && pv::older("0.1.682.9", "0.1.683.0") && pv::older("0.1.682.0", "0.1.682.1"),
          "each build's packages are newer than the last build's, and a package made again newer than the one before");
    check(!pv::older("0.1.682.1", "0.1.682.1") && pv::older("0.1.0.682", "0.1.682.0"),
          "Windows' order: the same is not older; Megler 0.1.0.682's own version is older than its apps' packages");
}

/// Megler's own update as its screens tell of it (shell/OwnUpdate.h): the download's speed, the time it has left, its line;
/// and the file fetched with the browser: its name, its end, its folder, the text.
void testOwnUpdate() {
    printf("Megler's own update\n");
    namespace ou = ownUpdate;
    const auto about = [](double value, double wanted) { return value > wanted * 0.97 && value < wanted * 1.03; };
    {
        ou::Speed speed;
        check(speed.at(0) < 0, "a download nothing was measured of: its speed is not known");
        speed.add(1000, 0);
        check(speed.at(1000) < 0 && speed.at(5999) < 0, "one moment measured: not known yet");
        check(speed.at(6000) == 0, "... and nothing coming once five seconds passed with no more");
        speed.add(1500, 500000);
        check(speed.at(1500) < 0, "half a second measured: not known yet");
        speed.add(2000, 1000000);
        check(about(speed.at(2000), 1000000), "a second measured, 1,000,000 bytes in it: 1,000,000 bytes a second");
        check(about(speed.at(6999), 1000000) && speed.at(7000) == 0, "it stands for five seconds after the last bytes, then nothing is coming");
        // A pause is not how fast it comes now: measured anew after it.
        speed.add(8000, 1100000);
        check(speed.at(8000) < 0, "the first bytes after a pause of six seconds: not known yet, not the pause's mean");
        speed.add(9000, 2100000);
        check(about(speed.at(9000), 1000000), "... and a second later the speed since the pause");
        speed.reset();
        check(speed.at(9000) < 0, "reset: not known");
    }
    {
        // Five seconds at 1,000,000 bytes a second, then five at 100,000: the mean is of the last five.
        ou::Speed speed;
        uint64_t bytes = 0;
        for (uint64_t ms = 0; ms <= 5000; ms += 100, bytes += 100000) speed.add(ms, bytes);
        bytes -= 100000;
        check(about(speed.at(5000), 1000000), "five seconds at 1,000,000 bytes a second");
        for (uint64_t ms = 5100; ms <= 10000; ms += 100) speed.add(ms, bytes += 10000);
        check(about(speed.at(10000), 100000), "then five at 100,000: the last five seconds' mean, 100,000");
        check(about(speed.at(10400), 100000), "... said so between the chunks too");
    }
    {
        // A fast download's chunks, hundreds to the second: the same speed, whatever is kept of them.
        ou::Speed speed;
        uint64_t bytes = 0;
        for (uint64_t ms = 0; ms <= 20000; ms += 3, bytes += 6000) speed.add(ms, bytes);
        check(about(speed.at(20001), 2000000), "a chunk every 3 ms for twenty seconds, 2,000,000 bytes a second");
        // A clock that went back (it does not: GetTickCount64) is the last moment again.
        speed.add(100, bytes + 1);
        check(speed.at(20001) > 0, "a moment before the last one is taken for the last one");
    }
    check(ou::timeLeft(0) == "less than a minute" && ou::timeLeft(59.9) == "less than a minute", "0 and 59.9 seconds: less than a minute");
    check(ou::timeLeft(60) == "about a minute" && ou::timeLeft(89) == "about a minute", "60 and 89 seconds: about a minute");
    check(ou::timeLeft(90) == "about 2 minutes" && ou::timeLeft(3540) == "about 59 minutes", "90 seconds: about 2 minutes; 59 minutes");
    check(ou::timeLeft(3599) == "about an hour" && ou::timeLeft(3660) == "about an hour 1 minute", "3599 seconds: about an hour; 61 minutes");
    check(ou::timeLeft(7500) == "about 2 hours 5 minutes", "125 minutes: about 2 hours 5 minutes");
    i18n::setLanguage("ru");
    check(ou::timeLeft(90) == "\xD0\xBE\xD0\xBA\xD0\xBE\xD0\xBB\xD0\xBE 2 \xD0\xBC\xD0\xB8\xD0\xBD\xD1\x83\xD1\x82" &&
              ou::timeLeft(21 * 60) == "\xD0\xBE\xD0\xBA\xD0\xBE\xD0\xBB\xD0\xBE 21 \xD0\xBC\xD0\xB8\xD0\xBD\xD1\x83\xD1\x82\xD1\x8B",
          "in Russian, the plural's forms: " + ou::timeLeft(90) + ", " + ou::timeLeft(21 * 60));
    i18n::setLanguage("en");
    check(ou::timeLeft(86399) == "about 24 hours" && ou::timeLeft(86400) == "more than a day", "a day: more than a day");
    const uint64_t got = 12897485, total = uint64_t(371) << 20; // 12.3 MB of 371 MB
    const double fast = 1.25 * 1048576;
    check(ou::progressLine(got, total, fast) == "12.3 MB of 371 MB (3%), 1.25 MB/s, about 5 minutes left",
          "the line: " + ou::progressLine(got, total, fast));
    check(ou::progressLine(got, total, -1) == "12.3 MB of 371 MB (3%)", "... with the speed not known yet: " + ou::progressLine(got, total, -1));
    check(ou::progressLine(got, total, 0) == "12.3 MB of 371 MB (3%), nothing coming now" &&
              ou::progressLine(got, total, 0.4) == "12.3 MB of 371 MB (3%), nothing coming now",
          "... with nothing coming: " + ou::progressLine(got, total, 0));
    check(ou::progressLine(total, total, fast) == "371 MB of 371 MB (100%), 1.25 MB/s", "... all of it here: " + ou::progressLine(total, total, fast));
    check(ou::progressLine(uint64_t(2) << 20, 0, 524288) == "2.00 MB, 512 KB/s",
          "... of a size not known: " + ou::progressLine(uint64_t(2) << 20, 0, 524288));
    check(ou::progressLine(0, 0, -1) == "0 bytes", "... of nothing yet: " + ou::progressLine(0, 0, -1));

    // The names in Pictures\Megler that are Megler's packages for one Windows and processor.
    check(ou::versionInName("Megler_0.1.0.700_ARM.appx", "ARM") == "0.1.0.700" && ou::versionInName("Megler_0.1.0.700_ARM.msix", "ARM") == "0.1.0.700",
          "Megler_0.1.0.700_ARM.appx (and .msix) is the phone's 0.1.0.700");
    check(ou::versionInName("Megler_0.1.0.700_ARM (1).appx", "ARM") == "0.1.0.700" && ou::versionInName("Megler_0.1.0.700_ARM(12).appx", "ARM") == "0.1.0.700",
          "... and so is a browser's second download of it, \"Megler_0.1.0.700_ARM (1).appx\"");
    check(ou::versionInName("Megler_0.1.0.700_RT_ARM.appx", "ARM").empty() && ou::versionInName("Megler_0.1.0.700_ARM64.appx", "ARM").empty() &&
              ou::versionInName("Megler_0.1.0.700_Xbox_x64.appx", "x64").empty(),
          "RT_ARM's and ARM64's are not the phone's, nor an Xbox's a computer's");
    check(ou::versionInName("Megler_0.1.0.700_RT_ARM.appx", "RT_ARM") == "0.1.0.700" && ou::versionInName("Megler_0.1.0.700_Xbox_x64.appx", "Xbox_x64") == "0.1.0.700" &&
              ou::versionInName("Megler_12.3.45.6789_x64.appx", "x64") == "12.3.45.6789",
          "each Windows and processor takes its own");
    check(ou::versionInName("Megler_0.1.0.700_Xbox-Edge_x64.appx", "Xbox_x64").empty() && ou::versionInName("Megler_0.1.0.700_Xbox-Edge_x64.appx", "x64").empty() &&
              ou::versionInName("Megler_0.1.0.700_Xbox_x64.appx", "Xbox-Edge_x64").empty() &&
              ou::versionInName("Megler_0.1.0.700_Xbox-Edge_x64.appx", "Xbox-Edge_x64") == "0.1.0.700",
          "a build with Edge's identity takes its own Xbox-Edge_x64 alone, and no other Megler takes it");
    // Which a Megler takes (docs/RELEASES.md): an Xbox the Xbox's, whichever x64 Megler it runs, and never a computer's.
    check(ou::packageSuffix("Windows.Xbox", "x64", false, false) == "Xbox_x64" && ou::packageSuffix("Windows.Desktop", "x64", false, false) == "x64" &&
              ou::packageSuffix("Windows.Xbox", "x64", false, true) == "Xbox-Edge_x64" && ou::packageSuffix("Windows.Xbox", "x86", false, false).empty(),
          "an Xbox takes Xbox_x64 (Xbox-Edge_x64 with Edge's identity), a computer x64, an Xbox nothing for another processor");
    check(ou::packageSuffix("Windows.Mobile", "arm", false, false) == "ARM" && ou::packageSuffix("Windows.Desktop", "arm", false, false) == "RT_ARM" &&
              ou::packageSuffix("Windows.Desktop", "arm", true, false) == "ARM64" && ou::packageSuffix("Windows.Mobile", "arm64", false, false) == "ARM64" &&
              ou::packageSuffix("Windows.Desktop", "x86", false, false) == "x86" && ou::packageSuffix("Windows.Team", "arm", false, false).empty() &&
              ou::packageSuffix("Windows.Desktop", "", false, false).empty(),
          "the phone ARM, RT's tablets RT_ARM, ARM on an ARM64 computer and the 950 XL ARM64, x86 x86; nothing for what is not known");
    check(ou::versionInName("Megler_0.1.0.700_ARM.appx.part", "ARM").empty() && ou::versionInName("Megler_0.1.0.700_ARM.appx.crdownload", "ARM").empty() &&
              ou::versionInName("Megler_0.1.0.700_ARM.zip", "ARM").empty() && ou::versionInName("Megler_0.1.0.700_ARM", "ARM").empty(),
          "a download that is not over, a .zip, a name without its ending: not packages");
    check(ou::versionInName("Megler_0.1.700_ARM.appx", "ARM").empty() && ou::versionInName("Megler_0.1.0.x_ARM.appx", "ARM").empty() &&
              ou::versionInName("Megler_0.1.0.700.1_ARM.appx", "ARM").empty() && ou::versionInName("Megler_0.1.0._ARM.appx", "ARM").empty() &&
              ou::versionInName("Megler_0.1.0.7000000000_ARM.appx", "ARM").empty(),
          "a version that is not four numbers: not a package");
    check(ou::versionInName("megler_0.1.0.700_ARM.appx", "ARM").empty() && ou::versionInName("Megler_0.1.0.700_ARM.appx", "").empty() &&
              ou::versionInName("", "ARM").empty() && ou::versionInName("Megler_0.1.0.700", "ARM").empty() && ou::versionInName("Megler.cer", "ARM").empty() &&
              ou::versionInName("Megler_0.1.0.700_ARM (1.appx", "ARM").empty() && ou::versionInName("Megler_0.1.0.700_ARM ().appx", "ARM").empty() &&
              ou::versionInName("Megler_0.1.0.700_ARM (1) (2).appx", "ARM").empty(),
          "another name, no suffix, a mark that is not a browser's: not packages");
    {
        // A whole package ends with the archive's end record; a copy whose size was set first ends with zeros meanwhile.
        std::vector<unsigned char> tail(100, 0);
        check(!ou::endsAsZip(tail.data(), tail.size()) && !ou::endsAsZip(tail.data(), 0) && !ou::endsAsZip(nullptr, 100) && !ou::endsAsZip(tail.data(), 21),
              "zeros, nothing, less than the record: not a package's end");
        const unsigned char record[22] = {'P', 'K', 5, 6};
        memcpy(tail.data() + 78, record, 22);
        check(ou::endsAsZip(tail.data(), tail.size()) && ou::endsAsZip(tail.data() + 78, 22), "the archive's end record at the file's end: a whole package's");
        check(!ou::endsAsZip(tail.data(), tail.size() - 1), "... cut short by a byte: not one");
        memset(tail.data(), 0, tail.size());
        memcpy(tail.data() + 73, record, 22);
        tail[73 + 20] = 5;
        check(ou::endsAsZip(tail.data(), tail.size()), "... with the archive's comment of 5 bytes after it: a whole package's");
        tail[73 + 20] = 4;
        check(!ou::endsAsZip(tail.data(), tail.size()), "... with a comment that does not reach the end: not one");
    }
    check(ou::folderPlace("C:\\Data\\Users\\Public\\Pictures\\Megler", true) == "This device › Pictures › Megler" && ou::folderPlace("", true) == "This device › Pictures › Megler",
          "the phone's own Pictures\\Megler: " + ou::folderPlace("C:\\Data\\Users\\Public\\Pictures\\Megler", true));
    check(ou::folderPlace("D:\\Pictures\\Megler", true) == "SD card › Pictures › Megler", "the memory card's: " + ou::folderPlace("D:\\Pictures\\Megler", true));
    check(ou::folderPlace("C:\\Users\\me\\Pictures\\Megler", false) == "C:\\Users\\me\\Pictures\\Megler" && ou::folderPlace("", false) == "the folder Megler in Pictures",
          "a computer's: its path");
    {
        const std::string url = "https://github.com/Computershik73/megler-w10m/releases/download/v0.1.0.700/Megler_0.1.0.700_ARM.appx";
        const std::string phone = ou::browserText("Megler_0.1.0.700_ARM.appx", url, uint64_t(371) << 20, "SD card › Pictures › Megler", true);
        const std::string computer = ou::browserText("Megler_0.1.0.700_x64.appx", url, 0, "C:\\Users\\me\\Pictures\\Megler", false);
        check(phone.rfind("Megler_0.1.0.700_ARM.appx (371 MB) by its direct link:\n" + url + "\n\n1. ", 0) == 0, "the browser's way: the file, its size, its link on a line of its own");
        check(phone.find("move the file from Downloads to SD card › Pictures › Megler: hold it, then Move to.\n3. ") != std::string::npos &&
                  phone.find("over USB") != std::string::npos,
              "... on a phone: File Explorer's Move to, and the way from a computer");
        check(computer.rfind("Megler_0.1.0.700_x64.appx by its direct link:\n", 0) == 0 &&
                  computer.find("2. Move the file from Downloads to C:\\Users\\me\\Pictures\\Megler, or save it there at once.\n3. ") != std::string::npos &&
                  computer.find("over USB") == std::string::npos && computer.find("phone") == std::string::npos,
              "... on a computer: the folder's path, and nothing of a phone");
    }
    // Not installed with the battery low and the phone not charging: a phone that ran flat around Megler's update was left with
    // no Megler that started, and none that could be installed again (issue #29).
    check(ou::waitsForPower(19, true) && ou::waitsForPower(0, true), "under 20% and discharging: the update waits for power");
    check(!ou::waitsForPower(20, true) && !ou::waitsForPower(100, true), "... from 20% up: it goes");
    check(!ou::waitsForPower(5, false), "... plugged in (charging, or idle on its charger): it goes");
    check(!ou::waitsForPower(-1, true), "... where Windows says no percent: it goes, as it always did");
    {
        const std::string text = ou::powerWaitText("0.1.0.760", 14);
        check(text.rfind("Megler 0.1.0.760 is not installed while the battery is at 14% and the phone is not charging", 0) == 0 &&
                  text.find("charge it past 20%") != std::string::npos && text.find("open Megler again") != std::string::npos,
              "what is said: " + text);
    }
}

/// A small HTTP server on 127.0.0.1 for the ranged downloads (shell/HttpRange.h): one file, Range answered with 206 and a
/// Content-Range as GitHub's CDN does (one range), and the faults a link has -- an answer cut off after so many bytes, a
/// server that sends the whole file whatever Range says, a missing file (404). It counts the requests and keeps their Range.
class RangeServer {
public:
    explicit RangeServer(std::string data) : data_(std::move(data)) {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in at = {};
        at.sin_family = AF_INET;
        at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        at.sin_port = 0;
        int length = sizeof at;
        if (listener_ == INVALID_SOCKET || bind(listener_, reinterpret_cast<sockaddr*>(&at), sizeof at) != 0 || listen(listener_, 8) != 0 ||
            getsockname(listener_, reinterpret_cast<sockaddr*>(&at), &length) != 0)
            return;
        port_ = ntohs(at.sin_port);
        thread_ = std::thread([this] { serve(); });
    }
    ~RangeServer() {
        closesocket(listener_);
        if (thread_.joinable()) thread_.join();
        WSACleanup();
    }
    std::string url(const char* path = "/Megler_0.1.0.999_x64.appx") const { return "http://127.0.0.1:" + std::to_string(port_) + path; }
    bool up() const { return port_ != 0; }
    /// The next answer cut off after `bytes` bytes of its body (once).
    void cutNextAfter(size_t bytes) { cut_ = int64_t(bytes); }
    /// Whether Range is not looked at (the whole file, 200, every time).
    void ignoreRange(bool on) { ignore_ = on; }
    int requests() const { return requests_; }
    std::string lastRange() {
        std::lock_guard<std::mutex> lock(mutex_);
        return lastRange_;
    }
    void resetCounts() {
        requests_ = 0;
        std::lock_guard<std::mutex> lock(mutex_);
        lastRange_.clear();
    }

private:
    void serve() {
        for (;;) {
            SOCKET s = accept(listener_, nullptr, nullptr);
            if (s == INVALID_SOCKET) return;
            answer(s);
            shutdown(s, SD_SEND);
            closesocket(s);
        }
    }
    void answer(SOCKET s) {
        std::string head;
        char c[4096];
        while (head.find("\r\n\r\n") == std::string::npos) {
            const int n = recv(s, c, sizeof c, 0);
            if (n <= 0) return;
            head.append(c, size_t(n));
        }
        requests_++;
        const size_t space = head.find(' '), space2 = head.find(' ', space + 1);
        const std::string path = head.substr(space + 1, space2 - space - 1);
        std::string range;
        {
            std::string lower = head;
            for (auto& ch : lower) ch = char(tolower((unsigned char)ch));
            const size_t r = lower.find("\r\nrange:");
            if (r != std::string::npos) {
                size_t v = r + 8;
                while (v < head.size() && head[v] == ' ') v++;
                range = head.substr(v, head.find("\r\n", v) - v);
            }
            std::lock_guard<std::mutex> lock(mutex_);
            lastRange_ = range;
        }
        auto send_all = [&](const char* p, size_t n) {
            while (n) {
                const int sent = send(s, p, int(n < 65536 ? n : 65536), 0);
                if (sent <= 0) return false;
                p += sent;
                n -= size_t(sent);
            }
            return true;
        };
        if (path != url().substr(url().find('/', 7))) {
            const char* missing = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            send_all(missing, strlen(missing));
            return;
        }
        size_t from = 0, last = data_.size() - 1;
        bool partial = false;
        if (!range.empty() && !ignore_ && range.compare(0, 6, "bytes=") == 0) {
            from = size_t(_strtoui64(range.c_str() + 6, nullptr, 10));
            const size_t dash = range.find('-');
            if (dash != std::string::npos && dash + 1 < range.size()) last = size_t(_strtoui64(range.c_str() + dash + 1, nullptr, 10));
            if (last >= data_.size()) last = data_.size() - 1;
            if (from >= data_.size()) {
                const std::string no = "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */" + std::to_string(data_.size()) +
                                       "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                send_all(no.data(), no.size());
                return;
            }
            partial = true;
        }
        const size_t n = last - from + 1;
        std::string h = partial ? "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + std::to_string(from) + "-" + std::to_string(last) + "/" +
                                      std::to_string(data_.size()) + "\r\n"
                                : std::string("HTTP/1.1 200 OK\r\n");
        h += "Accept-Ranges: bytes\r\nContent-Type: application/octet-stream\r\nContent-Length: " + std::to_string(n) + "\r\nConnection: close\r\n\r\n";
        if (!send_all(h.data(), h.size())) return;
        const int64_t cut = cut_.exchange(-1);
        const size_t body = cut >= 0 && size_t(cut) < n ? size_t(cut) : n;
        // (Cut off: the connection closed with the body short of its Content-Length, as a link that breaks leaves it. The
        // body then goes in pieces with a pause between, as over a real link.)
        if (body < n) {
            for (size_t at = 0; at < body; at += 65536) {
                if (!send_all(data_.data() + from + at, body - at < 65536 ? body - at : 65536)) return;
                Sleep(15);
            }
            Sleep(200);
        } else {
            send_all(data_.data() + from, body);
        }
    }

    std::string data_;
    SOCKET listener_ = INVALID_SOCKET;
    uint16_t port_ = 0;
    std::thread thread_;
    std::atomic<int64_t> cut_{-1};
    std::atomic<bool> ignore_{false};
    std::atomic<int> requests_{0};
    std::mutex mutex_;
    std::string lastRange_;
};

/// Megler's own update going on from where its download stopped (shell/HttpRange.h, issue #105): Content-Range read, the
/// Range asked, and downloads from the server above -- one cut off and asked again from there, one going on from a .part
/// left by an earlier start, a server that ignores Range, a .part longer than the file, a stop, a missing file.
void testHttpRange(const std::wstring& root) {
    printf("Megler's own update: ranged, resumed downloads (shell/HttpRange.h)\n");
    namespace hr = httpRange;
    {
        auto r = hr::parseContentRange("bytes 100-199/1000");
        check(r && r->first == 100 && r->last == 199 && r->total == 1000, "Content-Range \"bytes 100-199/1000\" read");
        r = hr::parseContentRange("bytes 0-467495511/467495512");
        check(r && r->last == 467495511 && r->total == 467495512, "... a package's whole size");
        r = hr::parseContentRange("bytes 5-9/*");
        check(r && r->first == 5 && r->last == 9 && r->total == 0, "... a size not said (\"/*\"): 0");
        check(!hr::parseContentRange("bytes */1000"), "... a 416's \"bytes */1000\": not a range");
        check(!hr::parseContentRange("bytes 9-5/100") && !hr::parseContentRange("bytes 0-100/100") && !hr::parseContentRange("items 0-5/9") &&
                  !hr::parseContentRange("bytes 0-5/9x") && !hr::parseContentRange("bytes 99999999999999999999-1/2"),
              "... a last byte before the first, one past the size, another unit, more after it, a number too long: none");
        check(hr::rangeValue(0, hr::toEnd).empty() && hr::rangeValue(1024, hr::toEnd) == "bytes=1024-" && hr::rangeValue(0, 1023) == "bytes=0-1023",
              "the Range asked: none for the whole file, \"bytes=1024-\", \"bytes=0-1023\"");
        check(hr::resumeFrom(500, 1000) == 500 && hr::resumeFrom(1000, 1000) == 1000 && hr::resumeFrom(1500, 1000) == 0 && hr::resumeFrom(7, 0) == 7,
              "a .part goes on from its end; one longer than the file starts over");
        check(hr::retryDelayMs(1) == 2000 && hr::retryDelayMs(4) == 16000 && hr::retryDelayMs(5) == 30000 && hr::retryDelayMs(9) == 30000,
              "attempts after a break wait 2, 4, 8, 16, then 30 seconds");
    }
    // A file of 3 MB of bytes that differ from place to place, so that a piece in the wrong place is seen.
    std::string data(3u << 20, '\0');
    uint32_t x = 2463534242u;
    for (auto& ch : data) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        ch = char(x);
    }
    RangeServer server(data);
    check(server.up(), "a server of the tests' own on 127.0.0.1");
    if (!server.up()) return;
    const std::wstring dir = root + L"\\range", file = dir + L"\\Megler_0.1.0.999_x64.appx.part", whole = dir + L"\\whole.bin";
    files::makeDirectories(dir);
    files::write(whole, data);
    const std::string sum = hr::sha256OfFile(whole);
    check(sum.size() == 64, "the file's SHA-256");
    hr::Client client{"Megler-tests", nullptr};
    auto holds = [&](const std::wstring& path) {
        std::string got;
        return files::read(path, got) && got == data;
    };
    {
        std::string piece;
        uint64_t total = 0;
        int status = 0;
        std::string error;
        const hr::Got got = hr::get(client, server.url(), 1000, 1999,
                                    [&](const uint8_t* p, uint32_t n) {
                                        piece.append(reinterpret_cast<const char*>(p), n);
                                        return true;
                                    },
                                    total, status, error);
        check(got == hr::Got::ok && status == 206 && total == data.size() && piece == data.substr(1000, 1000) && server.lastRange() == "bytes=1000-1999",
              "one range: bytes 1000-1999 asked, a 206 of those 1000 bytes and the file's size");
    }
    {
        // A connection that breaks off after a megabyte: asked again from there, in the same download.
        files::remove(file);
        server.resetCounts();
        server.cutNextAfter(1u << 20);
        uint64_t seen = 0;
        const hr::Download d = hr::download(client, server.url(), file, data.size(), 5, [&](uint64_t got) { seen = got; });
        check(d.outcome == hr::Got::ok && d.got == data.size() && d.sha256 == sum && holds(file),
              "a download cut off after 1 MB goes on and ends whole, of the right SHA-256");
        // (The second asks from what the client had read of the first when it broke off: the 1 MB sent, or less where the
        // last of it came with the break.)
        const std::string second = server.lastRange();
        const uint64_t at = second.compare(0, 6, "bytes=") == 0 ? _strtoui64(second.c_str() + 6, nullptr, 10) : 0;
        check(d.requests == 2 && server.requests() == 2 && at > 0 && at <= (1u << 20) && second == hr::rangeValue(at, hr::toEnd) && d.resumedAt == 0 &&
                  seen == data.size(),
              "... in two requests, the second for the rest from what had come (\"" + second + "\"); progress told up to the end" +
                  format(" (%d requests, the server %d, seen %llu)", d.requests, server.requests(), (unsigned long long)seen));
    }
    {
        // A .part an earlier start left (the first 1,234,567 bytes): only the rest is fetched.
        files::write(file, std::string_view(data.data(), 1234567));
        server.resetCounts();
        const hr::Download d = hr::download(client, server.url(), file, data.size(), 5, nullptr);
        check(d.outcome == hr::Got::ok && d.resumedAt == 1234567 && d.requests == 1 && server.lastRange() == "bytes=1234567-" && d.sha256 == sum && holds(file),
              "a .part left by an earlier start: the rest asked for with \"bytes=1234567-\", the whole file's SHA-256 counted");
    }
    {
        // A whole .part: nothing to ask, the SHA-256 of what is there.
        server.resetCounts();
        const hr::Download d = hr::download(client, server.url(), file, data.size(), 5, nullptr);
        check(d.outcome == hr::Got::ok && d.requests == 0 && server.requests() == 0 && d.sha256 == sum, "a .part that is whole already: no request");
    }
    {
        // A server that sends the whole file whatever Range says: started over, once.
        files::write(file, std::string_view(data.data(), 777777));
        server.resetCounts();
        server.ignoreRange(true);
        const hr::Download d = hr::download(client, server.url(), file, data.size(), 5, nullptr);
        server.ignoreRange(false);
        check(d.outcome == hr::Got::ok && d.resumedAt == 0 && d.requests == 2 && d.sha256 == sum && holds(file),
              "a server that answers a Range with the whole file (200): the file fetched again from its start");
    }
    {
        // A .part longer than the file: started over.
        std::string longer = data + "trailing";
        files::write(file, longer);
        server.resetCounts();
        const hr::Download d = hr::download(client, server.url(), file, data.size(), 5, nullptr);
        check(d.outcome == hr::Got::ok && d.resumedAt == 0 && server.lastRange().empty() && holds(file),
              "a .part longer than the file: fetched from its start, the rest of the .part cut away");
    }
    {
        // Stop said after half a megabyte: stopped, what came kept for the next time.
        files::remove(file);
        std::atomic<bool> stop{false};
        hr::Client stopping{"Megler-tests", [&] { return stop.load(); }};
        const hr::Download d = hr::download(stopping, server.url(), file, data.size(), 5, [&](uint64_t got) {
            if (got >= (512u << 10)) stop = true;
        });
        check(d.outcome == hr::Got::stopped && d.error.empty() && d.got >= (512u << 10) && files::size(file) == d.got,
              "Stop: the download stopped, with no error, what had come kept in the .part");
        const hr::Download again = hr::download(client, server.url(), file, data.size(), 5, nullptr);
        check(again.outcome == hr::Got::ok && again.resumedAt == d.got && again.sha256 == sum && holds(file), "... and the next one goes on from there");
    }
    {
        // A file that is not there: failed at once, not asked again.
        server.resetCounts();
        const std::wstring missing = dir + L"\\missing.part";
        const hr::Download d = hr::download(client, server.url("/gone.appx"), missing, 100, 5, nullptr);
        check(d.outcome == hr::Got::failed && d.requests == 1 && d.error.find("404") != std::string::npos, "a missing file (404): failed at once, said so");
        files::remove(missing);
    }
    files::removeTree(dir);
}

/// SHA-256 of `n` bytes, as hex (BCrypt).
struct Sha256 {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    Sha256() {
        BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
        BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0);
    }
    ~Sha256() {
        if (hash) BCryptDestroyHash(hash);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    }
    void add(const void* p, size_t n) { BCryptHashData(hash, static_cast<PUCHAR>(const_cast<void*>(p)), ULONG(n), 0); }
    std::string hex() {
        unsigned char d[32];
        BCryptFinishHash(hash, d, 32, 0);
        std::string out;
        for (unsigned char c : d) out += format("%02x", c);
        return out;
    }
};
std::string sha256(const std::string& data) {
    Sha256 h;
    h.add(data.data(), data.size());
    return h.hex();
}
std::string base64(const unsigned char* p, size_t n) {
    static const char* const abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = uint32_t(p[i]) << 16 | (i + 1 < n ? uint32_t(p[i + 1]) << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        out += abc[v >> 18 & 63];
        out += abc[v >> 12 & 63];
        out += i + 1 < n ? abc[v >> 6 & 63] : '=';
        out += i + 2 < n ? abc[v & 63] : '=';
    }
    return out;
}

/// A package made as makeappx makes one, for the partial download's tests: each file deflated (or stored) in blocks of 64 KB,
/// each block ended by a full flush; a local header with the CRC-32 and sizes left 0 and a ZIP64 data descriptor after the
/// data; AppxBlockMap.xml with each block's SHA-256 and compressed size; [Content_Types].xml and AppxSignature.p7x with their
/// CRC-32 and sizes in their local headers and no descriptor; a central directory, ZIP64's end record and locator, and the
/// end record. `stamp` is the time its entries are given (makeappx's: when it packed them); `extra` puts an extra field
/// of 4 bytes into each file's local header, which no central directory says.
struct PackedFile {
    std::string name, data;
    bool deflate = true;
};
std::string packAppx(const std::vector<PackedFile>& files, uint16_t stamp, bool extra = false) {
    std::string out, central, blockmap = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<BlockMap HashMethod=\"http://www.w3.org/2001/04/xmlenc#sha256\">";
    unsigned count = 0;
    const auto put = [](std::string& s, uint64_t v, int bytes) {
        for (int i = 0; i < bytes; i++) s += char(v >> (8 * i));
    };
    const auto entry = [&](const std::string& name, const std::string& data, bool deflated, bool descriptor, bool blocks) {
        std::string packed, xml;
        if (deflated) {
            z_stream z = {};
            deflateInit2(&z, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
            std::vector<unsigned char> buffer(70000);
            for (size_t at = 0; at < data.size() || at == 0; at += 65536) {
                const size_t n = std::min<size_t>(65536, data.size() - std::min(at, data.size()));
                const bool last = at + 65536 >= data.size();
                z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data() + at));
                z.avail_in = uInt(n);
                std::string block;
                const auto run = [&](int mode, std::string& into) {
                    do {
                        z.next_out = buffer.data();
                        z.avail_out = uInt(buffer.size());
                        deflate(&z, mode);
                        into.append(reinterpret_cast<char*>(buffer.data()), buffer.size() - z.avail_out);
                    } while (z.avail_out == 0);
                };
                run(Z_FULL_FLUSH, block);
                // The stream's end (an empty last block) after the last block, outside its size, as makeappx has it.
                std::string end;
                if (last) run(Z_FINISH, end);
                if (n) {
                    Sha256 h;
                    h.add(data.data() + at, n);
                    unsigned char d[32];
                    BCryptFinishHash(h.hash, d, 32, 0);
                    xml += "<Block Hash=\"" + base64(d, 32) + "\" Size=\"" + std::to_string(block.size()) + "\"/>";
                }
                packed += block + end;
                if (last) break;
            }
            deflateEnd(&z);
        } else {
            packed = data;
            for (size_t at = 0; at < data.size(); at += 65536) {
                Sha256 h;
                h.add(data.data() + at, std::min<size_t>(65536, data.size() - at));
                unsigned char d[32];
                BCryptFinishHash(h.hash, d, 32, 0);
                xml += "<Block Hash=\"" + base64(d, 32) + "\"/>";
            }
        }
        const uint32_t crc = uint32_t(crc32(0, reinterpret_cast<const Bytef*>(data.data()), uInt(data.size())));
        const uint64_t offset = out.size();
        const bool withExtra = extra && blocks;
        std::string head;
        put(head, 0x04034b50, 4);
        put(head, descriptor ? 45 : 20, 2);
        put(head, descriptor ? 8 : 0, 2);
        put(head, deflated ? 8 : 0, 2);
        put(head, stamp, 2);
        put(head, 0x5d8a, 2);
        put(head, descriptor ? 0 : crc, 4);
        put(head, descriptor ? 0 : packed.size(), 4);
        put(head, descriptor ? 0 : data.size(), 4);
        put(head, name.size(), 2);
        put(head, withExtra ? 4 : 0, 2);
        head += name;
        if (withExtra) put(head, 0xCAFE, 4);
        out += head + packed;
        if (descriptor) {
            put(out, 0x08074b50, 4);
            put(out, crc, 4);
            put(out, packed.size(), 8);
            put(out, data.size(), 8);
        }
        if (blocks) {
            std::string xmlName = name;
            std::replace(xmlName.begin(), xmlName.end(), '/', '\\');
            blockmap += "<File Name=\"" + xmlName + "\" Size=\"" + std::to_string(data.size()) + "\" LfhSize=\"" + std::to_string(head.size()) + "\"" +
                        (xml.empty() ? "/>" : ">" + xml + "</File>");
        }
        put(central, 0x02014b50, 4);
        put(central, 45, 2);
        put(central, descriptor ? 45 : 20, 2);
        put(central, descriptor ? 8 : 0, 2);
        put(central, deflated ? 8 : 0, 2);
        put(central, stamp, 2);
        put(central, 0x5d8a, 2);
        put(central, crc, 4);
        put(central, packed.size(), 4);
        put(central, data.size(), 4);
        put(central, name.size(), 2);
        put(central, 0, 2);
        put(central, 0, 2);
        put(central, 0, 2);
        put(central, 0, 2);
        put(central, 0, 4);
        put(central, offset, 4);
        central += name;
        count++;
    };
    for (const PackedFile& f : files) entry(f.name, f.data, f.deflate, true, true);
    blockmap += "</BlockMap>";
    entry("AppxBlockMap.xml", blockmap, true, true, false);
    entry("[Content_Types].xml", "<?xml version=\"1.0\"?><Types/>", true, false, false);
    entry("AppxSignature.p7x", "PKCX signature of " + std::to_string(stamp), true, false, false);
    const uint64_t at = out.size();
    out += central;
    const uint64_t end64 = out.size();
    put(out, 0x06064b50, 4);
    put(out, 44, 8);
    put(out, 45, 2);
    put(out, 45, 2);
    put(out, 0, 4);
    put(out, 0, 4);
    put(out, count, 8);
    put(out, count, 8);
    put(out, central.size(), 8);
    put(out, at, 8);
    put(out, 0x07064b50, 4);
    put(out, 0, 4);
    put(out, end64, 8);
    put(out, 1, 4);
    put(out, 0x06054b50, 4);
    put(out, 0, 2);
    put(out, 0, 2);
    put(out, 0xFFFF, 2);
    put(out, 0xFFFF, 2);
    put(out, 0xFFFFFFFF, 4);
    put(out, 0xFFFFFFFF, 4);
    put(out, 0, 2);
    return out;
}

/// Text that deflates as code does: words of a seeded sequence.
std::string words(size_t n, uint32_t seed) {
    static const char* const list[] = {"megler ", "android ", "package ", "block ", "delta ", "range ", "update ", "phone ", "\n", "0x1f ", "{ ", "} "};
    std::string out;
    uint32_t x = seed * 2654435761u + 7;
    while (out.size() < n) {
        x = x * 1664525u + 1013904223u;
        out += list[(x >> 20) % 12];
        if (x & 1) out += format("%06x ", x >> 8);
    }
    out.resize(n);
    return out;
}

/// The new package read as GitHub's asset is: one range a request, counted.
struct FileRanges {
    const std::string* file = nullptr;
    unsigned requests = 0;
    uint64_t sent = 0, failAfter = UINT64_MAX;
    ownDelta::Fetch fetch() {
        return [this](uint64_t from, uint64_t last, const ownDelta::Sink& sink, std::string& error) {
            requests++;
            if (last < from || last >= file->size()) {
                error = "416";
                return false;
            }
            for (uint64_t at = from; at <= last;) {
                const uint32_t n = uint32_t(std::min<uint64_t>(4096, last + 1 - at));
                if (sent + n > failAfter) {
                    error = "the connection broke off";
                    return false;
                }
                if (!sink(reinterpret_cast<const uint8_t*>(file->data() + at), n)) return false;
                sent += n;
                at += n;
            }
            return true;
        };
    }
};

/// Megler's own update downloaded in part (shell/OwnDelta.h): a newer package put together from the one Megler has and
/// the ranges of the new one that differ, byte for byte.
void testOwnDelta(const std::wstring& root) {
    printf("Megler's own update downloaded in part (shell/OwnDelta.h)\n");
    namespace od = ownDelta;
    const std::string big = words(300000, 1), big2 = words(200000, 2), shortText = words(3000, 3), gone = words(90000, 4);
    std::string stored = words(200000, 5), changedBig = big, grown = words(70000, 6);
    // One block of the stored file changed, and one of the deflated one, in the middle.
    stored.replace(100000, 5, "XXXXX");
    changedBig.replace(140000, 8, "CHANGED!");
    const std::vector<PackedFile> oldFiles = {{"Megler.exe", big},       {"Assets/Logo.png", words(200000, 5), false}, {"a/small.txt", shortText},
                                              {"a/gone.dex", gone},      {"b/same.dex", big2},                        {"empty.txt", ""}};
    // Moved (small.txt last), changed in a block (Megler.exe; the stored Logo.png), removed (gone.dex), added (new.so), the
    // same content under another name (copy.dex), a file grown past a block.
    const std::vector<PackedFile> newFiles = {{"Megler.exe", changedBig}, {"Assets/Logo.png", stored, false}, {"b/same.dex", big2}, {"new.so", grown},
                                              {"c/copy.dex", gone},       {"empty.txt", ""},                {"a/small.txt", shortText}};
    const std::string base = packAppx(oldFiles, 0x1111), next = packAppx(newFiles, 0x2222);
    const std::wstring out = root + L"\\delta-out.appx";
    const auto readOf = [](const std::string& file) {
        return [&file](uint64_t offset, void* to, size_t n) {
            if (offset > file.size() || n > file.size() - offset) return false;
            memcpy(to, file.data() + offset, n);
            return true;
        };
    };
    const auto run = [&](const std::string& from, const std::string& to, FileRanges& server, od::Stats& stats, std::string& error,
                         std::string& sum, const std::function<bool(const od::Stats&)>& planned = nullptr) {
        server.file = &to;
        Sha256 hash;
        uint64_t lastCame = 0;
        const bool ok = od::build(readOf(from), from.size(), server.fetch(), to.size(), out, planned,
                                  [&](uint64_t n) { lastCame = n; }, [&](const uint8_t* p, size_t n) { hash.add(p, n); }, stats, error);
        sum = hash.hex();
        return ok && lastCame == stats.download;
    };
    {
        FileRanges server;
        od::Stats stats;
        std::string error, sum, made;
        const bool ok = run(base, next, server, stats, error, sum);
        check(ok, "a newer package put together from the base: " + (ok ? stats.line() : error));
        check(files::read(out, made) && made == next, "... byte for byte the new package (" + std::to_string(next.size()) + " bytes)");
        check(sum == sha256(next), "... its SHA-256 the new package's, as it was written: " + sum.substr(0, 16));
        check(stats.madeHeaders && stats.sameEntries == 5 && stats.blockEntries == 2 && stats.fetchedEntries == 3 && stats.entries == 10,
              format("... local headers made; the same: 5 entries (b/same.dex, c/copy.dex as a/gone.dex, empty.txt, a/small.txt moved, "
                     "[Content_Types].xml), in part: 2 (Megler.exe, the stored Logo.png), downloaded: 3 (new.so, the block map, the "
                     "signature): %u, %u, %u of %u", stats.sameEntries, stats.blockEntries, stats.fetchedEntries, stats.entries));
        check(server.requests == stats.requests && server.sent == stats.download && stats.download < next.size() / 2,
              format("... %u requests, %llu bytes downloaded of %zu", server.requests, static_cast<unsigned long long>(server.sent), next.size()));
        check(stats.reused + stats.made + stats.download >= next.size(), "... every byte copied, made or downloaded");
    }
    {
        // The same package again: its end and block map are all that is downloaded.
        FileRanges server;
        od::Stats stats;
        std::string error, sum, made;
        const bool ok = run(next, next, server, stats, error, sum);
        check(ok && files::read(out, made) && made == next && sum == sha256(next) && server.requests == 2,
              format("the base the new package itself: %u requests (its end, its block map), %llu bytes", server.requests,
                     static_cast<unsigned long long>(server.sent)));
    }
    {
        // Local headers with an extra field the central directory does not have: not made, downloaded (their sizes from the
        // block map); the data still copied, but of the entries the block map does not name, which are downloaded whole.
        const std::string oddBase = packAppx(oldFiles, 0x1111, true), oddNext = packAppx(newFiles, 0x2222, true);
        FileRanges server;
        od::Stats stats;
        std::string error, sum, made;
        const bool ok = run(oddBase, oddNext, server, stats, error, sum);
        check(ok && !stats.madeHeaders && files::read(out, made) && made == oddNext && sum == sha256(oddNext) && stats.sameEntries == 4,
              "local headers that are not as the central directory says: downloaded, the package byte for byte the same: " +
                  (ok ? stats.line() : error));
    }
    {
        // A base with a byte gone wrong (a phone's memory, a disk): the package is put together, and its SHA-256 says so.
        std::string bad = base;
        const size_t at = bad.find("b/same.dex") + 10 + 40;
        bad[at] = char(bad[at] ^ 8);
        FileRanges server;
        od::Stats stats;
        std::string error, sum;
        const bool ok = run(bad, next, server, stats, error, sum);
        check(ok && sum != sha256(next), "a base with a bit flipped: the package's SHA-256 is not GitHub's, which the caller compares");
    }
    {
        FileRanges server;
        server.failAfter = 70000;
        od::Stats stats;
        std::string error, sum;
        const bool ok = run(base, next, server, stats, error, sum);
        check(!ok && error.find("broke off") != std::string::npos && !files::exists(out),
              "a connection that breaks off: no package, the file removed (" + error + ")");
    }
    {
        FileRanges server;
        od::Stats stats;
        std::string error, sum;
        const std::string notZip(5000, 'x');
        const bool ok = run(notZip, next, server, stats, error, sum);
        check(!ok && error.find("the base") != std::string::npos, "a base that is no ZIP archive: refused (" + error + ")");
        const bool ok2 = run(base, notZip, server, stats, error, sum);
        check(!ok2 && error.find("the new package") != std::string::npos, "a new file that is no ZIP archive: refused (" + error + ")");
    }
    {
        FileRanges server;
        od::Stats stats;
        std::string error, sum;
        const bool ok = run(base, next, server, stats, error, sum, [](const od::Stats&) { return false; });
        check(!ok && !files::exists(out) && server.requests == 2, "given up once planned (Stop, or not worth it): nothing more downloaded");
    }
    {
        // The pieces of the format by themselves.
        od::Entry e;
        e.name = "a.txt";
        e.version = 45;
        e.flags = 8;
        e.method = 8;
        e.crc = 0x11223344;
        e.compressed = 5;
        e.size = 0x100000000ull;
        check(od::localHeader(e).size() == 35 && od::dataDescriptor(e, 24).size() == 24 && od::dataDescriptor(e, 16).empty() &&
                  od::dataDescriptor(e, 7).empty(),
              "a local header of 35 bytes; ZIP64's data descriptor for a file of 4 GB, not ZIP's 16 bytes");
        e.flags = 0;
        check(od::localHeader(e).empty(), "... and no local header with the sizes in it for one");
        const auto map = od::readBlockMap("<BlockMap><File Name=\"a\\b &amp; c.txt\" Size=\"70000\" LfhSize=\"41\"><Block Hash=\"x=\" Size=\"9\"/>"
                                          "<Block Hash=\"y=\"/></File><File Name=\"e\" Size=\"0\" LfhSize=\"31\"/></BlockMap>");
        const auto f = map.find("a/b & c.txt");
        check(map.size() == 2 && f != map.end() && f->second.size == 70000 && f->second.headerSize == 41 && f->second.blocks.size() == 2 &&
                  f->second.blocks[0].hash == "x=" && f->second.blocks[0].size == 9 && f->second.blocks[1].size == 0 && map.at("e").blocks.empty(),
              "AppxBlockMap.xml read: names with '/', entities, blocks with and without their sizes, a file without blocks");
    }
    files::remove(out);
}

/// mg_shell_tests --delta <base.appx> <url> <size> <sha256> <out>: a real package put together from a real base and its URL
/// (GitHub's asset, or a server on this PC), with the Windows Runtime's HttpClient and Range requests as ui/Ota.cpp makes
/// them; says what it took and whether the SHA-256 is the one given. Exit 0 when it is.
int deltaMain(int argc, wchar_t** argv) {
    using namespace winrt;
    using namespace winrt::Windows::Foundation;
    using namespace winrt::Windows::Storage::Streams;
    using namespace winrt::Windows::Web::Http;
    if (argc < 7) {
        printf("usage: mg_shell_tests --delta <base.appx> <url> <size> <sha256> <out>\n");
        return 2;
    }
    winrt::init_apartment();
    const std::wstring basePath = argv[2], out = argv[6];
    const std::string url = narrow(argv[3]), want = narrow(argv[5]);
    const uint64_t size = _wcstoui64(argv[4], nullptr, 10);
    FILE* base = _wfopen(basePath.c_str(), L"rb");
    if (!base) {
        printf("%s could not be opened\n", narrow(basePath).c_str());
        return 2;
    }
    _fseeki64(base, 0, SEEK_END);
    const uint64_t baseSize = uint64_t(_ftelli64(base));
    HttpClient client;
    unsigned requests = 0;
    const auto fetch = [&](uint64_t from, uint64_t last, const ownDelta::Sink& sink, std::string& error) {
        try {
            requests++;
            HttpRequestMessage request(HttpMethod::Get(), Uri(widen(url)));
            request.Headers().TryAppendWithoutValidation(L"Range", widen(format("bytes=%llu-%llu", static_cast<unsigned long long>(from),
                                                                                 static_cast<unsigned long long>(last))));
            HttpResponseMessage response = client.SendRequestAsync(request, HttpCompletionOption::ResponseHeadersRead).get();
            if (int(response.StatusCode()) != 206) {
                error = format("answered %d", int(response.StatusCode()));
                return false;
            }
            IInputStream input = response.Content().ReadAsInputStreamAsync().get();
            Buffer buffer(1u << 20);
            for (;;) {
                IBuffer chunk = input.ReadAsync(buffer, buffer.Capacity(), InputStreamOptions::Partial).get();
                if (!chunk.Length()) break;
                if (!sink(chunk.data(), chunk.Length())) return false;
            }
            return true;
        } catch (hresult_error const& e) {
            error = format("0x%08x %s", unsigned(e.code()), narrow(e.message()).c_str());
            return false;
        }
    };
    Sha256 hash;
    ownDelta::Stats stats;
    std::string error;
    const uint64_t began = GetTickCount64();
    const bool ok = ownDelta::build(
        [&](uint64_t offset, void* to, size_t n) { return _fseeki64(base, int64_t(offset), SEEK_SET) == 0 && fread(to, 1, n, base) == n; }, baseSize,
        fetch, size, out, [](const ownDelta::Stats& planned) {
            printf("planned: %s\n", planned.line().c_str());
            return true;
        },
        nullptr, [&](const uint8_t* p, size_t n) { hash.add(p, n); }, stats, error);
    fclose(base);
    if (!ok) {
        printf("failed: %s\n", error.c_str());
        return 1;
    }
    const std::string sum = hash.hex();
    printf("made in %.1f s with %u requests: %s\nSHA-256 %s: %s\n", double(GetTickCount64() - began) / 1000.0, requests, stats.line().c_str(), sum.c_str(),
           _stricmp(sum.c_str(), want.c_str()) == 0 ? "as given" : "NOT as given");
    return _stricmp(sum.c_str(), want.c_str()) == 0 ? 0 : 1;
}

/// What a folder's files take, its folders' too (files::treeSize: an app's data and cache in its own package's Settings).
void testTreeSize(const std::wstring& root) {
    printf("a folder's size with its folders' (files::treeSize)\n");
    const std::wstring dir = root + L"\\tree";
    files::makeDirectories(dir + L"\\cache\\images\\0");
    files::makeDirectories(dir + L"\\files\\empty");
    check(makeFile(dir + L"\\top.dat", 1000, 1) && makeFile(dir + L"\\cache\\http.dat", 70000, 2) && makeFile(dir + L"\\cache\\images\\0\\a.jpg", 5, 3) &&
              makeFile(dir + L"\\files\\save.dat", 300, 4),
          "a tree of files made");
    check(files::treeSize(dir) == 71305 && files::treeSize(dir + L"\\cache") == 70005 && files::treeSize(dir + L"\\files\\empty") == 0,
          "its size, a folder's in it, and an empty folder's");
    check(files::treeSize(dir + L"\\nothing") == 0 && files::folderSize(dir) == 1000, "none for no folder; folderSize counts its own files alone");
}

/// An app's permissions as the shell keeps and decides them (player/PermissionRules.cpp), in the app's settings in the shared
/// folder (shell/Settings.cpp): what the user said kept and forgotten; what the app is told of each kind of group -- one
/// Megler has nothing behind (granted with no one asked) refused by the user, Megler's own no over Windows' yes, a group
/// asked every time by this run's answer; the groups an app's manifest asks for; and Google Play services' own use of the
/// location, one answer for every app in Megler's settings, read as the file has it now.
void testPermissions() {
    using namespace permissionHost;
    printf("an app's permissions: kept, decided, and Google Play services' own location (player/PermissionRules.cpp)\n");
    files::makeDirectories(gShared);
    settings::load(gLocal, gShared, "");
    const std::string app = "org.megler.test.perms";
    const std::wstring appFile = gShared + L"\\apps\\org.megler.test.perms\\settings.ini";
    std::string text;

    // Kept in the app's settings, as megler.permission.<group>; UNDECIDED takes it out.
    check(kept(app, "camera") == MEGLER_PERMISSION_UNDECIDED, "nothing kept at first");
    keep(app, "camera", MEGLER_PERMISSION_DENIED_FIXED);
    keep(app, "contacts", EVERY_TIME);
    keep(app, "sms", MEGLER_PERMISSION_GRANTED);
    check(kept(app, "camera") == MEGLER_PERMISSION_DENIED_FIXED && kept(app, "contacts") == EVERY_TIME && kept(app, "sms") == MEGLER_PERMISSION_GRANTED,
          "Don't allow, Ask every time and Allow kept");
    check(files::read(appFile, text) && count(text, "megler.permission.camera=denied-fixed") == 1 && count(text, "megler.permission.contacts=ask") == 1,
          "kept in the app's settings.ini in the shared folder");
    keep(app, "sms", MEGLER_PERMISSION_UNDECIDED);
    check(kept(app, "sms") == MEGLER_PERMISSION_UNDECIDED && files::read(appFile, text) && count(text, "megler.permission.sms") == 0,
          "UNDECIDED takes the answer out");

    // What the app is told.
    const int un = MEGLER_PERMISSION_UNDECIDED, yes = MEGLER_PERMISSION_GRANTED, no = MEGLER_PERMISSION_DENIED, never = MEGLER_PERMISSION_DENIED_FIXED;
    check(decide(Decider::none, un, un, un) == yes && decide(Decider::none, yes, un, un) == yes, "a group Megler has nothing behind: granted, no one asked");
    check(decide(Decider::none, never, un, un) == never && decide(Decider::none, no, un, un) == no, "... refused by the user: denied");
    check(decide(Decider::megler, un, un, un) == un && decide(Decider::megler, yes, un, un) == yes && decide(Decider::megler, no, un, un) == no &&
              decide(Decider::megler, never, un, un) == never,
          "a group Megler asks about: undecided until asked, then as answered");
    check(decide(Decider::windows, un, yes, un) == yes && decide(Decider::windows, un, never, un) == never && decide(Decider::windows, un, un, un) == un &&
              decide(Decider::windows, yes, never, un) == never,
          "a group Windows decides: Windows' answer, Megler's yes leaving it to Windows");
    check(decide(Decider::windows, never, yes, un) == never && decide(Decider::windows, no, yes, un) == no, "Megler's own no over Windows' yes");
    check(decide(Decider::megler, EVERY_TIME, un, un) == un && decide(Decider::megler, EVERY_TIME, un, yes) == yes && decide(Decider::megler, EVERY_TIME, un, no) == no &&
              decide(Decider::none, EVERY_TIME, un, un) == un && decide(Decider::none, EVERY_TIME, un, never) == never,
          "asked every time: undecided until this run's answer, then that");
    check(decide(Decider::windows, EVERY_TIME, yes, yes) == yes && decide(Decider::windows, EVERY_TIME, never, yes) == never && decide(Decider::windows, EVERY_TIME, yes, un) == un,
          "... and for a group Windows decides, Windows' answer after this run's yes");

    // This run's answers, kept in the process; a new choice drops them.
    check(thisRun(app, "contacts") == un && !refusedByUser(app, "contacts"), "no answer this run at first");
    rememberThisRun(app, "contacts", no);
    check(thisRun(app, "contacts") == no && refusedByUser(app, "contacts") && refusedByUser(app, "camera") && !refusedByUser(app, "sms"),
          "this run's no and Don't allow are the user's refusals; nothing said is none");
    keep(app, "contacts", EVERY_TIME);
    check(thisRun(app, "contacts") == un, "a choice made again drops this run's answer");
    rememberThisRun(app, "contacts", yes);
    forgetAll(app);
    check(kept(app, "camera") == un && kept(app, "contacts") == un && thisRun(app, "contacts") == un && files::read(appFile, text) &&
              count(text, "megler.permission.") == 0,
          "Clear Data forgets every answer, this run's too");

    // The groups an app's manifest asks for, in Android's order; one asked for only up to Android 9 is none; ACCESS_MEDIA_LOCATION
    // with the storage where that is asked for.
    ApkReport r;
    r.permissionsKnown = true;
    r.permissions = {"android.permission.READ_CONTACTS", "android.permission.CAMERA", "android.permission.WRITE_EXTERNAL_STORAGE", "android.permission.INTERNET",
                     "android.permission.ACCESS_MEDIA_LOCATION"};
    r.permissionMaxSdk = {0, 0, 28, 0, 0};
    std::string names;
    for (const auto& g : groupsOf(r)) names += g.name + "/" + g.title + (g.decider == Decider::windows ? "/windows;" : g.decider == Decider::none ? "/none;" : "/megler;");
    check(names == "camera/Camera/windows;read_media_visual/Photos and videos/megler;contacts/Contacts/none;", "the groups asked for: " + names);
    r.permissions.push_back("android.permission.READ_EXTERNAL_STORAGE");
    r.permissionMaxSdk.push_back(0);
    names.clear();
    for (const auto& g : groupsOf(r)) names += g.name + ";";
    check(names == "camera;storage;contacts;", "ACCESS_MEDIA_LOCATION with the storage: " + names);
    check(groupOfPermission("android.permission.CAMERA") == "camera" && groupOfPermission("android.permission.INTERNET").empty() &&
              groupOfPermission("com.example.permission.CAMERA").empty(),
          "a dangerous permission's group, and none for another");
    check(questionOf("camera", "Test") == "Allow Test to take pictures and record video?" && !explanationOf("contacts").empty(), "Megler's question");

    // Google Play services' own location: Megler's settings, read as the file has it now.
    const std::wstring meglerFile = gShared + L"\\settings.ini";
    check(gmsLocation() == un, "Google Play services' own location: not asked at first");
    keepGmsLocation(yes);
    check(gmsLocation() == yes && files::read(meglerFile, text) && count(text, "megler.gmsLocation=granted") == 1, "allowed, kept in Megler's settings.ini");
    // Another package answers (an app's own package, where the question was put): the file says so, and so does gmsLocation.
    files::write(meglerFile, "megler.gmsLocation=denied\r\nmegler.renderCap=960\r\n");
    check(gmsLocation() == never && settings::meglerNow("megler.renderCap").value_or("") == "960", "read as the file has it now");
    check(settings::megler("megler.renderCap").value_or("") != "960", "what this process goes by stays as it was");
    keepGmsLocation(un);
    check(gmsLocation() == un && files::read(meglerFile, text) && count(text, "megler.renderCap=960") == 1, "asked again, Megler's other settings kept");

    // Google Location Accuracy: one setting of Google's for every app, so an app's yes or no is Megler's too, for the apps never
    // asked; Ask every time and a forgotten answer leave it.
    const std::string other = "org.megler.test.perms2";
    check(locationAccuracyElsewhere() == un, "Google Location Accuracy: no app's answer at first");
    keep(other, "location_accuracy", yes);
    check(locationAccuracyElsewhere() == yes && kept(app, "location_accuracy") == un && files::read(meglerFile, text) &&
              count(text, "megler.locationAccuracy=granted") == 1 && count(text, "megler.renderCap=960") == 1,
          "an app's Allow is every app's, kept in Megler's settings.ini; the other app keeps nothing of its own");
    keep(app, "location_accuracy", EVERY_TIME);
    keep(other, "location_accuracy", un);
    check(locationAccuracyElsewhere() == yes, "Ask every time and a forgotten answer leave it");
    keep(app, "location_accuracy", never);
    check(locationAccuracyElsewhere() == never, "an app's Don't allow is every app's too");
    forgetAll(app);
    forgetAll(other);
}

} // namespace

/// The answer the core was given for request `id`, waited for up to five seconds (the flags answer from a thread of their own).
bool pickAnswer(unsigned id, PickDone& out) {
    for (int tries = 0; tries < 500; ++tries) {
        {
            std::lock_guard<std::mutex> lock(gPickMutex);
            for (const PickDone& d : gPicksDone)
                if (d.id == id) {
                    out = d;
                    return true;
                }
        }
        Sleep(10);
    }
    return false;
}

bool has(const std::vector<std::wstring>& list, const wchar_t* e) { return std::find(list.begin(), list.end(), e) != list.end(); }

/// The phone's picker and camera for an app (player/PickerHost.cpp), without a user: what Windows' picker is given, the flags
/// that answer in the user's place, and the files handed over copied into the request's folder.
void testPicker(const std::wstring& root) {
    printf("the phone's picker and camera for an app (player/PickerHost.cpp)\n");
    pickerHost::Filter f = pickerHost::filterFor("image/*\n", MEGLER_PICK_START_PICTURES);
    check(has(f.extensions, L".jpg") && has(f.extensions, L".png") && has(f.extensions, L".heic") && !has(f.extensions, L"*") && f.thumbnails &&
              f.start == MEGLER_PICK_START_PICTURES,
          "image/*: the pictures' extensions, in the pictures library, with thumbnails");
    f = pickerHost::filterFor("image/*\nvideo/*\n", MEGLER_PICK_START_PICTURES);
    check(has(f.extensions, L".jpg") && has(f.extensions, L".mp4") && f.thumbnails, "pictures and videos (the photo picker's): both kinds' extensions, thumbnails");
    f = pickerHost::filterFor("application/pdf\n", MEGLER_PICK_START_DOCUMENTS);
    check(f.extensions.size() == 1 && f.extensions[0] == L".pdf" && !f.thumbnails && f.start == MEGLER_PICK_START_DOCUMENTS, "application/pdf: .pdf alone, a list in the documents");
    f = pickerHost::filterFor("image/*\napplication/pdf\n", MEGLER_PICK_START_DOCUMENTS);
    check(has(f.extensions, L".png") && has(f.extensions, L".pdf") && !f.thumbnails, "pictures and PDFs: both, as a list");
    f = pickerHost::filterFor("IMAGE/X-ICON\n", MEGLER_PICK_START_PICTURES);
    check(has(f.extensions, L".ico") && has(f.extensions, L".jpg"), "a type of a known kind without a list of its own (image/x-icon): the kind's");
    f = pickerHost::filterFor("*/*\n", MEGLER_PICK_START_DOCUMENTS);
    check(f.extensions.size() == 1 && f.extensions[0] == L"*", "*/*: every file");
    f = pickerHost::filterFor("", MEGLER_PICK_START_DOCUMENTS);
    check(f.extensions.size() == 1 && f.extensions[0] == L"*", "no type: every file");
    f = pickerHost::filterFor("application/x-unknown\nimage/png\n", MEGLER_PICK_START_DOCUMENTS);
    check(f.extensions.size() == 1 && f.extensions[0] == L"*", "a type Windows' picker has no extensions for among them: every file");

    // The flags: pick-cancel first; pick-file-<name>, one for a request of one file, every one (at most `max`) for several.
    const std::wstring flags = gLocal + L"\\flags";
    files::makeDirectories(flags);
    files::write(flags + L"\\pick-file-b.pdf", "");
    files::write(flags + L"\\pick-file-a.png", "");
    files::write(flags + L"\\pick-file-c.png", "");
    files::write(flags + L"\\ui-shot-x", "");
    pickerHost::FlagAnswer a = pickerHost::takeFlags(flags, false, 0);
    check(a.found && !a.cancel && a.names.size() == 1 && a.names[0] == L"a.png" && !files::exists(flags + L"\\pick-file-a.png") &&
              files::exists(flags + L"\\pick-file-b.pdf"),
          "a request of one file takes the first pick-file- flag by name, and that flag goes");
    a = pickerHost::takeFlags(flags, true, 1);
    check(a.found && a.names.size() == 1 && a.names[0] == L"b.pdf", "a request of several with at most one takes one");
    files::write(flags + L"\\pick-file-d.png", "");
    a = pickerHost::takeFlags(flags, true, 0);
    check(a.found && a.names.size() == 2 && a.names[0] == L"c.png" && a.names[1] == L"d.png" && files::exists(flags + L"\\ui-shot-x"),
          "a request of several takes every pick-file- flag left, and no other flag");
    a = pickerHost::takeFlags(flags, false, 0);
    check(!a.found, "with none left, the user is asked");
    files::write(flags + L"\\pick-cancel", "");
    files::write(flags + L"\\pick-file-e.png", "");
    a = pickerHost::takeFlags(flags, false, 0);
    check(a.found && a.cancel && !files::exists(flags + L"\\pick-cancel") && files::exists(flags + L"\\pick-file-e.png"), "pick-cancel answers before a file, and goes");
    files::remove(flags + L"\\pick-file-e.png");

    // Files handed over, copied into the request's folder: their names, the bytes, a name already there made unique.
    const std::wstring source = root + L"\\picker-source", folder = root + L"\\LocalState\\data\\app\\megler-picked\\1";
    files::makeDirectories(source);
    files::makeDirectories(folder);
    makeFile(source + L"\\photo one.png", 300000, 7);
    makeFile(source + L"\\doc.pdf", 1000, 8);
    pickerHost::Answer got = pickerHost::answerFromFolder(1, source, {L"photo one.png", L"doc.pdf"}, folder);
    PickDone done;
    check(got.status == MEGLER_PICK_OK && got.names.size() == 2 && got.names[0] == "photo one.png" && got.names[1] == "doc.pdf", "two files handed over: copied under their names");
    check(pickAnswer(1, done) && done.status == MEGLER_PICK_OK && done.names == got.names, "the core told: picked, their names");
    check(files::same(source + L"\\photo one.png", folder + L"\\photo one.png") && files::same(source + L"\\doc.pdf", folder + L"\\doc.pdf"), "the copies are the files");
    got = pickerHost::answerFromFolder(2, source, {L"photo one.png"}, folder);
    check(got.status == MEGLER_PICK_OK && got.names.size() == 1 && got.names[0] != "photo one.png" && got.names[0].find(".png") != std::string::npos &&
              files::same(source + L"\\photo one.png", folder + L"\\" + widen(got.names[0])),
          "a name already in the folder made unique (" + (got.names.empty() ? std::string("none") : got.names[0]) + ")");
    got = pickerHost::answerFromFolder(3, source, {L"missing.png"}, folder);
    check(got.status == MEGLER_PICK_FAILED && pickAnswer(3, done) && done.status == MEGLER_PICK_FAILED && done.names.empty(), "a file that is not there: Windows failing");
    {
        std::string text = writtenLog();
        check(text.find("photo one") == std::string::npos && text.find("(.png .pdf)") != std::string::npos, "the log names the extensions, not the files");
    }

    // The thunk with the flags in place: answered from a thread of its own, no window needed -- a picker's request and the
    // camera's, its copy named as Android's camera names a photo.
    pickerHost::setFlagSource(source);
    files::write(flags + L"\\pick-file-doc.pdf", "");
    const std::string folder8 = narrow(root + L"\\LocalState\\data\\app\\megler-picked\\8");
    files::makeDirectories(widen(folder8));
    megler_pick_request r = {};
    r.id = 8;
    r.kind = MEGLER_PICK_FILES;
    r.types = "application/pdf\n";
    r.folder = folder8.c_str();
    check(pickerHost::thunk(nullptr, &r) && pickAnswer(8, done) && done.status == MEGLER_PICK_OK && done.names.size() == 1 && done.names[0] == "doc.pdf" &&
              files::same(source + L"\\doc.pdf", widen(folder8) + L"\\doc.pdf"),
          "pick-file-doc.pdf answers a request in the user's place");
    files::write(flags + L"\\pick-file-photo one.png", "");
    const std::string folder9 = narrow(root + L"\\LocalState\\data\\app\\megler-picked\\9");
    files::makeDirectories(widen(folder9));
    r.id = 9;
    r.kind = MEGLER_PICK_PHOTO;
    r.types = "image/jpeg\n";
    r.folder = folder9.c_str();
    const bool taken = pickerHost::thunk(nullptr, &r) && pickAnswer(9, done) && done.status == MEGLER_PICK_OK && done.names.size() == 1 &&
                       done.names[0].rfind("IMG_", 0) == 0 && done.names[0].size() == 23 &&
                       files::same(source + L"\\photo one.png", widen(folder9) + L"\\" + widen(done.names[0]));
    check(taken, "and the camera's, as IMG_<date>_<time>.jpg (" + (done.names.empty() ? std::string("none") : done.names[0]) + ")");
    files::write(flags + L"\\pick-cancel", "");
    r.id = 10;
    check(pickerHost::thunk(nullptr, &r) && pickAnswer(10, done) && done.status == MEGLER_PICK_CANCELED, "pick-cancel answers as the user backing out");
    r.id = 11;
    check(!pickerHost::thunk(nullptr, &r), "with no flag and no window to show a picker over, the thunk answers false at once");

    // A folder (MEGLER_PICK_FOLDER, ACTION_OPEN_DOCUMENT_TREE): its path in Android's storage, found among the links -- a link's
    // own folder, one within it, letters of either case, a link's path given with a backslash at its end -- and none for a
    // folder beside a link whose name begins alike, or in no link. The flag pick-folder-<path> answers a folder's request in
    // the user's place ('~' for '/'), and a file's flag does not.
    const std::vector<pickerHost::LinkedFolder> links = {{"Music", L"C:\\Users\\Someone\\Music"}, {"Notes", L"D:\\Work\\notes\\"}};
    check(pickerHost::pathInStorage(L"C:\\Users\\Someone\\Music", links) == "Music", "a link's own folder is the link's name");
    check(pickerHost::pathInStorage(L"c:\\users\\someone\\music\\Live 2020\\Set", links) == "Music/Live 2020/Set", "a folder within a link: the link's name and the parts below it");
    check(pickerHost::pathInStorage(L"D:\\Work\\notes\\a", links) == "Notes/a", "a link's path with a backslash at its end");
    check(pickerHost::pathInStorage(L"C:\\Users\\Someone\\Musical", links).empty(), "a folder beside a link's, its name beginning alike, is in none");
    check(pickerHost::pathInStorage(L"E:\\Other", links).empty(), "a folder in no link is in none");
    files::write(flags + L"\\pick-folder-Documents~Picked", "");
    r.id = 12;
    r.kind = MEGLER_PICK_FOLDER;
    r.types = "";
    r.initial = "Documents";
    check(pickerHost::thunk(nullptr, &r) && pickAnswer(12, done) && done.status == MEGLER_PICK_OK && done.names.size() == 1 && done.names[0] == "Documents/Picked" &&
              !files::exists(flags + L"\\pick-folder-Documents~Picked"),
          "pick-folder-Documents~Picked answers a folder's request with Documents/Picked, and goes");
    files::write(flags + L"\\pick-file-doc.pdf", "");
    r.id = 13;
    check(!pickerHost::thunk(nullptr, &r) && files::exists(flags + L"\\pick-file-doc.pdf"), "a pick-file- flag answers no folder's request");
    files::remove(flags + L"\\pick-file-doc.pdf");
    pickerHost::setFlagSource(L"");
}

/*
 * Graphics (shell/Graphics.h): which of Mesa's DLLs a package has and which of its files are Mesa's (what an app's package
 * leaves out while the app goes by ANGLE), the package's default, an app's choice from its own setting, Megler's and that
 * default, what its process starts with -- ANGLE, and why, where its package lacks Mesa -- and the record of which packages
 * were made with Mesa, which the Library tells a package to update by.
 */
void testGraphics() {
    printf("Graphics: ANGLE or Mesa's freedreno, chosen per app, and Mesa's DLLs in an app's package only while it goes by Mesa (shell/Graphics.cpp)\n");
    std::string missing;
    // Mesa's files, by name, and none of ANGLE's.
    check(graphics::isMesaFile(L"libgallium_wgl.dll") && graphics::isMesaFile(L"LIBEGL_MESA.DLL") && graphics::isMesaFile(L"libGLESv2_mesa.dll"),
          "Mesa's three DLLs are Mesa's, whatever their case");
    check(!graphics::isMesaFile(L"libEGL.dll") && !graphics::isMesaFile(L"libGLESv2.dll") && !graphics::isMesaFile(L"mozglue.dll") &&
              !graphics::isMesaFile(L"gles-default.txt"),
          "ANGLE's DLLs and the default's file are not");
    // Their licences' folder, which an app's package carries with them alone (AppPackage.cpp, collect), and no other.
    check(graphics::isMesaFolder(L"mesa-licenses") && graphics::isMesaFolder(L"Mesa-Licenses"), "mesa-licenses is Mesa's folder, whatever its case");
    check(!graphics::isMesaFolder(L"android") && !graphics::isMesaFolder(L"licenses") && !graphics::isMesaFolder(L"mesa"),
          "no other folder is");
    // In a package: none, two of three, all.
    for (const wchar_t* file : graphics::mesaFiles) files::remove(gInstall + L"\\" + file);
    bool has = graphics::hasMesaFiles(gInstall, &missing);
    check(!has && missing == "libgallium_wgl.dll, libGLESv2_mesa.dll, libEGL_mesa.dll", "a package without them: all three missing (" + missing + ")");
    files::write(gInstall + L"\\libgallium_wgl.dll", "MZ");
    files::write(gInstall + L"\\libEGL_mesa.dll", "MZ");
    has = graphics::hasMesaFiles(gInstall, &missing);
    check(!has && missing == "libGLESv2_mesa.dll", "two of three: the third missing (" + missing + ")");
    files::write(gInstall + L"\\libGLESv2_mesa.dll", "MZ");
    has = graphics::hasMesaFiles(gInstall, &missing);
    check(has && missing.empty() && !graphics::hasMesaFiles(L"", nullptr), "all three: Mesa is there");
    // The package's default.
    files::remove(gInstall + L"\\gles-default.txt");
    check(graphics::packageDefault(gInstall) == "angle", "no gles-default.txt: ANGLE");
    files::write(gInstall + L"\\gles-default.txt", "mesa\r\n");
    check(graphics::packageDefault(gInstall) == "mesa", "gles-default.txt of MEGLER_GLES=mesa: Mesa");
    files::write(gInstall + L"\\gles-default.txt", "angle\r\n");
    check(graphics::packageDefault(gInstall) == "angle", "gles-default.txt saying angle: ANGLE");
    files::remove(gInstall + L"\\gles-default.txt");
    // An app's choice: its own, else Megler's, else the default; Mesa only where it can be chosen.
    using opt = std::optional<std::string>;
    check(graphics::resolve(opt("mesa"), opt("angle"), "angle", true) == "mesa" && graphics::resolve(opt("angle"), opt("mesa"), "mesa", true) == "angle",
          "the app's own over Megler's");
    check(graphics::resolve(std::nullopt, opt("mesa"), "angle", true) == "mesa" && graphics::resolve(opt(""), opt("mesa"), "angle", true) == "mesa",
          "none of its own (or an empty one): Megler's");
    check(graphics::resolve(std::nullopt, std::nullopt, "mesa", true) == "mesa" && graphics::resolve(std::nullopt, opt(""), "angle", true) == "angle",
          "none at all: the package's default");
    check(graphics::resolve(opt("mesa"), opt("mesa"), "mesa", false) == "angle" && graphics::resolve(opt("vulkan"), std::nullopt, "angle", true) == "angle",
          "Mesa where it cannot be chosen, or a word of neither: ANGLE");
    // Through the settings' files, as an app's own package and Megler read them.
    files::makeDirectories(gShared);
    settings::load(gLocal, gShared, "");
    const std::string app = "org.megler.test.graphics";
    settings::setMegler(settings::gles, "angle");
    settings::setApp(app, settings::gles, std::string("mesa"));
    check(graphics::resolve(settings::app(app, settings::gles), settings::megler(settings::gles), "angle", true) == "mesa",
          "set to Mesa in its App Settings, Megler's ANGLE: Mesa");
    settings::setApp(app, settings::gles, std::nullopt);
    settings::setMegler(settings::gles, "mesa");
    check(graphics::resolve(settings::app(app, settings::gles), settings::megler(settings::gles), "angle", true) == "mesa",
          "As in Megler, Megler's Mesa: Mesa");
    settings::setMegler(settings::gles, "");
    // What its process starts with.
    graphics::Start start = graphics::atStart("mesa", true, "", true);
    check(start.gles == "mesa" && start.why.empty(), "set to Mesa, its package has it: Mesa, nothing to say");
    start = graphics::atStart("mesa", false, "libgallium_wgl.dll, libGLESv2_mesa.dll, libEGL_mesa.dll", true);
    check(start.gles == "angle" && start.why.find("made again") != std::string::npos && start.why.find("libgallium_wgl.dll") != std::string::npos,
          "set to Mesa, its own package made without it: ANGLE, and that its package is to be made again (" + start.why + ")");
    start = graphics::atStart("mesa", false, "libgallium_wgl.dll", false);
    check(start.gles == "angle" && !start.why.empty() && start.why.find("made again") == std::string::npos, "Megler's own package without it: ANGLE, said");
    start = graphics::atStart("angle", true, "", true);
    check(start.gles == "angle" && start.why.empty(), "ANGLE in a package with Mesa: ANGLE, nothing to say");
    // The record of the packages made, by full name.
    const std::string identity = "MeglerApp.org.megler.test.graphics.0123456789ab", a = identity + "_0.1.740.0_arm__7p434m16tbgc6",
                      b = identity + "_0.1.740.1_arm__7p434m16tbgc6";
    const std::wstring record = gShared + L"\\apks\\" + widen(identity) + L"\\graphics.txt";
    files::remove(record);
    check(!graphics::recordedMesa(gShared, identity, a), "no record: a package without Mesa (made before records, or by a Megler without it)");
    check(graphics::record(gShared, identity, a, true) && graphics::recordedMesa(gShared, identity, a) && files::exists(record),
          "made with Mesa, written down in apks\\<identity>\\graphics.txt");
    check(graphics::record(gShared, identity, b, false) && graphics::recordedMesa(gShared, identity, a) && !graphics::recordedMesa(gShared, identity, b),
          "the next package without it: each by its full name");
    check(graphics::record(gShared, identity, a, false) && !graphics::recordedMesa(gShared, identity, a), "a package made again with that name: the last counts");
    std::string text;
    check(files::read(record, text) && count(text, a + " ") == 1 && count(text, b + " ") == 1, "one line each");
    for (int i = 0; i < 20; i++) graphics::record(gShared, identity, identity + format("_0.1.741.%d_arm__7p434m16tbgc6", i), i % 2 == 0);
    check(files::read(record, text) && count(text, "\r\n") == 16 && count(text, a + " ") == 0 && count(text, b + " ") == 0 &&
              graphics::recordedMesa(gShared, identity, identity + "_0.1.741.18_arm__7p434m16tbgc6"),
          "the last 16 kept");
    check(!graphics::record(L"", identity, a, true) && !graphics::recordedMesa(L"", identity, a), "no shared folder: nothing written, nothing read");
    for (const wchar_t* file : graphics::mesaFiles) files::remove(gInstall + L"\\" + file);
}

/// The screen saver (shell/ScreenSaver.h): its delay as Megler's Settings keep it, the clock of the time without input that
/// shows it, and the mark's path -- within the room it has, from edge to edge at one speed, a new colour at each bounce,
/// over the whole screen in time rather than along a few lines, and still where it has no room.
void testScreenSaver() {
    using namespace screenSaver;
    printf("the screen saver (shell/ScreenSaver.h)\n");
    check(minutesOf("") == 2 && minutesOf("off") == 0 && minutesOf("1") == 1 && minutesOf("5") == 5 && minutesOf("10") == 10,
          "the delay: 2 minutes where nothing is set, off, 1, 5, 10");
    check(minutesOf("3") == 2 && minutesOf("Off") == 2 && minutesOf("10 ") == 2 && minutesOf("0") == 2, "anything else Settings do not offer: the default");
    bool roundTrip = true;
    for (const int m : choices) roundTrip = roundTrip && minutesOf(valueOf(m)) == m;
    check(roundTrip && valueOf(0) == "off", "each choice written and read back");
    // Through Megler's settings' file, as Settings write it and the saver reads it at every poll.
    files::makeDirectories(gShared);
    settings::load(gLocal, gShared, "");
    check(minutesOf(settings::get(settings::screenSaver, "")) == 2, "a Megler that never set it: 2 minutes");
    settings::setMegler(settings::screenSaver, valueOf(5));
    check(minutesOf(settings::get(settings::screenSaver, "")) == 5 && settings::meglerNow(settings::screenSaver).value_or("") == "5",
          "set to 5 minutes: read so at once, and in the file");
    settings::setMegler(settings::screenSaver, valueOf(0));
    check(minutesOf(settings::get(settings::screenSaver, "")) == 0, "set to off");
    // An app's own package goes by Megler's.
    settings::load(gLocal, gShared, "org.megler.test.saver");
    check(minutesOf(settings::get(settings::screenSaver, "")) == 0, "an app's own package: Megler's, off");
    settings::load(gLocal, gShared, "");
    settings::setMegler(settings::screenSaver, "");

    // The clock: a poll every 250 ms.
    {
        IdleClock clock;
        uint64_t ms = 1000000, shownAt = 0;
        for (; ms < 1000000 + 5 * 60000; ms += 250)
            if (clock.due(ms, true, 2)) {
                shownAt = ms;
                break;
            }
        check(shownAt == 1000000 + 2 * 60000, format("2 minutes without input: due at the poll 2 minutes after the first (%llu ms)",
                                                       (unsigned long long)(shownAt - 1000000)));
    }
    {
        // Polls every 250 ms from `from` until one is due (its time; 0: none by `to`).
        IdleClock clock;
        auto poll = [&clock](uint64_t from, uint64_t to, bool eligible, int minutes) -> uint64_t {
            for (uint64_t ms = from; ms <= to; ms += 250)
                if (clock.due(ms, eligible, minutes)) return ms;
            return 0;
        };
        check(!clock.due(5000, true, 1) && clock.since() == 5000, "the first poll starts the time, whenever it comes");
        check(poll(5250, 5000 + 60000, true, 1) == 5000 + 60000, "1 minute: due at the poll a minute after, not one before");
        clock.input(70000);
        check(poll(70000, 70000 + 120000, true, 1) == 70000 + 60000, "a touch starts it again");
        check(poll(200000, 200000 + 30000, false, 1) == 0 && poll(230250, 400000, true, 1) == 230000 + 60000,
              "a time not eligible (an app's window in front, the display not held, Megler not in front) counts as input");
        check(poll(400000, 400000 + 3600000, true, 0) == 0, "off: never, in an hour");
        check(!clock.due(399000, true, 1) && clock.since() == 399000, "a clock that went back: started again, not due");
        check(poll(399250, 420000, true, 1) == 0 && !clock.due(420000 + 300000, true, 1) && clock.since() == 720000 &&
                  poll(720250, 900000, true, 1) == 720000 + 60000,
              "Megler suspended in between (no poll for five minutes): the time starts again when it polls again, not due at once");
    }

    // The path, in a phone's room held upright (its 411 x 731 view pixels less a mark of 160 x 44) and on a PC's window.
    const double rooms[][2] = {{251, 687}, {640, 380}, {1, 500}};
    for (const auto& room : rooms) {
        Motion motion(0x5EED1234u + uint32_t(room[0]));
        motion.place(room[0], room[1]);
        bool inside = motion.x() >= 0 && motion.x() <= room[0] && motion.y() >= 0 && motion.y() <= room[1];
        bool onEdge = true, steady = true, recoloured = true, away = true, angled = true, chained = true;
        int corners = 0;
        bool cells[4][4] = {};
        double lastX = motion.x(), lastY = motion.y(), seconds = 0;
        for (int i = 0; i < 2000; ++i) {
            const int colourBefore = motion.colour();
            const Segment s = motion.next();
            chained = chained && s.fromX == lastX && s.fromY == lastY;
            lastX = s.toX;
            lastY = s.toY;
            seconds += s.seconds;
            inside = inside && s.toX >= 0 && s.toX <= room[0] && s.toY >= 0 && s.toY <= room[1];
            onEdge = onEdge && (s.hitX || s.hitY) && (!s.hitX || s.toX == 0 || s.toX == room[0]) && (!s.hitY || s.toY == 0 || s.toY == room[1]);
            const double distance = std::hypot(s.toX - s.fromX, s.toY - s.fromY);
            // (A corner is met within a hundredth of a pixel, the other edge then taken as met exactly.)
            steady = steady && s.seconds > 0 && std::fabs(distance - Motion::speed * s.seconds) < 0.02;
            // (The first stretch keeps the colour it was shown in; each after an edge has the next.)
            recoloured = recoloured && (i == 0) == (motion.colour() == colourBefore) && motion.colour() >= 0 && motion.colour() < colourCount;
            // Away from the edge it hit; at an angle of 30 to 60 degrees where it has room both ways.
            if (s.hitX) away = away && (s.toX == 0 ? motion.vx() > 0 : motion.vx() < 0);
            if (s.hitY) away = away && (s.toY == 0 ? motion.vy() > 0 : motion.vy() < 0);
            if (room[0] > 0 && room[1] > 0) {
                const double degrees = std::atan2(std::fabs(motion.vy()), std::fabs(motion.vx())) * 180 / 3.14159265358979323846;
                angled = angled && degrees >= Motion::minDegrees - 1e-9 && degrees <= Motion::maxDegrees + 1e-9;
            }
            if (s.hitX && s.hitY) corners++;
            // Where the mark has been: the room in a grid of 4 x 4, each cell crossed or not (at ten points of each stretch).
            for (int k = 0; k <= 10; ++k) {
                double x, y;
                Motion::at(s, s.seconds * k / 10, x, y);
                cells[std::min(3, int(4 * x / (room[0] + 1e-9)))][std::min(3, int(4 * y / (room[1] + 1e-9)))] = true;
            }
        }
        int crossed = 0;
        for (auto& column : cells)
            for (bool cell : column) crossed += cell;
        const std::string where = format("a room of %.0f x %.0f", room[0], room[1]);
        check(inside && chained, where + ": 2000 stretches, each from where the last ended, all within the room");
        check(onEdge && away, where + ": each ends on an edge, and the next goes away from it");
        check(steady && recoloured, where + format(": one speed, %.0f view pixels a second, and another colour at every bounce (%d bounces, %.0f minutes, %d corners)",
                                                    Motion::speed, motion.bounces(), seconds / 60, corners));
        check(angled, where + ": every new angle between 30 and 60 degrees");
        check(crossed == 16, where + format(": over the whole room in time, %d of its 16 parts crossed", crossed));
    }
    {
        Motion motion(7);
        motion.place(0, 300);
        const Segment s = motion.next();
        check(s.fromX == 0 && s.toX == 0 && s.seconds > 0 && (s.toY == 0 || s.toY == 300), "no room across: up and down alone");
        motion.place(0, 0);
        const Segment none = motion.next();
        check(none.seconds == 0 && none.toX == 0 && none.toY == 0, "no room at all (a window smaller than the mark): it stays, nothing to animate");
        motion.place(400, 300);
        motion.next();
        motion.resize(200, 100, 350, 250);
        check(motion.x() == 200 && motion.y() == 100 && motion.vx() < 0 && motion.vy() < 0, "the room made smaller: kept within it, going away from the edges it lies on");
        const Segment after = motion.next();
        check(after.fromX == 200 && after.fromY == 100 && after.seconds > 0 && after.toX >= 0 && after.toY >= 0, "and on from there");
        double x, y;
        Motion::at(after, after.seconds / 2, x, y);
        check(std::fabs(x - (after.fromX + after.toX) / 2) < 1e-9 && std::fabs(y - (after.fromY + after.toY) / 2) < 1e-9, "half way along a stretch at half its time");
    }
}

/// Update All by itself after Megler updated itself (shell/AfterUpdate.h): started at the first start of a new version that
/// finds apps to update, once for it, again after a start that was closed in the middle; waiting for the battery and for an
/// app that runs in Megler, saying so; never before the apps' packages are listed and the library read, nor while other
/// installs go on, nor in an app's own package.
void testAfterUpdate() {
    using namespace afterUpdate;
    printf("Update All by itself after an update (shell/AfterUpdate.h)\n");
    const std::string v = "0.1.0.770";
    check(read("", v) == Record::none && read("0.1.0.769 done\r\n", v) == Record::none && read("0.1.0.7700 done\r\n", v) == Record::none,
          "no record, or another version's: none");
    check(read(write(v, Record::begun), v) == Record::begun && read(write(v, Record::done), v) == Record::done, "begun and done, written and read back");
    Facts f;
    f.ready = true;
    f.outdated = 62;
    f.batteryPercent = 80;
    f.discharging = true;
    check(decide(f).step == Step::start, "the first start of a new version with 62 apps made by another Megler: Update All now");
    Facts g = f;
    g.record = Record::begun;
    check(decide(g).step == Step::start, "begun by a start that was closed in the middle: on again");
    g.record = Record::done;
    check(decide(g).step == Step::none, "done for this version: never again, whatever is outdated (a Graphics changed since is the user's)");
    g = f;
    g.ready = false;
    check(decide(g).step == Step::none, "before the list of the apps' packages and every APK read: nothing, which are outdated is not known");
    check(known(true, true, false, true), "the list of the apps' packages in place, no problem, every APK read: which are outdated is known");
    check(!known(true, false, false, true),
          "the lister answered but its list not in place yet (0.1.0.890 on the HP: done 156 ms after the answer, no app updated): not known");
    check(!known(false, false, false, true) && !known(true, true, true, true) && !known(true, true, false, false),
          "no answer, a problem, or an APK not read: not known");
    g = f;
    g.outdated = 0;
    check(decide(g).step == Step::done, "nothing to update with this version (or updated by hand already): done for it");
    g.singleApp = true;
    g.outdated = 5;
    check(decide(g).step == Step::none, "an app's own package: nothing");
    g = f;
    g.working = true;
    check(decide(g).step == Step::none && decide(g).why.empty(), "other installs going on (Google Play's, Android Settings'): it waits, nothing said");
    g = f;
    g.placePutOff = true;
    check(decide(g).step == Step::none, "where the apps are kept put off: not asked again by it");
    g = f;
    g.batteryPercent = 15;
    Decision d = decide(g);
    check(d.step == Step::wait && d.why.find("15%") != std::string::npos && d.why.find("62 of the apps") != std::string::npos,
          "the battery at 15% on battery: it waits, and says so (" + d.why + ")");
    g.discharging = false;
    check(decide(g).step == Step::start, "the same battery charging: Update All");
    g.batteryPercent = -1;
    g.discharging = true;
    check(decide(g).step == Step::start, "no battery Windows tells of (a PC): Update All");
    g = f;
    g.appRunning = true;
    d = decide(g);
    check(d.step == Step::wait && d.why.find("closed") != std::string::npos, "an app running in Megler: it waits for it to be closed, and says so");
    g.outdated = 1;
    check(decide(g).why.rfind("An app on the phone is", 0) == 0, "one app: said so");
    // Its own run.
    g = f;
    g.record = Record::begun;
    g.started = true;
    check(decide(g).step == Step::none, "started this run, its installs not seen yet: waits for them");
    g.working = true;
    g.seenWorking = true;
    check(decide(g).step == Step::none, "its installs going on: nothing");
    g.working = false;
    g.outdated = 3;
    check(decide(g).step == Step::done, "its installs ended, three refused: done all the same, not started again");

    // Only the listed apps (2026-12-14): the switch, the testers' list, and which apps it comes to.
    check(scopeOf("", false) == Scope::all, "not chosen and no list: all apps (a release's way)");
    check(scopeOf("", true) == Scope::listed, "not chosen and the list on the phone: only the listed ones");
    check(scopeOf("all", true) == Scope::all, "all chosen in Settings: all, the list there or not");
    check(scopeOf("listed", false) == Scope::listed, "only the listed ones chosen: so, with no list too");
    check(scopeOf("something", false) == Scope::all && scopeOf("something", true) == Scope::listed, "a value of no meaning: as not chosen");
    const std::vector<std::string> list =
        parseList("\xEF\xBB\xBF" "com.zhiliaoapp.musically.go\r\n  org.telegram.messenger  \r\n\r\n# a comment\r\n"
                  "com.instagram.lite # the one we test\nnot a package\n1com.bad\ncom..bad\ncom.bad.\nsingle\n"
                  "org.telegram.messenger\ncom.google.android.gms");
    check(list == std::vector<std::string>({"com.google.android.gms", "com.instagram.lite", "com.zhiliaoapp.musically.go", "org.telegram.messenger"}),
          "the list read: a package a line, BOM, CR LF, spaces, comments and lines that name no package passed over, each once, sorted");
    check(parseList("").empty() && parseList("\r\n# nothing\r\n").empty(), "an empty list names nothing");
    check(packageName("com.a_b.c2") && !packageName("com") && !packageName("com.2a") && !packageName("com.a-b"), "a package's name: dotted parts, each a letter first");
    const std::vector<std::pair<std::string, std::string>> outdated = {
        {"apk1", "com.instagram.lite"}, {"apk2", "com.spotify.music"}, {"apk3", "org.telegram.messenger"}, {"apk4", "com.whatsapp"}};
    check(pick(outdated, Scope::all, list) == std::vector<std::string>({"apk1", "apk2", "apk3", "apk4"}), "all: every outdated app");
    check(pick(outdated, Scope::listed, list) == std::vector<std::string>({"apk1", "apk3"}),
          "listed: the outdated apps the list names (Instagram Lite, Telegram), not Spotify and WhatsApp; a listed app not outdated is not either");
    check(pick(outdated, Scope::listed, {}).empty(), "listed with no list: none");
    g = f;
    g.scope = Scope::listed;
    g.outdated = unsigned(pick(outdated, Scope::listed, list).size());
    check(decide(g).step == Step::start, "listed, two of the outdated apps listed: they start now");
    g.outdated = 0;
    check(decide(g).step == Step::done, "listed, none of the outdated apps listed (or no list): done for this version, nothing updated by itself");
    g.outdated = 2;
    g.batteryPercent = 15;
    d = decide(g);
    check(d.step == Step::wait && d.why.find("2 of the listed apps") != std::string::npos && d.why.find("15%") != std::string::npos,
          "listed, the battery at 15%: waits, saying the listed apps (" + d.why + ")");
    g.batteryPercent = 80;
    g.appRunning = true;
    g.outdated = 1;
    d = decide(g);
    check(d.step == Step::wait && d.why.rfind("A listed app is", 0) == 0 && d.why.find("closed") != std::string::npos, "listed, an app running: one listed app waits for it");
}

/// The phone's network as the core is told of it (player/NetworkState.cpp), from Windows' profiles; then this PC's.
/*
 * An app's own package that ends to be started again where Windows restarts no package (shell/Relaunch.h): its process holds
 * relaunch\<package> of the shared folder, shared with no one, until it ends, and Megler waits for that before it starts the
 * app again. Viber restarted its process at every start (0.1.0.758), on a Windows 10 Mobile whose API has no
 * RequestRestartAsync.
 */
/// The Probe's TPM step, its Windows Runtime half (shell/TpmHello.h), as the Probe runs it without the flag probe-tpm-hello:
/// every line is a "tpm-winrt:" one, the system id's source is asked (the id never written), and no Windows Hello key is
/// made -- the dialog is never shown, the step says it did not ask. And the names of a device's own certificates lose what
/// could tell one device from another.
/// Megler kept running out of sight (shell/ExtendedExecution.h): the session's choice, and the time a work took.
void testExtendedExecution() {
    namespace ee = extendedExecution;
    printf("Megler kept running out of sight (shell/ExtendedExecution.h)\n");
    ee::Facts f;
    check(ee::plan(f).ask == ee::Kind::none && !ee::plan(f).letGo, "no one wants a session, none held: nothing");
    f.work = true;
    check(ee::plan(f).ask == ee::Kind::unconstrained && !ee::plan(f).letGo, "Update All begins, Megler shown: the unconstrained session asked for");
    f.visible = false;
    check(ee::plan(f).ask == ee::Kind::unconstrained, "... and begun with Megler out of sight: asked for all the same (Windows says whether)");
    f.visible = true;
    f.unconstrainedUsable = false;
    check(ee::plan(f).ask == ee::Kind::ordinary, "the unconstrained one not to be had (not granted, denied, the flag): the ordinary one");
    f = ee::Facts();
    f.checks = true;
    check(ee::plan(f).ask == ee::Kind::unconstrained, "an auto run's checks: the unconstrained one too");
    f = ee::Facts();
    f.app = true;
    check(ee::plan(f).ask == ee::Kind::ordinary, "a Java app's Keeps Running alone: the ordinary one, as before");
    f.held = ee::Kind::ordinary;
    check(ee::plan(f).ask == ee::Kind::none && !ee::plan(f).letGo, "... held: nothing more");
    f.work = true;
    check(ee::plan(f).letGo && ee::plan(f).ask == ee::Kind::unconstrained, "Update All begins while the app's ordinary one is held, Megler shown: changed for the unconstrained one");
    f.visible = false;
    check(!ee::plan(f).letGo && ee::plan(f).ask == ee::Kind::none, "... Megler out of sight: the ordinary one kept (between the two a hidden Megler would be suspended)");
    f = ee::Facts();
    f.app = true;
    f.held = ee::Kind::unconstrained;
    f.visible = false;
    check(!ee::plan(f).letGo && ee::plan(f).ask == ee::Kind::none, "the work over, the app still wanting one, out of sight: the unconstrained one kept");
    f.visible = true;
    check(ee::plan(f).letGo && ee::plan(f).ask == ee::Kind::ordinary, "... shown again: changed for the ordinary one");
    f = ee::Facts();
    f.held = ee::Kind::unconstrained;
    check(ee::plan(f).letGo && ee::plan(f).ask == ee::Kind::none, "no one wants it any more: let go of");
    f = ee::Facts();
    f.work = true;
    f.refused = true;
    check(!ee::plan(f).letGo && ee::plan(f).ask == ee::Kind::none, "denied or taken back since Megler was last shown: not asked again until it is shown");
    f.refused = false;
    check(ee::plan(f).ask == ee::Kind::unconstrained, "... shown again: asked again");

    // Minimized during Update All on 0.1.0.947: out of sight at 1 s, suspended at 2 s, resumed and shown at 12 min 45 s.
    ee::Ledger l;
    const ee::Span s = ee::Span::from(l, 1000);
    check(!s.interrupted(l) && s.awakeMs(l, 1000) == 0, "a work begun: not interrupted, no time yet");
    l.setHidden(true, 2000);
    l.setSuspended(true, 3000);
    check(s.interrupted(l), "suspended: interrupted");
    check(s.awakeMs(l, 700000) == 2000, "while suspended, the time Megler ran stays where it was (Megler's threads let go before its Resuming is heard)");
    l.setSuspended(false, 765000);
    l.setHidden(false, 766000);
    check(s.totalMs(767000) == 766000 && s.suspendedMs(l, 767000) == 762000 && s.awakeMs(l, 767000) == 4000 && s.hiddenMs(l, 767000) == 764000,
          "resumed and shown: 766 s in all, 762 suspended, 4 s run, 764 out of sight");
    check(s.suspensions(l) == 1 && s.revocations(l) == 0, "one suspension, no session taken back");
    const std::string line = ee::spanLine("Update All, 12 jobs", s, l, 767000);
    check(line == "background: Update All, 12 jobs is over after 12.8 min, 12.7 min of it with Megler out of sight (minimized or the screen off), "
                  "12.7 min of that suspended (1 suspension)",
          "the line at its end: " + line);
    l.revocations++;
    check(ee::spanLine("Update All, 12 jobs", s, l, 767000).find("; Windows took the extended execution session back once") != std::string::npos,
          "a session taken back meanwhile is said");
    const ee::Span later = ee::Span::from(l, 767000);
    check(!later.interrupted(l) && ee::spanLine("the installs, 1 job", later, l, 770000) == "background: the installs, 1 job is over after 3.0 s: Megler was shown all along",
          "a work while Megler was shown: \"shown all along\"");
    l.setHidden(true, 771000);
    const ee::Span hidden = ee::Span::from(l, 772000);
    check(ee::spanLine("x", hidden, l, 782000) == "background: x is over after 10.0 s, 10.0 s of it with Megler out of sight (minimized or the screen off), never suspended",
          "begun out of sight, never suspended: " + ee::spanLine("x", hidden, l, 782000));
}

void testTpmHello() {
    printf("the Probe's TPM step through the Windows Runtime, without its flag\n");
    std::vector<std::string> lines;
    tpmHello::probe(
        [&lines](const std::string& line) {
            lines.push_back(line);
            printf("    %s\n", line.c_str());
        },
        false);
    bool prefixed = !lines.empty(), asked = false, made = false, notAsked = false, noKeys = false;
    for (const std::string& line : lines) {
        prefixed = prefixed && line.rfind("tpm-winrt: ", 0) == 0;
        asked = asked || line.find("SystemIdentification.GetSystemIdForPublisher") != std::string::npos;
        made = made || line.find("RequestCreateAsync (") != std::string::npos || line.find("the flag probe-tpm-hello:") != std::string::npos;
        notAsked = notAsked || line.find("not asked; the flag probe-tpm-hello asks") != std::string::npos;
        noKeys = noKeys || line.find("NO keys of Windows Hello's") != std::string::npos || line.find("tpm-winrt: KeyCredentialManager: 0x") == 0;
    }
    check(prefixed, "every line of the step is a tpm-winrt: line");
    check(asked, "the system id's source is asked");
    check(!made, "no Windows Hello key is made without the flag: no dialog");
    check(notAsked || noKeys, "the step says it did not ask for a Windows Hello key (or that there are none to ask for)");
    const std::string keyId = tpmHello::scrubbed("CN=EUS-NTC-KEYID-1A2B3C4D5E6F7A8B9C0D1E2F, serialNumber=Zm9vYmFyYmF6MTIzNDU2Nzg5MA==");
    check(keyId == "CN=EUS-NTC-KEYID-<id left out>, serialNumber=<id left out>", "a long hex run and a base64 run left out: " + keyId);
    check(tpmHello::scrubbed("CN=Nuvoton TPM Root CA 2010, O=Nuvoton Technology Corporation, C=TW") ==
              "CN=Nuvoton TPM Root CA 2010, O=Nuvoton Technology Corporation, C=TW",
          "a maker's name left as it is");
}

void testRelaunch(const std::wstring& root) {
    const std::wstring shared = root + L"\\relaunch-shared";
    files::makeDirectories(shared);
    check(relaunch::holdFile(shared, "com.viber.voip") == shared + L"\\relaunch\\com.viber.voip", "relaunch: the file of a package is the shared folder's relaunch\\<package>");
    check(relaunch::holdFile(shared, "..\\x").empty() && relaunch::holdFile(shared, "a/b").empty() && relaunch::holdFile(shared, "").empty() &&
              relaunch::holdFile(L"", "com.viber.voip").empty(),
          "relaunch: a name that is no package's, or no shared folder, has no file");
    check(relaunch::waitForEnd(shared, "com.example.none", 100), "relaunch: a package that holds no file has ended");
    void* held = relaunch::hold(shared, "com.viber.voip");
    check(held != nullptr && files::exists(shared + L"\\relaunch\\com.viber.voip"), "relaunch: the ending process holds its file");
    check(relaunch::hold(shared, "com.viber.voip") == nullptr, "relaunch: held, the file is shared with no one");
    const ULONGLONG before = GetTickCount64();
    check(!relaunch::waitForEnd(shared, "com.viber.voip", 300) && GetTickCount64() - before >= 280,
          "relaunch: while the file is held, the wait is not over (at its end, 300 ms)");
    // Let go of (as at the process's end) while Megler waits: the wait is over within its next look.
    std::thread ending([held] {
        Sleep(200);
        relaunch::release(held);
    });
    const ULONGLONG waited = GetTickCount64();
    const bool over = relaunch::waitForEnd(shared, "com.viber.voip", 5000);
    const ULONGLONG took = GetTickCount64() - waited;
    ending.join();
    check(over && took >= 150 && took < 2000, format("relaunch: let go of, the wait is over (in %llu ms)", took));
    check(!files::exists(shared + L"\\relaunch\\com.viber.voip"), "relaunch: the file is removed once the wait is over");
    check(relaunch::hold(L"", "com.viber.voip") == nullptr && relaunch::hold(shared, "a\\b") == nullptr, "relaunch: no file is held for no shared folder or no package");
}

/*
 * Windows' volume, which Android's media volume is (player/WindowsVolume.h). The phone's volumes come as its audio policy
 * service publishes them, 32 bytes: three floats -- the ringer's and notifications', the call's, Media + apps' -- and a
 * word; anything else is not taken for them. A phone follows its Media + apps volume, never its endpoint volume, which
 * there is the call's and refuses every change; a PC its default output's endpoint volume. Then this PC's endpoint volume,
 * asked once, nothing set.
 */
void testWindowsVolume() {
    namespace wv = windowsVolume;
    printf("Windows' volume, Android's media volume (player/WindowsVolume.h)\n");
    uint8_t state[32] = {};
    const float three[3] = {0.53f, 0.6f, 0.73f};
    memcpy(state, three, sizeof(three));
    state[16] = 1;
    const wv::PhoneVolumes v = wv::decodePhone(state, sizeof(state));
    check(v.valid && v.ringer == 0.53f && v.call == 0.6f && v.media == 0.73f && v.context == 1,
          format("the phone's volumes read: ringer %.2f, call %.2f, Media + apps %.2f, word %u", double(v.ringer), double(v.call), double(v.media), unsigned(v.context)));
    check(!wv::decodePhone(state, 31).valid && !wv::decodePhone(state, 64).valid && !wv::decodePhone(nullptr, 32).valid,
          "state of another size, or none: not the phone's volumes");
    const float odd[3] = {0.5f, std::nanf(""), 0.5f}, over[3] = {0.5f, 0.5f, 2.0f}, edge[3] = {1.0005f, -0.0005f, 0.25f};
    memcpy(state, odd, sizeof(odd));
    check(!wv::decodePhone(state, sizeof(state)).valid, "a volume that is no number: not the phone's volumes");
    memcpy(state, over, sizeof(over));
    check(!wv::decodePhone(state, sizeof(state)).valid, "a volume of 2: not the phone's volumes");
    memcpy(state, edge, sizeof(edge));
    const wv::PhoneVolumes n = wv::decodePhone(state, sizeof(state));
    check(n.valid && n.ringer == 1 && n.call == 0 && n.media == 0.25f, "a hair over 1 or under 0 (the float's rounding): 1 and 0");

    check(wv::choose(true, true, true) == wv::Source::phone && wv::choose(true, false, true) == wv::Source::phone,
          "a phone whose volumes read: its Media + apps volume followed");
    check(wv::choose(true, true, false) == wv::Source::none && wv::choose(true, false, false) == wv::Source::none,
          "a phone whose volumes do not read: nothing followed, not its endpoint volume (the call's) even where it reads");
    check(wv::choose(false, true, false) == wv::Source::endpoint && wv::choose(false, true, true) == wv::Source::endpoint,
          "a PC: its default output's endpoint volume");
    check(wv::choose(false, false, true) == wv::Source::none && wv::choose(false, false, false) == wv::Source::none,
          "a PC whose endpoint volume is refused: nothing followed");

    check(wv::step(0) == 0 && wv::step(-1) == 0 && wv::step(std::nanf("")) == 0 && wv::step(1) == 15 && wv::step(1.5f) == 15,
          "Android's steps: silence and below 0; the highest and above");
    check(wv::step(0.4f) == 6 && wv::step(0.6f) == 9 && wv::step(0.8f) == 12 && wv::step(0.5f) == 8 && wv::step(0.94f) == 14 && wv::step(0.03f) == 0 &&
              wv::step(0.04f) == 1,
          format("Android's steps between: 0.4 %d, 0.6 %d, 0.8 %d, 0.5 %d, 0.94 %d, 0.03 %d, 0.04 %d", wv::step(0.4f), wv::step(0.6f), wv::step(0.8f),
                 wv::step(0.5f), wv::step(0.94f), wv::step(0.03f), wv::step(0.04f)));
    wv::Reading a, b;
    b.level = 0.5f;
    b.muted = true;
    check(a == b, "not followed is not followed, whatever else it says");
    a.followed = b.followed = true;
    check(a != b, "followed: the level and the mute count");
    b.level = 0;
    b.muted = false;
    check(a == b, "... the same again is no news");

    const ULONGLONG began = GetTickCount64();
    const std::vector<std::string> lines = wv::probeEndpoint();
    const ULONGLONG took = GetTickCount64() - began;
    for (const std::string& line : lines) printf("    %s\n", line.c_str());
    check(!lines.empty() && (lines[0].rfind("activation ", 0) == 0 || lines[0].rfind("no default output", 0) == 0) && took < 15000,
          format("this PC's endpoint volume asked, nothing set, in %llu ms", took));
}

void testNetwork() {
    using networkState::Profile;
    auto profile = [](int level, bool wlan, bool wwan, int cost) {
        Profile p;
        p.present = true;
        p.level = level;
        p.wlan = wlan;
        p.wwan = wwan;
        p.cost = cost;
        return p;
    };
    auto is = [](const megler_network& n, int access, int transport, bool metered, bool roaming) {
        return n.access == access && n.transport == transport && n.metered == metered && n.roaming == roaming;
    };
    const Profile none;
    check(is(networkState::describe(profile(3, true, false, 1), none), MEGLER_NETWORK_INTERNET, MEGLER_NETWORK_WIFI, false, false),
          "a Wi-Fi profile that reaches the Internet, unrestricted: the Internet over Wi-Fi, not metered");
    check(is(networkState::describe(profile(2, true, false, 0), none), MEGLER_NETWORK_CONSTRAINED, MEGLER_NETWORK_WIFI, false, false),
          "constrained Internet access (a captive portal), its cost unknown: behind a portal, a Wi-Fi network not metered");
    check(is(networkState::describe(profile(3, false, true, 0), none), MEGLER_NETWORK_INTERNET, MEGLER_NETWORK_CELLULAR, true, false),
          "a cellular profile whose cost Windows does not say: metered, as Android takes one");
    check(is(networkState::describe(profile(3, false, true, 1), none), MEGLER_NETWORK_INTERNET, MEGLER_NETWORK_CELLULAR, false, false),
          "a cellular profile Windows says is unrestricted: not metered");
    check(is(networkState::describe(profile(3, true, false, 3), none), MEGLER_NETWORK_INTERNET, MEGLER_NETWORK_WIFI, true, false) &&
              is(networkState::describe(profile(3, true, false, 2), none), MEGLER_NETWORK_INTERNET, MEGLER_NETWORK_WIFI, true, false),
          "a Wi-Fi network of a variable or a fixed cost (a phone's hotspot): metered");
    Profile roaming = profile(3, false, true, 1), over = profile(3, true, false, 1);
    roaming.roaming = true;
    over.overDataLimit = true;
    check(is(networkState::describe(roaming, none), MEGLER_NETWORK_INTERNET, MEGLER_NETWORK_CELLULAR, true, true) &&
              is(networkState::describe(over, none), MEGLER_NETWORK_INTERNET, MEGLER_NETWORK_WIFI, true, false),
          "roaming, or over its data limit: metered");
    check(is(networkState::describe(profile(3, false, false, 1), none), MEGLER_NETWORK_INTERNET, MEGLER_NETWORK_ETHERNET, false, false),
          "neither WLAN nor WWAN (a PC's cable): Ethernet");
    check(is(networkState::describe(none, profile(1, true, false, 1)), MEGLER_NETWORK_LOCAL, MEGLER_NETWORK_WIFI, false, false) &&
              is(networkState::describe(profile(0, true, false, 1), profile(1, true, false, 1)), MEGLER_NETWORK_LOCAL, MEGLER_NETWORK_WIFI, false, false),
          "no Internet profile (or one that reaches nothing) and a Wi-Fi network that reaches the local network: that one, the local network alone");
    check(networkState::describe(none, none).access == MEGLER_NETWORK_NONE && networkState::describe(profile(0, true, false, 1), none).access == MEGLER_NETWORK_NONE,
          "no profile that reaches anything: no network");
    check(networkState::line(networkState::describe(profile(3, true, false, 1), none)) == "the Internet over Wi-Fi, not metered" &&
              networkState::line(networkState::describe(roaming, none)) == "the Internet over the cellular network, metered, roaming" &&
              networkState::line(networkState::describe(profile(2, true, false, 1), none)) == "the Internet behind a captive portal over Wi-Fi, not metered" &&
              networkState::line(networkState::describe(none, none)) == "no network",
          "the log's words");
    // This PC's network, as Windows says it: told to the core once by the first watch, said in the log; a second watch tells nothing.
    megler_network pc = {};
    const bool known = networkState::now(pc);
    check(known && pc.access >= MEGLER_NETWORK_NONE && pc.access <= MEGLER_NETWORK_INTERNET && pc.transport >= MEGLER_NETWORK_WIFI &&
              pc.transport <= MEGLER_NETWORK_ETHERNET,
          "Windows says this PC's network: " + (known ? networkState::line(pc) : std::string("nothing")));
    networkState::watch();
    networkState::watch();
    size_t told;
    megler_network first = {};
    {
        std::lock_guard<std::mutex> lock(gNetworkMutex);
        told = gNetworksTold.size();
        if (told) first = gNetworksTold[0];
    }
    check(told == 1 && networkState::line(first) == networkState::line(pc) && count(writtenLog(), "network: " + networkState::line(pc)) == 1,
          format("watched: the core told once (%u times), and the log says it", unsigned(told)));
    networkState::tell();
    {
        std::lock_guard<std::mutex> lock(gNetworkMutex);
        told = gNetworksTold.size();
    }
    check(told == 1, "told again with nothing changed: the core hears nothing");
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        printf("usage: mg_shell_tests <scratch folder>\n");
        return 2;
    }
    if (std::wstring(argv[1]) == L"--delta") return deltaMain(argc, argv);
    const std::wstring root = argv[1];
    files::removeTree(root);
    gLocal = root + L"\\LocalState";
    gInstall = root + L"\\package";
    gShared = root + L"\\shared";
    if (!files::makeDirectories(gLocal) || !files::makeDirectories(gInstall)) {
        printf("the scratch folder could not be made (error %lu)\n", GetLastError());
        return 2;
    }
    shellLog::initialize(gLocal);
    // (The texts these tests read are English's, whatever this PC's language: shell/Text.h.)
    i18n::setLanguage("en");
    printf("the shell's start and copies (shell/Files.cpp, ShellLog.cpp, Startup.cpp, BundledApks.cpp, Placement.cpp, SharedApks.cpp)\n");
    testPaths(root);
    testPlacement(root);
    testMissing(root);
    testFiles(root);
    testLog();
    testStartup();
    testBundled();
    testSharedApks(root);
    testPackageVersions();
    testOwnUpdate();
    testHttpRange(root);
    testOwnDelta(root);
    testTreeSize(root);
    testPermissions();
    testPicker(root);
    testGraphics();
    testScreenSaver();
    testAfterUpdate();
    testExtendedExecution();
    testWindowsVolume();
    testNetwork();
    testRelaunch(root);
    testTpmHello();
    shellLog::flush();
    printf("shell: %d checks, %d failed\n", gChecks, gFailed);
    return gFailed ? 1 : 0;
}
