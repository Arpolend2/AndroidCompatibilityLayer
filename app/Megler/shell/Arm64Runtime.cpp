#include "pch.h"

#include "shell/Arm64Runtime.h"

#include "library/Library.h"
#include "player/CodecHost.h"
#include "player/MediaHost.h"
#include "player/NetworkState.h"
#include "shell/AppPackage.h"
#include "shell/Files.h"
#include "shell/Graphics.h"
#include "shell/Platform.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"

#if defined(_M_X64)
#include "megler_arm64_runtime.h"
#include "megler_arm64_egl.h"

#include <string_view>
#endif

namespace megler::app::arm64Runtime {

bool hasAndroidRoot(const std::wstring& root) {
    return !root.empty() && files::exists(root + L"\\framework\\core-oj.dex") &&
           files::exists(root + L"\\framework\\megler-framework.dex") &&
           files::exists(root + L"\\lib\\libjavacore.so") &&
           files::exists(root + L"\\lib\\libopenjdk.so");
}

#if defined(_M_X64)
namespace {

constexpr const wchar_t* dllName = L"megler-arm64-runtime.dll";
constexpr const wchar_t* coreName = L"megler-core-arm64.so";
constexpr const wchar_t* eglName = L"libEGL.dll";
constexpr const wchar_t* glesName = L"libGLESv2.dll";

std::wstring translatedAndroidRoot() {
    auto root = appPackage::single().arm64Root;
    if (root.empty()) root = platform::installDirectory() + L"\\android-arm64";
    return hasAndroidRoot(root) ? root : std::wstring();
}

struct Module {
    HMODULE value;
    explicit Module(const wchar_t* name) : value(name ? LoadPackagedLibrary(name, 0) : nullptr) {}
    ~Module() { if (value) FreeLibrary(value); }
    Module(const Module&) = delete;
    Module& operator=(const Module&) = delete;
};

struct Host {
    HMODULE egl, gles;
    const megler_window_host& window;
    const megler_audio_host& audio;
    const megler_keyboard_host& keyboard;
    Controls& controls;
    const std::function<void()>& started;

    static void log(void*, const char* line) {
        if (line && *line)
            shellLog::write(std::string("arm64: ") + line);
    }
    static void* symbol(void* user, const char* library, const char* name) {
        const auto& host = *static_cast<const Host*>(user);
        const std::string_view dll(library);
        const HMODULE module = dll == "libEGL.dll" ? host.egl : dll == "libGLESv2.dll" ? host.gles : nullptr;
        return module ? reinterpret_cast<void*>(GetProcAddress(module, name)) : nullptr;
    }
    static void present(void* user, const uint8_t* pixels, int32_t width, int32_t height, int32_t stride) {
        const auto& host = *static_cast<const Host*>(user);
        host.window.present_pixels(host.window.user, pixels, width, height, stride);
    }
    static int openAudio(void* user, int32_t rate) {
        const auto& audio = static_cast<const Host*>(user)->audio;
        return audio.open(audio.user, rate);
    }
    static void writeAudio(void* user, const int16_t* samples, int32_t frames) {
        const auto& audio = static_cast<const Host*>(user)->audio;
        audio.write(audio.user, samples, frames);
    }
    static void routeAudio(void* user, int32_t route) {
        const auto& audio = static_cast<const Host*>(user)->audio;
        audio.route(audio.user, route);
    }
    static void showKeyboard(void* user, int32_t kind, int32_t flags, int32_t enter) {
        const auto& keyboard = static_cast<const Host*>(user)->keyboard;
        keyboard.show(keyboard.user, kind, flags, enter);
    }
    static void hideKeyboard(void* user) {
        const auto& keyboard = static_cast<const Host*>(user)->keyboard;
        keyboard.hide(keyboard.user);
    }
    static void requestGamepad(void* user) { static_cast<Host*>(user)->controls.gamepadRequested.store(true); }
    static void onStarted(void* user) { static_cast<const Host*>(user)->started(); }
    static int poll(void* user, megler_arm64_event* event) {
        return static_cast<const Host*>(user)->controls.poll(*event);
    }
};

} // namespace
#endif

void Controls::post(megler_arm64_event event, std::string text) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_) return;
    if (event.type == MEGLER_ARM64_STOP) {
        stopping_ = true;
        events_.clear();
    }
    if (!events_.empty()) {
        const auto& last = events_.back().event;
        if (event.type == last.type && (event.type == MEGLER_ARM64_SURFACE ||
            (event.type == MEGLER_ARM64_GAMEPAD && event.args[0] == last.args[0]) ||
            (event.type == MEGLER_ARM64_TOUCH && event.args[0] == 1 && last.args[0] == 1 && event.args[1] == last.args[1]))) {
            events_.back().event = event;
            return;
        }
    }
    events_.push_back({event, std::move(text)});
}

