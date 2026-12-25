#pragma once

#include "megler.h"
#include "megler_arm64_runtime.h"

#include <atomic>
#include <deque>
#include <functional>
#include <mutex>
#include <string>

namespace megler::app {

struct ApkEntry;

namespace arm64Runtime {

struct Result {
    int exitStatus = 0;
    std::string error;
};

class Controls {
public:
    void post(megler_arm64_event event, std::string text = {});
    bool poll(megler_arm64_event& event);
    std::atomic<bool> gamepadRequested{false};

private:
    std::mutex mutex_;
    struct QueuedEvent { megler_arm64_event event; std::string text; };
    std::deque<QueuedEvent> events_;
    std::string polledText_;
    bool stopping_ = false;
};

// Package decisions use the APK report because a picked file may still have a broker-only path.
bool needsTranslation(const ApkEntry& entry);
bool hasAndroidRoot(const std::wstring& root);
std::string packagingProblem(const ApkEntry& entry);
bool canRun(const ApkEntry& entry);
bool canPlay(const ApkEntry& entry);
bool canPackage(const ApkEntry& entry);
Result run(const ApkEntry& entry, int width, int height, int densityDpi, int rotation, bool gamepadConnected,
           const megler_window_host& window, const megler_audio_host& audio, const megler_keyboard_host& keyboard, const megler_gfx_host& graphics, Controls& controls,
           const std::function<void()>& started);

} // namespace arm64Runtime
} // namespace megler::app
