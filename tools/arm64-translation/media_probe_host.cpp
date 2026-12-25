#include "shell/Files.h"
#include "shell/Platform.h"
#include "shell/ShellLog.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace megler::app::platform {
const std::wstring& localStateDirectory() {
    static const auto path = std::filesystem::current_path().wstring();
    return path;
}
}

namespace megler::app::files {
bool exists(const std::wstring& path) { return std::filesystem::exists(path); }
bool read(const std::wstring& path, std::string& text) {
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    if (!file) return false;
    text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return !file.bad();
}
bool append(const std::wstring& path, std::string_view text) {
    std::ofstream file(std::filesystem::path(path), std::ios::binary | std::ios::app);
    return static_cast<bool>(file.write(text.data(), text.size()));
}
}

namespace megler::app::shellLog {
void write(const std::string& line) { std::puts(line.c_str()); }
}

