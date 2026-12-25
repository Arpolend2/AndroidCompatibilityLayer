#include "pch.h"

#include "shell/CardProbe.h"

#include "shell/AppPackage.h"
#include "shell/Files.h"
#include "shell/PicturesDiag.h"
#include "shell/Platform.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include <winrt/Windows.Management.Deployment.h>

#include <atomic>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

// (The desktop's: an app's headers leave them out, the phone's kernelbase has them. Found at run time, as WifiHost does.)
extern "C" __declspec(dllimport) HMODULE WINAPI GetModuleHandleW(LPCWSTR moduleName);

#ifndef IO_REPARSE_TAG_MOUNT_POINT
#define IO_REPARSE_TAG_MOUNT_POINT 0xA0000003L
#endif
// CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 41, METHOD_BUFFERED, FILE_SPECIAL_ACCESS), winioctl.h's desktop part.
constexpr DWORD kSetReparsePoint = 0x000900A4;
#ifndef SYMBOLIC_LINK_FLAG_DIRECTORY
#define SYMBOLIC_LINK_FLAG_DIRECTORY 0x1
#endif
#ifndef SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
#define SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE 0x2
#endif

using namespace winrt;
using namespace winrt::Windows::Storage;

namespace megler::app::cardProbe {
namespace {

std::atomic<bool> gStarted{false};

/// The probe folder's name at a drive's root, and the file Megler writes there for every reader after it. An .apk: the
/// broker shows Megler only the file types its manifest declares (Package.appxmanifest: .apk, .apks, .xapk, .apkm).
const wchar_t* const kFolder = L"Megler-probe";
const wchar_t* const kFile = L"probe.apk";

/// "card probe: <step>: ok" or "...: failed (error N)": `error` 0 is ok.
void say(const std::string& step, DWORD error, const std::string& more = std::string()) {
    std::string line = "card probe: " + step + ": " + (error == 0 ? std::string("ok") : format("failed (error %lu)", unsigned long(error)));
    if (!more.empty()) line += "; " + more;
    shellLog::write(line);
}

/// The same for a Windows Runtime call: its HRESULT, and Windows's words.
void sayHresult(const std::string& step, const hresult_error& e) {
    shellLog::write("card probe: " + step + ": " + format("failed (error 0x%08x) ", unsigned(e.code())) + narrow(e.message()).substr(0, 120));
}

/// A plain open of `path` (CreateFile2), `flags` its FILE_FLAG_*s; the handle or INVALID_HANDLE_VALUE with GetLastError.
HANDLE openPath(const std::wstring& path, DWORD access, DWORD disposition, DWORD flags = 0) {
    CREATEFILE2_EXTENDED_PARAMETERS params = {};
    params.dwSize = sizeof(params);
    params.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
    params.dwFileFlags = flags;
    return CreateFile2(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, disposition, &params);
}

/// `data` written into `path`, made anew: 0, or the error.
DWORD writeFile(const std::wstring& path, const std::string& data) {
    const HANDLE h = openPath(path, GENERIC_WRITE, CREATE_ALWAYS);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    DWORD written = 0, error = 0;
    if (!WriteFile(h, data.data(), DWORD(data.size()), &written, nullptr)) error = GetLastError();
    else if (written != data.size()) error = ERROR_WRITE_FAULT;
    if (!error && !FlushFileBuffers(h)) error = GetLastError();
    CloseHandle(h);
    return error;
}

/// `path` read whole into `out` (a probe's file is small: 64 KB at most): 0, or the error.
DWORD readFile(const std::wstring& path, std::string& out) {
    out.clear();
    const HANDLE h = openPath(path, GENERIC_READ, OPEN_EXISTING);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    char buffer[65536];
    DWORD got = 0, error = 0;
    if (!ReadFile(h, buffer, sizeof(buffer), &got, nullptr)) error = GetLastError();
    else out.assign(buffer, got);
    CloseHandle(h);
    return error;
}

/// Read `path` and compare it with `expected` ("" takes whatever is there): 0, the error, or ERROR_INVALID_DATA where it
/// reads otherwise.
DWORD readBack(const std::wstring& path, const std::string& expected, std::string* got = nullptr) {
    std::string text;
    const DWORD error = readFile(path, text);
    if (got) *got = text;
    if (error) return error;
    if (!expected.empty() && text != expected) return ERROR_INVALID_DATA;
    return 0;
}

/// Where `path` (a link) leads, as Windows ends it: GetFinalPathNameByHandle of the folder opened through it.
DWORD finalPath(const std::wstring& path, std::wstring& out) {
    out.clear();
    const HANDLE h = openPath(path, FILE_READ_ATTRIBUTES, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    wchar_t buffer[1024];
    const DWORD n = GetFinalPathNameByHandleW(h, buffer, DWORD(std::size(buffer)), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    const DWORD error = (n == 0 || n >= std::size(buffer)) ? (GetLastError() ? GetLastError() : ERROR_INSUFFICIENT_BUFFER) : 0;
    if (!error) out.assign(buffer, n);
    CloseHandle(h);
    return error;
}

/// The names in `folder` (FindFirstFileEx), or the error in `error`.
std::vector<std::wstring> listFolder(const std::wstring& folder, DWORD& error) {
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW data;
    const HANDLE find = FindFirstFileExW((folder + L"\\*").c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, 0);
    error = 0;
    if (find == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        return names;
    }
    do {
        if (wcscmp(data.cFileName, L".") != 0 && wcscmp(data.cFileName, L"..") != 0) names.push_back(data.cFileName);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return names;
}

std::string joined(const std::vector<std::wstring>& names) {
    std::string out;
    for (const auto& n : names) out += (out.empty() ? "" : ", ") + narrow(n);
    return out.empty() ? std::string("nothing") : out;
}

template <typename Fn>
Fn kernelFunction(const char* name) {
    HMODULE kernel = GetModuleHandleW(L"kernelbase.dll");
    void* fn = kernel ? reinterpret_cast<void*>(GetProcAddress(kernel, name)) : nullptr;
    if (!fn) {
        kernel = GetModuleHandleW(L"kernel32.dll");
        fn = kernel ? reinterpret_cast<void*>(GetProcAddress(kernel, name)) : nullptr;
    }
    return reinterpret_cast<Fn>(fn);
}

const char* driveTypeName(UINT type) {
    switch (type) {
    case DRIVE_REMOVABLE: return "removable";
    case DRIVE_FIXED: return "fixed";
    case DRIVE_REMOTE: return "remote";
    case DRIVE_CDROM: return "optical";
    case DRIVE_RAMDISK: return "RAM disk";
    case DRIVE_NO_ROOT_DIR: return "no root";
    default: return "unknown";
    }
}

std::string sizeSaid(uint64_t bytes) { return formattedByteCount(bytes); }

/// One drive Megler probes: its letter ("D:") and the probe folder there.
struct Card {
    std::wstring drive;   // "D:"
    std::wstring folder;  // "D:\Megler-probe"
    bool win32 = false;   // the plain file functions made the folder and read back probe.apk
    bool broker = false;  // Windows.Storage did
    std::wstring symlink, junction;  // in <shared>\cardprobe, where made
    std::string symlinkSaid = "not tried", junctionSaid = "not tried";
};

// MARK: Megler's side

/// 1. The drives, Windows's package volumes and the removable devices, said; the drives to probe returned.
std::vector<std::wstring> listVolumes() {
    std::vector<std::wstring> roots;
    using GetLogicalDriveStringsFn = DWORD(WINAPI*)(DWORD, LPWSTR);
    const auto getDrives = kernelFunction<GetLogicalDriveStringsFn>("GetLogicalDriveStringsW");
    if (!getDrives) {
        say("GetLogicalDriveStringsW", ERROR_PROC_NOT_FOUND, "every letter asked of GetDriveType instead");
    } else {
        wchar_t buffer[512] = {};
        const DWORD n = getDrives(DWORD(std::size(buffer) - 1), buffer);
        if (n == 0 || n >= std::size(buffer)) {
            say("GetLogicalDriveStringsW", n == 0 ? GetLastError() : ERROR_INSUFFICIENT_BUFFER, "every letter asked of GetDriveType instead");
        } else {
            for (const wchar_t* p = buffer; *p; p += wcslen(p) + 1) roots.push_back(p);
            say("GetLogicalDriveStringsW", 0, format("%u drives", unsigned(roots.size())));
        }
    }
    if (roots.empty())
        for (wchar_t letter = L'A'; letter <= L'Z'; letter++) {
            const std::wstring root = std::wstring(1, letter) + L":\\";
            if (GetDriveTypeW(root.c_str()) != DRIVE_NO_ROOT_DIR) roots.push_back(root);
        }
    std::vector<std::wstring> probe;
    for (const auto& root : roots) {
        const UINT type = GetDriveTypeW(root.c_str());
        wchar_t fs[64] = {}, label[256] = {};
        DWORD serial = 0, maxName = 0, fsFlags = 0;
        std::string said = std::string(driveTypeName(type));
        DWORD error = 0;
        if (GetVolumeInformationW(root.c_str(), label, DWORD(std::size(label)), &serial, &maxName, &fsFlags, fs, DWORD(std::size(fs))))
            said += ", " + narrow(fs) + format(", serial %08x, flags %08x, label \"", unsigned(serial), unsigned(fsFlags)) + narrow(label) + "\"";
        else
            said += format(", file system not said (GetVolumeInformationW: error %lu)", unsigned long(error = GetLastError()));
        ULARGE_INTEGER freeToUs = {}, total = {}, freeAll = {};
        if (GetDiskFreeSpaceExW(root.c_str(), &freeToUs, &total, &freeAll))
            said += ", " + sizeSaid(freeToUs.QuadPart) + " free of " + sizeSaid(total.QuadPart);
        else
            said += format(", free space not said (GetDiskFreeSpaceExW: error %lu)", unsigned long(GetLastError()));
        say("volume " + narrow(root), error, said);
        if (towupper(root[0]) != L'C' && (type == DRIVE_REMOVABLE || type == DRIVE_FIXED)) probe.push_back(root.substr(0, 2));
    }
    // Windows's package volumes, as Megler's installs see them (shell/AppPackage.cpp, packageVolumes).
    try {
        unsigned count = 0;
        for (auto const& volume : winrt::Windows::Management::Deployment::PackageManager().FindPackageVolumes()) {
            count++;
            std::string line;
            try {
                line = narrow(volume.Name()) + ", mounted at " + narrow(volume.MountPoint()) + ", store " + narrow(volume.PackageStorePath()) +
                       (volume.IsSystemVolume() ? ", the system's" : "") + (volume.IsOffline() ? ", offline" : "");
            } catch (hresult_error const& e) {
                line = format("not said (0x%08x)", unsigned(e.code()));
            }
            say(format("package volume %u", count), 0, line);
        }
        say("FindPackageVolumes", 0, format("%u volumes", count));
    } catch (hresult_error const& e) {
        sayHresult("FindPackageVolumes", e);
    }
    // And the removable devices the broker shows Megler (its removableStorage capability).
    try {
        unsigned count = 0;
        for (auto const& folder : KnownFolders::RemovableDevices().GetFoldersAsync().get()) {
            count++;
            say(format("removable device %u", count), 0, narrow(folder.DisplayName()) + " at \"" + narrow(folder.Path()) + "\"");
            const std::wstring path = std::wstring(folder.Path());
            if (path.size() >= 2 && path[1] == L':' && towupper(path[0]) != L'C') {
                const std::wstring drive = path.substr(0, 2);
                bool known = false;
                for (const auto& d : probe) known = known || _wcsicmp(d.c_str(), drive.c_str()) == 0;
                if (!known) probe.push_back(drive);
            }
        }
        say("KnownFolders.RemovableDevices", 0, format("%u folders", count));
    } catch (hresult_error const& e) {
        sayHresult("KnownFolders.RemovableDevices", e);
    }
    return probe;
}

/// The broker's way into the card's probe folder: made where it is not, or the error said and null.
StorageFolder brokerFolder(const std::wstring& drive, const std::string& step) {
    try {
        StorageFolder root = StorageFolder::GetFolderFromPathAsync(drive + L"\\").get();
        StorageFolder folder = root.CreateFolderAsync(kFolder, CreationCollisionOption::OpenIfExists).get();
        say(step, 0, "at \"" + narrow(folder.Path()) + "\"");
        return folder;
    } catch (hresult_error const& e) {
        sayHresult(step, e);
    }
    return nullptr;
}

/// The broker writes `name` in `folder` and reads it back: 0, or where it failed (said).
bool brokerWriteRead(StorageFolder const& folder, const std::wstring& name, const std::string& text, const std::string& step) {
    try {
        StorageFile file = folder.CreateFileAsync(name, CreationCollisionOption::ReplaceExisting).get();
        FileIO::WriteTextAsync(file, hs(text)).get();
        say(step + " write", 0);
        const std::string back = narrow(FileIO::ReadTextAsync(file).get());
        say(step + " read back", back == text ? 0 : ERROR_INVALID_DATA);
        return back == text;
    } catch (hresult_error const& e) {
        sayHresult(step, e);
    }
    return false;
}

/// Whether the broker finds `name` in the card's probe folder, read as `expected`.
DWORD brokerFinds(const std::wstring& drive, const std::wstring& name, const std::string& expected) {
    try {
        StorageFolder folder = StorageFolder::GetFolderFromPathAsync(drive + L"\\" + kFolder).get();
        StorageFile file = folder.GetFileAsync(name).get();
        return narrow(FileIO::ReadTextAsync(file).get()) == expected ? 0 : ERROR_INVALID_DATA;
    } catch (hresult_error const& e) {
        return DWORD(e.code());
    }
}

/// 2. The probe folder on `card`'s drive, by the plain file functions and by the broker.
void probeCard(Card& card, const std::string& stamp) {
    const std::string d = narrow(card.drive);
    const std::string text = "Megler's card probe: written by Megler at " + stamp + "\r\n";
    // What is there from before (an app's files from its probe after Megler's last).
    DWORD error = 0;
    const auto before = listFolder(card.folder, error);
    if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) say(d + " list " + narrow(card.folder) + " (plain)", error, error ? "" : "holds " + joined(before));
    error = CreateDirectoryW(card.folder.c_str(), nullptr) ? 0 : GetLastError();
    say(d + " make " + narrow(card.folder) + " (plain)", error == ERROR_ALREADY_EXISTS ? 0 : error, error == ERROR_ALREADY_EXISTS ? "there already" : "");
    const DWORD wrote = writeFile(card.folder + L"\\" + kFile, text);
    say(d + " write " + narrow(card.folder) + "\\" + narrow(kFile) + " (plain)", wrote);
    const DWORD read = readBack(card.folder + L"\\" + kFile, wrote ? std::string() : text);
    say(d + " read back " + narrow(kFile) + " (plain)", read);
    card.win32 = wrote == 0 && read == 0;
    // The broker's way, whichever the plain one did: it shows what Megler's removableStorage capability opens.
    StorageFolder folder = brokerFolder(card.drive, d + " make " + narrow(card.folder) + " (Windows.Storage)");
    if (folder) {
        try {
            std::string held;
            for (auto const& file : folder.GetFilesAsync().get()) held += (held.empty() ? "" : ", ") + narrow(file.Name());
            say(d + " list " + narrow(card.folder) + " (Windows.Storage)", 0, "holds " + (held.empty() ? std::string("nothing") : held));
        } catch (hresult_error const& e) {
            sayHresult(d + " list " + narrow(card.folder) + " (Windows.Storage)", e);
        }
        card.broker = brokerWriteRead(folder, L"probe-broker.apk", text, d + " probe-broker.apk (Windows.Storage)");
        // Where the plain way could not put probe.apk there, the broker does: the links' reads want it.
        if (!card.win32 && card.broker) brokerWriteRead(folder, kFile, text, d + " " + narrow(kFile) + " (Windows.Storage, for the links)");
    }
}

/// An empty directory `link` made a mount point (a junction) to `target`: 0, or the error.
DWORD makeJunction(const std::wstring& link, const std::wstring& target) {
    if (!CreateDirectoryW(link.c_str(), nullptr)) return GetLastError();
    const HANDLE h = openPath(link, GENERIC_WRITE, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        RemoveDirectoryW(link.c_str());
        return error;
    }
    // REPARSE_DATA_BUFFER's MountPointReparseBuffer (ntifs.h): the NT path the junction leads to, then the one shown.
    const std::wstring substitute = L"\\??\\" + target + L"\\", print = target;
    struct {
        DWORD tag;
        WORD dataLength, reserved;
        WORD substituteOffset, substituteLength, printOffset, printLength;
        wchar_t path[600];
    } buffer = {};
    const size_t chars = substitute.size() + 1 + print.size() + 1;
    if (chars > std::size(buffer.path)) {
        CloseHandle(h);
        RemoveDirectoryW(link.c_str());
        return ERROR_FILENAME_EXCED_RANGE;
    }
    buffer.tag = IO_REPARSE_TAG_MOUNT_POINT;
    buffer.substituteOffset = 0;
    buffer.substituteLength = WORD(substitute.size() * sizeof(wchar_t));
    buffer.printOffset = WORD((substitute.size() + 1) * sizeof(wchar_t));
    buffer.printLength = WORD(print.size() * sizeof(wchar_t));
    memcpy(buffer.path, substitute.c_str(), substitute.size() * sizeof(wchar_t));
    memcpy(buffer.path + substitute.size() + 1, print.c_str(), print.size() * sizeof(wchar_t));
    buffer.dataLength = WORD(4 * sizeof(WORD) + chars * sizeof(wchar_t));
    DWORD returned = 0;
    const DWORD size = DWORD(8 + buffer.dataLength);
    const DWORD error = DeviceIoControl(h, kSetReparsePoint, &buffer, size, nullptr, 0, &returned, nullptr) ? 0 : GetLastError();
    CloseHandle(h);
    if (error) RemoveDirectoryW(link.c_str());
    return error;
}

/// A link of the last probe taken away: the link itself (RemoveDirectoryW never follows one), never what it leads to.
void removeLink(const std::wstring& link, const std::string& step) {
    const DWORD attributes = GetFileAttributesW(link.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return;
    if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        // (Not a link: a junction whose reparse point was refused leaves its empty directory, which goes the same way.)
        say(step, RemoveDirectoryW(link.c_str()) ? 0 : GetLastError(), "not a link");
        return;
    }
    say(step, RemoveDirectoryW(link.c_str()) ? 0 : GetLastError());
}

/// 3, through one link: where it leads, probe.apk read through it, a file written through it and looked for on the card.
std::string probeThrough(Card& card, const std::wstring& link, const char* kind, const std::string& stamp) {
    const std::string d = narrow(card.drive), k = kind;
    std::string said;
    std::wstring final;
    DWORD error = finalPath(link, final);
    say(d + " where the " + k + " leads", error, error ? "" : narrow(final));
    error = readBack(link + L"\\" + kFile, std::string());
    say(d + " read " + narrow(kFile) + " through the " + k, error);
    said += error ? format("read failed (%lu)", unsigned long(error)) : std::string("read ok");
    const std::wstring name = std::wstring(L"through-") + widen(k) + L"-megler.apk";
    const std::string text = "Megler's card probe: written through the " + k + " by Megler at " + stamp + "\r\n";
    error = writeFile(link + L"\\" + name, text);
    say(d + " write " + narrow(name) + " through the " + k, error);
    said += error ? format(", write failed (%lu)", unsigned long(error)) : std::string(", write ok");
    if (!error) {
        // On the card? By the plain path where that reads the card, else by the broker.
        DWORD found = card.win32 ? readBack(card.folder + L"\\" + name, text) : brokerFinds(card.drive, name, text);
        say(d + " " + narrow(name) + " is on the card (" + (card.win32 ? "plain" : "Windows.Storage") + ")", found);
        said += found ? format(", not found on the card (%lu)", unsigned long(found)) : std::string(", on the card");
    }
    return said;
}

/// 3. The links in <shared>\cardprobe to the card's probe folder.
void probeLinks(Card& card, const std::wstring& probeDir, const std::string& stamp) {
    const std::string d = narrow(card.drive);
    const std::wstring letter = card.drive.substr(0, 1);
    card.symlink = probeDir + L"\\symlink-" + letter;
    card.junction = probeDir + L"\\junction-" + letter;
    removeLink(card.symlink, d + " remove the last probe's symlink");
    removeLink(card.junction, d + " remove the last probe's junction");
    using CreateSymbolicLinkFn = BOOLEAN(WINAPI*)(LPCWSTR, LPCWSTR, DWORD);
    const auto createLink = kernelFunction<CreateSymbolicLinkFn>("CreateSymbolicLinkW");
    DWORD error = ERROR_PROC_NOT_FOUND;
    if (createLink) {
        error = createLink(card.symlink.c_str(), card.folder.c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) ? 0 : GetLastError();
        say(d + " symlink " + narrow(card.symlink) + " -> " + narrow(card.folder) + " (unprivileged)", error);
        // (A Windows before 1703 knows no unprivileged flag: ERROR_INVALID_PARAMETER. And any refusal is tried once without it.)
        if (error) {
            error = createLink(card.symlink.c_str(), card.folder.c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY) ? 0 : GetLastError();
            say(d + " symlink " + narrow(card.symlink) + " -> " + narrow(card.folder) + " (plain flags)", error);
        }
    } else {
        say(d + " symlink: CreateSymbolicLinkW", error);
    }
    if (error) {
        card.symlinkSaid = format("not made (%lu)", unsigned long(error));
        card.symlink.clear();
    } else {
        card.symlinkSaid = probeThrough(card, card.symlink, "symlink", stamp);
    }
    error = makeJunction(card.junction, card.folder);
    say(d + " junction " + narrow(card.junction) + " -> " + narrow(card.folder), error);
    if (error) {
        card.junctionSaid = format("not made (%lu)", unsigned long(error));
        card.junction.clear();
    } else {
        card.junctionSaid = probeThrough(card, card.junction, "junction", stamp);
    }
}

void probeMegler() {
    const std::string stamp = localDateTime();
    shellLog::write("card probe: Megler's side begins (the flag probe-card)");
    const std::vector<std::wstring> drives = listVolumes();
    if (drives.empty()) say("drives to probe", ERROR_NOT_FOUND, "no drive but C: is removable or fixed");
    const std::wstring shared = appPackage::sharedFolder();
    const std::wstring probeDir = shared.empty() ? std::wstring() : shared + L"\\cardprobe";
    if (shared.empty()) say("the shared folder", ERROR_PATH_NOT_FOUND, "Windows gave Megler none: no links are made");
    else say("make " + narrow(probeDir), files::makeDirectories(probeDir) ? 0 : GetLastError());
    std::string report = "# Megler's card probe, " + stamp + " (the flag probe-card; shell/CardProbe.h)\r\n";
    for (const auto& drive : drives) {
        Card card;
        card.drive = drive;
        card.folder = drive + L"\\" + kFolder;
        probeCard(card, stamp);
        if (!probeDir.empty()) probeLinks(card, probeDir, stamp);
        const std::string summary = std::string("plain ") + (card.win32 ? "ok" : "failed") + ", Windows.Storage " + (card.broker ? "ok" : "failed") +
                                    "; symlink: " + card.symlinkSaid + "; junction: " + card.junctionSaid;
        say(narrow(drive) + " summary", 0, summary);
        report += "drive=" + narrow(card.drive) + "\r\ncard=" + narrow(card.folder) + "\r\nfile=" + narrow(kFile) + "\r\nplain=" + (card.win32 ? "ok" : "failed") +
                  "\r\nbroker=" + (card.broker ? "ok" : "failed") + "\r\nsymlink=" + narrow(card.symlink) + "\r\nsymlink-said=" + card.symlinkSaid +
                  "\r\njunction=" + narrow(card.junction) + "\r\njunction-said=" + card.junctionSaid + "\r\n";
    }
    // 4. For the apps' side.
    if (!probeDir.empty()) say("write " + narrow(probeDir) + "\\megler.txt", writeFile(probeDir + L"\\megler.txt", report));
    shellLog::write("card probe: Megler's side done");
}

// MARK: An app's side

/// megler.txt's drives, each as the key=value lines of its block.
struct Written {
    std::string drive, card, file, symlink, junction;
};

std::vector<Written> readReport(const std::string& text) {
    std::vector<Written> out;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        const size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        if (key == "drive") out.push_back({value});
        if (out.empty()) continue;
        if (key == "card") out.back().card = value;
        if (key == "file") out.back().file = value;
        if (key == "symlink") out.back().symlink = value;
        if (key == "junction") out.back().junction = value;
    }
    return out;
}

/// 5 and 6 through one way (the card's own path, or a link): probe.apk read, a file of the app's written. Said in `said`.
void appThrough(const std::string& drive, const std::wstring& folder, const std::wstring& file, const std::string& how, const std::string& package,
                const std::string& stamp, std::string& said) {
    if (folder.empty()) {
        said += "; " + how + ": no link (Megler made none)";
        return;
    }
    std::wstring final;
    DWORD error = 0;
    if (how != "plain") {
        error = finalPath(folder, final);
        say(drive + " where the " + how + " leads", error, error ? "" : narrow(final));
    }
    error = readBack(folder + L"\\" + file, std::string());
    say(drive + " read " + narrow(folder) + "\\" + narrow(file) + " (" + how + ")", error);
    said += "; " + how + format(error ? ": read failed (%lu)" : ": read ok", unsigned long(error));
    const std::wstring name = L"app-" + widen(package) + L"-" + widen(how) + L".apk";
    const std::string text = "Megler's card probe: written by " + package + "'s own package (" + how + ") at " + stamp + "\r\n";
    error = writeFile(folder + L"\\" + name, text);
    if (!error) error = readBack(folder + L"\\" + name, text);
    say(drive + " write " + narrow(folder) + "\\" + narrow(name) + " (" + how + ")", error);
    said += format(error ? ", write failed (%lu)" : ", write ok", unsigned long(error));
}

void probeApp() {
    const std::string package = appPackage::single().package, stamp = localDateTime();
    shellLog::write("card probe: " + package + "'s side begins (the flag probe-card)");
    const std::wstring shared = appPackage::sharedFolder();
    if (shared.empty()) {
        say("the shared folder", ERROR_PATH_NOT_FOUND, "Windows gave this package none");
        return;
    }
    std::string text;
    const DWORD error = readFile(shared + L"\\cardprobe\\megler.txt", text);
    say("read " + narrow(shared) + "\\cardprobe\\megler.txt", error, error ? "Megler's probe has not run (Megler with the flag probe-card first)" : "");
    if (error) return;
    const std::vector<Written> drives = readReport(text);
    if (drives.empty()) say("drives in megler.txt", ERROR_NOT_FOUND, "Megler probed none");
    for (const auto& w : drives) {
        const std::wstring file = widen(w.file.empty() ? narrow(kFile) : w.file);
        std::string said;
        appThrough(w.drive, widen(w.card), file, "plain", package, stamp, said);          // 5
        appThrough(w.drive, widen(w.symlink), file, "symlink", package, stamp, said);     // 6
        appThrough(w.drive, widen(w.junction), file, "junction", package, stamp, said);   // 6
        say(w.drive + " summary for " + package, 0, said.substr(2));                     // 7
    }
    shellLog::write("card probe: " + package + "'s side done; Megler's next probe lists what it wrote on the card");
}

} // namespace

void start() {
    if (gStarted.exchange(true)) return;
    std::thread([] {
        try {
            try {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
            } catch (...) {
            }
            // (The flag may come from Pictures\Megler\diag\<name>\flags, put in place by picturesDiag's thread.)
            picturesDiag::waitForFlags();
            if (!files::exists(platform::localStateDirectory() + L"\\flags\\probe-card")) return;
            if (appPackage::isSingleApp())
                probeApp();
            else
                probeMegler();
        } catch (hresult_error const& e) {
            sayHresult("ended early", e);
        } catch (std::exception const& e) {
            shellLog::write(std::string("card probe: ended early: failed (") + e.what() + ")");
        } catch (...) {
            shellLog::write("card probe: ended early: failed (an exception)");
        }
    }).detach();
}

} // namespace megler::app::cardProbe
