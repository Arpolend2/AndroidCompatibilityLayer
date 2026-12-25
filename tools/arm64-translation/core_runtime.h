#pragma once

#include "megler_arm64_runtime.h"
#include "megler.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace megler::arm64 {

struct CoreOptions {
    std::filesystem::path core, apk, data_directory, splits_directory, android_root;
    bool initialize = false, launch = false, gamepad_connected = false;
    int width = 320, height = 240, dpi = 160, rotation = 0;
    std::chrono::milliseconds timeout{5000};
    std::function<void(std::string_view)> log;
    std::function<void()> started;
    std::function<void()> gamepad_requested;
    std::function<bool(megler_arm64_event&)> poll_event;
    std::function<void*(const char*, const char*)> graphics_symbol;
    std::function<void(const std::uint8_t*, int, int, int)> present_pixels;
    std::function<bool(int)> audio_open;
    std::function<void(const std::int16_t*, int)> audio_write;
    std::function<void(int)> audio_route;
    std::function<void(int, int, int)> keyboard_show;
    std::function<void()> keyboard_hide;
    const megler_gfx_host* java_graphics = nullptr;
    const megler_window_host* native_window = nullptr;
    const megler_codec_host* codec = nullptr;
    const megler_media_host* media = nullptr;
    std::optional<megler_network> network;
};

struct CoreResult {
    std::string version, report;
    std::size_t imports = 0;
    unsigned init_calls = 0;
    int exit_status = -1;
};

std::vector<std::byte> readElfFile(const std::filesystem::path& path);
CoreResult runTranslated(const CoreOptions& options);

} // namespace megler::arm64
