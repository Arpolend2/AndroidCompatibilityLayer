#include "pch.h"

#include "shell/Relaunch.h"

#include "shell/Files.h"
#include "shell/Strings.h"

namespace megler::app::relaunch {

std::wstring holdFile(const std::wstring& shared, const std::string& package) {
    if (shared.empty() || package.empty() || package.size() > 200) return std::wstring();
    for (char c : package)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_')) return std::wstring();
    return shared + L"\\relaunch\\" + widen(package);
}

void* hold(const std::wstring& shared, const std::string& package) {
    const std::wstring path = holdFile(shared, package);
    if (path.empty()) {
        SetLastError(ERROR_INVALID_NAME);
        return nullptr;
    }
    files::makeDirectories(shared + L"\\relaunch");
    const HANDLE h = CreateFile2(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, OPEN_ALWAYS, nullptr);
    return h == INVALID_HANDLE_VALUE ? nullptr : h;
}

void release(void* held) {
    if (held) CloseHandle(static_cast<HANDLE>(held));
}

bool waitForEnd(const std::wstring& shared, const std::string& package, unsigned ms) {
    const std::wstring path = holdFile(shared, package);
    if (path.empty()) return true;
    const ULONGLONG until = GetTickCount64() + ms;
    for (;;) {
        const HANDLE h = CreateFile2(path.c_str(), GENERIC_READ | DELETE, 0, OPEN_EXISTING, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            DeleteFileW(path.c_str());
            return true;
        }
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return true;
        if (GetTickCount64() >= until) return false;
        Sleep(50);
    }
}

} // namespace megler::app::relaunch
