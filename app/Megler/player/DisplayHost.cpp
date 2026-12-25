#include "pch.h"

#include "player/DisplayHost.h"

#include "shell/ShellLog.h"
#include "shell/Strings.h"

namespace megler::app {

DisplayHost& DisplayHost::shared() {
    // Never destroyed: the app's threads may be in a call when the process ends.
    static DisplayHost* const host = new DisplayHost();
    return *host;
}

megler_display_host DisplayHost::callbacks() {
    megler_display_host host = {};
    host.user = this;
    host.orientation = &orientationThunk;
    host.brightness = &brightnessThunk;
    host.keep_awake = &keepAwakeThunk;
    host.window_awake = &windowAwakeThunk;
    return host;
}

void DisplayHost::attach(std::function<void(int)> orientation) {
    std::function<void(int)> now;
    int last = MEGLER_ORIENTATION_UNSPECIFIED;
    float brightness;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        dispatcher_ = winrt::Windows::UI::Core::CoreWindow::GetForCurrentThread().Dispatcher();
        orientation_ = std::move(orientation);
        ++generation_;
        if (asked_) {
            now = orientation_;
            last = last_;
        }
        brightness = brightness_;
    }
    // (The app asked before the screen was there to take it: the screen hears it now, as it would have.)
    if (now) now(last);
    if (brightness >= 0) applyBrightness(brightness);
}

void DisplayHost::detach() {
    std::lock_guard<std::mutex> lock(mutex_);
    orientation_ = nullptr;
    ++generation_;
}

void DisplayHost::orientationThunk(void* user, int requested) {
    auto* self = static_cast<DisplayHost*>(user);
    winrt::Windows::UI::Core::CoreDispatcher dispatcher{nullptr};
    unsigned generation;
    {
        std::lock_guard<std::mutex> lock(self->mutex_);
        self->asked_ = true;
        self->last_ = requested;
        dispatcher = self->dispatcher_;
        generation = self->generation_;
    }
    if (!dispatcher) return;
    try {
        dispatcher.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Normal, [self, generation, requested] {
            std::function<void(int)> orientation;
            {
                std::lock_guard<std::mutex> lock(self->mutex_);
                if (generation == self->generation_) orientation = self->orientation_;
            }
            if (orientation) orientation(requested);
        });
    } catch (const winrt::hresult_error&) {
        // The window is going away; so is the request.
    }
}

void DisplayHost::keepAwakeThunk(void* user, bool awake) {
    // (AppShell::updateDisplayRequest, on the UI thread, reads it at its next tick.)
    static_cast<DisplayHost*>(user)->awake_.store(awake);
}

void DisplayHost::windowAwakeThunk(void* user, bool on) {
    // (AppShell::poll, on the UI thread, reads it for the screen saver at its next tick.)
    static_cast<DisplayHost*>(user)->windowAwake_.store(on);
}

void DisplayHost::brightnessThunk(void* user, float level) {
    auto* self = static_cast<DisplayHost*>(user);
    winrt::Windows::UI::Core::CoreDispatcher dispatcher{nullptr};
    unsigned generation;
    {
        std::lock_guard<std::mutex> lock(self->mutex_);
        self->brightness_ = level;
        dispatcher = self->dispatcher_;
        generation = self->generation_;
    }
    if (!dispatcher) return; // (held by the view of the next attach)
    try {
        dispatcher.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Normal, [self, generation, level] {
            {
                std::lock_guard<std::mutex> lock(self->mutex_);
                if (generation != self->generation_) return;
            }
            applyBrightness(level);
        });
    } catch (const winrt::hresult_error&) {
        // The window is going away; so is the request.
    }
}

void DisplayHost::applyBrightness(float level) {
    using namespace winrt::Windows::Graphics::Display;
    // (BrightnessOverride came with Windows 10 1607; a phone of an older build has none.)
    static const bool present = winrt::Windows::Foundation::Metadata::ApiInformation::IsTypePresent(L"Windows.Graphics.Display.BrightnessOverride");
    if (!present) {
        shellLog::write("display: no BrightnessOverride on this Windows; the screen's brightness stays as the phone has it");
        return;
    }
    try {
        BrightnessOverride bo = BrightnessOverride::GetForCurrentView();
        if (!bo.IsSupported()) {
            shellLog::write("display: this screen's brightness cannot be set (BrightnessOverride not supported)");
            return;
        }
        if (level < 0) {
            bo.StopOverride();
            return;
        }
        bo.SetBrightnessLevel(level > 1.0f ? 1.0 : double(level), DisplayBrightnessOverrideOptions::None);
        bo.StartOverride();
    } catch (const winrt::hresult_error& e) {
        shellLog::write(format("display: the screen's brightness was not set (0x%08X): %s", unsigned(e.code()), narrow(e.message()).c_str()));
    }
}

} // namespace megler::app