bool Controls::poll(megler_arm64_event& event) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (events_.empty()) return false;
    event = events_.front().event;
    polledText_ = std::move(events_.front().text);
    event.text = polledText_.empty() ? nullptr : polledText_.c_str();
    events_.pop_front();
    return true;
}

bool needsTranslation(const ApkEntry& entry) {
    const auto& report = entry.report;
    return entry.analysed && report.valid && report.ok && report.arm64Fallback && !report.ready();
}

namespace {

const char* translationProblem(const ApkEntry& entry) {
#if defined(_M_X64)
    if (entry.report.engine != "java" && entry.report.engine != "native-activity")
        return "ARM64 translation does not support this app's engine yet.";
    const auto& install = platform::installDirectory();
    if (!files::exists(install + L"\\" + dllName) || !files::exists(install + L"\\" + coreName))
        return "This package is missing the ARM64 translator DLL or core.";
    if (!files::exists(install + L"\\" + eglName) || !files::exists(install + L"\\" + glesName))
        return "This package is missing the ANGLE libraries needed for ARM64 translation.";
    if (entry.report.engine == "java" && translatedAndroidRoot().empty())
        return "The Android files needed by translated ARM64 Java apps are missing or incomplete.";
    return "";
#else
    (void)entry;
    return "ARM64 translation requires the x64 build of Megler.";
#endif
}

} // namespace

bool canPackage(const ApkEntry& entry) {
    return (entry.analysed && entry.report.ready()) ||
           (needsTranslation(entry) && !*translationProblem(entry));
}

std::string packagingProblem(const ApkEntry& entry) {
    return needsTranslation(entry) ? translationProblem(entry) : entry.report.status();
}

bool canRun(const ApkEntry& entry) {
    return needsTranslation(entry) && !*translationProblem(entry) && files::exists(entry.path);
}

bool canPlay(const ApkEntry& entry) {
    return (entry.analysed && entry.report.ready()) || canRun(entry);
}

