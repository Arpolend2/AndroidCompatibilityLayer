#include "pch.h"

#include "player/KeyboardHost.h"

#include "shell/ShellLog.h"
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <future>

namespace megler::app {

KeyboardHost& KeyboardHost::shared() {
    // Never destroyed: the app's main thread may be in a call when the process ends.
    static KeyboardHost* const host = new KeyboardHost();
    return *host;
}

megler_keyboard_host KeyboardHost::callbacks() {
    megler_keyboard_host host = {};
    host.user = this;
    host.show = &showThunk;
    host.hide = &hideThunk;
    host.write_clipboard = &writeClipboard;
    host.read_clipboard = &readClipboard;
    return host;
}

void KeyboardHost::attach(std::function<void(int, int, int)> show, std::function<void()> hide) {
    std::lock_guard<std::mutex> lock(mutex_);
    dispatcher_ = winrt::Windows::UI::Core::CoreWindow::GetForCurrentThread().Dispatcher();
    show_ = std::move(show);
    hide_ = std::move(hide);
    ++generation_;
}

void KeyboardHost::detach() {
    std::lock_guard<std::mutex> lock(mutex_);
    dispatcher_ = nullptr;
    show_ = nullptr;
    hide_ = nullptr;
    ++generation_;
}

void KeyboardHost::writeClipboard(void* user, const uint16_t* text, int length) {
    using namespace winrt::Windows::ApplicationModel::DataTransfer;
    // Copy the VM's borrowed buffer before handing it to the dispatcher.
    std::wstring value;
    if (length) value.assign(reinterpret_cast<const wchar_t*>(text), length);
    static_cast<KeyboardHost*>(user)->post([value = std::move(value)] {
        try {
            if (value.empty()) {
                Clipboard::Clear();
                return;
            }
            DataPackage data;
            data.SetText(value);
            Clipboard::SetContent(data);
        } catch (const winrt::hresult_error&) {
            shellLog::write("clipboard: Windows refused the write");
            return;
        }
        // SetContent alone leaves the text in this process's DataPackage: once Megler closes (Back out of the app on a
        // phone, or the window closed) Windows' clipboard is empty again. Flush hands the text to Windows itself.
        try {
            Clipboard::Flush();
        } catch (const winrt::hresult_error&) {
            shellLog::write("clipboard: Windows kept the text only while Megler runs (Flush refused)");
        }
    });
}

void KeyboardHost::readClipboard(void* user, megler_clipboard_result result, void* context) {
    using namespace winrt::Windows::ApplicationModel::DataTransfer;
    using namespace winrt::Windows::Foundation;
    auto* self = static_cast<KeyboardHost*>(user);
    {
        std::lock_guard<std::mutex> lock(self->mutex_);
        if (!self->dispatcher_ || self->dispatcher_.HasThreadAccess()) return;
    }
    // Android reads synchronously. Only the guest waits, and a late completion
    // owns just the promise, never the guest's stack or a VM reference.
    auto reply = std::make_shared<std::promise<winrt::hstring>>();
    auto pending = reply->get_future();
    self->post([reply] {
        try {
            auto data = Clipboard::GetContent();
            if (!data || !data.Contains(StandardDataFormats::Text())) {
                reply->set_value(winrt::hstring{});
                return;
            }
            data.GetTextAsync().Completed([reply](const IAsyncOperation<winrt::hstring>& op, AsyncStatus status) {
                if (status != AsyncStatus::Completed) return;
                try { reply->set_value(op.GetResults()); }
                catch (const winrt::hresult_error&) {}
            });
        } catch (const winrt::hresult_error&) {}
    });
    reply.reset();
    try {
        if (pending.wait_for(std::chrono::milliseconds(750)) != std::future_status::ready) return;
        auto value = pending.get();
        result(context, reinterpret_cast<const uint16_t*>(value.c_str()), static_cast<int>(value.size()));
    } catch (const std::future_error&) {
        // The dispatcher or the provider dropped the request. Keep the local clip.
    }
}

/// Runs `work` on the UI thread, later; returns at once.
void KeyboardHost::post(std::function<void()> work) {
    winrt::Windows::UI::Core::CoreDispatcher dispatcher{nullptr};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        dispatcher = dispatcher_;
    }
    if (!dispatcher) return;
    try {
        dispatcher.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Normal, [work = std::move(work)] { work(); });
    } catch (const winrt::hresult_error&) {
        // The window is going away; so is the request.
    }
}

void KeyboardHost::showThunk(void* user, int kind, int flags, int enter) {
    auto* self = static_cast<KeyboardHost*>(user);
    unsigned generation;
    {
        std::lock_guard<std::mutex> lock(self->mutex_);
        generation = self->generation_;
    }
    self->post([self, generation, kind, flags, enter] {
        std::function<void(int, int, int)> show;
        {
            std::lock_guard<std::mutex> lock(self->mutex_);
            if (generation == self->generation_) show = self->show_;
        }
        if (show) show(kind, flags, enter);
    });
}

void KeyboardHost::hideThunk(void* user) {
    auto* self = static_cast<KeyboardHost*>(user);
    unsigned generation;
    {
        std::lock_guard<std::mutex> lock(self->mutex_);
        generation = self->generation_;
    }
    self->post([self, generation] {
        std::function<void()> hide;
        {
            std::lock_guard<std::mutex> lock(self->mutex_);
            if (generation == self->generation_) hide = self->hide_;
        }
        if (hide) hide();
    });
}

} // namespace megler::app