Result run(const ApkEntry& entry, int width, int height, int densityDpi, int rotation, bool gamepadConnected,
           const megler_window_host& window, const megler_audio_host& audio, const megler_keyboard_host& keyboard, const megler_gfx_host& graphics, Controls& controls,
           const std::function<void()>& started) {
#if defined(_M_X64)
    if (!canRun(entry))
        return {0, "The ARM64 runtime or its graphics libraries are unavailable for this APK."};

    const std::wstring data = platform::localStateDirectory() + L"\\arm64-translation";
    if (!files::makeDirectories(data))
        return {0, "The ARM64 data directory could not be created."};

    Module runtime(dllName);
    if (!runtime.value)
        return {0, format("The ARM64 runtime DLL could not be loaded (Windows error %lu).", GetLastError())};
    bool tryMesa = false;
    if (platform::isXbox() && appPackage::mesaChoosable()) {
        std::string missing;
        const bool available = graphics::hasMesaFiles(platform::installDirectory(), &missing);
        const auto start = graphics::atStart(appPackage::glesFor(entry.report.package), available, missing,
                                             appPackage::isSingleApp());
        tryMesa = start.gles == "mesa";
        if (!start.why.empty()) shellLog::write("arm64: " + start.why);
    }
    const bool mesaEnvironment = tryMesa && SetEnvironmentVariableW(L"GALLIUM_DRIVER", L"d3d12");
    Module mesaGles(mesaEnvironment ? L"libGLESv2_mesa.dll" : nullptr);
    Module mesaEgl(mesaGles.value ? L"libEGL_mesa.dll" : nullptr);
    const auto mesaStatus = mesaEgl.value ? megler::arm64::initializeMesaEgl([&](const char* name) {
        return GetProcAddress(mesaEgl.value, name);
    }) : megler::arm64::MesaEglStatus{"Mesa D3D12 libraries unavailable"};
    const bool mesa = static_cast<bool>(mesaStatus);
    if (tryMesa && !mesa) {
        const auto error = mesaStatus.egl_error ? format(" (EGL error 0x%x)", mesaStatus.egl_error) : std::string{};
        shellLog::write(std::string("arm64: ") + mesaStatus.failure + error + ", using ANGLE");
    }
    if (mesa)
        shellLog::write("arm64: graphics: Mesa D3D12 with off-screen frame readback");

    Module gles(mesa ? nullptr : glesName);
    if (!mesa && !gles.value)
        return {0, format("ARM64 playback could not load libGLESv2.dll (Windows error %lu).", GetLastError())};
    Module egl(mesa ? nullptr : eglName);
    if (!mesa && !egl.value)
        return {0, format("ARM64 playback could not load libEGL.dll (Windows error %lu).", GetLastError())};

    const auto execute = reinterpret_cast<megler_arm64_execute_fn>(GetProcAddress(runtime.value, MEGLER_ARM64_EXECUTE_NAME));
    if (!execute)
        return {0, format("The ARM64 runtime DLL does not match this build of Megler (required ABI %d).", MEGLER_ARM64_LAUNCH_ABI)};

    Host host{mesa ? mesaEgl.value : egl.value, mesa ? mesaGles.value : gles.value,
              window, audio, keyboard, controls, started};
    const auto core = platform::installDirectory() + L"\\" + coreName;
    megler_arm64_launch launch{};
    megler_network network{};
    if (networkState::current(network)) launch.network = &network;
    launch.size = sizeof(launch);
    launch.abi = MEGLER_ARM64_LAUNCH_ABI;
    launch.core_path = core.c_str();
    launch.apk_path = entry.path.c_str();
    launch.splits_directory = entry.splitsDir.empty() ? nullptr : entry.splitsDir.c_str();
    const auto android = translatedAndroidRoot();
    if (!android.empty()) launch.android_root = android.c_str();
    launch.data_directory = data.c_str();
    launch.width = width;
    launch.height = height;
    launch.density_dpi = densityDpi;
    launch.rotation = rotation;
    launch.gamepad_connected = gamepadConnected;
    launch.gamepad_requested = Host::requestGamepad;
    launch.user = &host;
    launch.log = Host::log;
    launch.graphics_symbol = Host::symbol;
    launch.present_pixels = Host::present;
    launch.started = Host::onStarted;
    launch.poll_event = Host::poll;
    if (keyboard.show) launch.keyboard_show = Host::showKeyboard;
    if (keyboard.hide) launch.keyboard_hide = Host::hideKeyboard;
    if (graphics.canvas_new) launch.java_graphics = &graphics;
    if (entry.report.engine == "native-activity") launch.native_window = &window;
    const auto codec = CodecHost::shared().callbacks();
    const auto media = MediaHost::shared().callbacks();
    launch.codec = &codec;
    launch.media = &media;
    if (audio.open && audio.write) {
        launch.audio_open = Host::openAudio;
        launch.audio_write = Host::writeAudio;
    }
    if (audio.route)
        launch.audio_route = Host::routeAudio;

    int32_t status = 0;
    char error[1024]{};
    if (!execute(&launch, &status, error, sizeof(error)))
        return {0, *error ? error : "The ARM64 runtime could not run this app."};
    return {status, {}};
#else
    (void)entry;
    (void)width;
    (void)height;
    (void)densityDpi;
    (void)rotation;
    (void)window;
    (void)audio;
    (void)keyboard;
    (void)graphics;
    (void)controls;
    (void)started;
    return {0, "ARM64 translation requires an x64 build of Megler."};
#endif
}

} // namespace megler::app::arm64Runtime
