// Touch Tool: a small app of its own (not Megler's) that listens on TCP port 2323 and touches the phone's screen,
// whatever app is in front, through InputInjector (the restricted capability inputInjectionBrokered).
// A line a command, as telnet sends them; each answered "ok" or "?":
//   tap X Y
//   swipe X1 Y1 X2 Y2 [MS]
// Numbers of 1 or less are fractions of the screen's side, in its own (portrait) pixels; larger ones are pixels.
// It asks Windows to keep it running when it is left (an extended execution session); started once, it keeps listening.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>

#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.ApplicationModel.ExtendedExecution.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Display.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Input.Preview.Injection.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.System.Threading.h>
#include <winrt/Windows.Foundation.Numerics.h>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <cstdio>
#include <string>
#include <thread>

#pragma comment(lib, "ws2_32.lib")

using namespace winrt;
using namespace Windows::ApplicationModel::Core;
using namespace Windows::ApplicationModel::ExtendedExecution;
using namespace Windows::UI::Core;
using namespace Windows::UI::Input::Preview::Injection;

namespace {

std::atomic<int> gScreenW{1080}, gScreenH{1920};
InputInjector gInjector{nullptr};
ExtendedExecutionSession gSession{nullptr};
// When our own injected touches last ended (GetTickCount64): the window ignores touches until a second after, so a swipe
// never presses the close button or counts as someone touching the screen.
std::atomic<unsigned long long> gInjectedUntil{0};

float at(float v, int side) { return v <= 1.0f ? v * float(side) : v; }

InjectedInputTouchInfo touchInfo(float x, float y, InjectedInputPointerOptions options) {
    InjectedInputTouchInfo info;
    InjectedInputPointerInfo pointer{};
    pointer.PointerId = 1;
    pointer.PointerOptions = options;
    pointer.PixelLocation = {int32_t(x), int32_t(y)};
    info.PointerInfo(pointer);
    info.Contact({int32_t(x) - 2, int32_t(y) - 2, int32_t(x) + 2, int32_t(y) + 2});
    info.Pressure(1.0);
    info.TouchParameters(InjectedInputTouchParameters::Contact | InjectedInputTouchParameters::Pressure);
    return info;
}

void inject(float x, float y, InjectedInputPointerOptions options) {
    gInjector.InjectTouchInput({touchInfo(x, y, options)});
}

void swipe(float x1, float y1, float x2, float y2, int ms) {
    using O = InjectedInputPointerOptions;
    gInjectedUntil = GetTickCount64() + ms + 60000;
    const int steps = std::max(2, ms / 16);
    inject(x1, y1, O::PointerDown | O::InContact | O::InRange | O::New);
    for (int i = 1; i <= steps; i++) {
        Sleep(DWORD(ms / steps));
        const float t = float(i) / float(steps);
        inject(x1 + (x2 - x1) * t, y1 + (y2 - y1) * t, O::Update | O::InContact | O::InRange);
    }
    inject(x2, y2, O::PointerUp);
    gInjectedUntil = GetTickCount64() + 1000;
}

std::string command(const std::string& line) {
    const int w = gScreenW.load(), h = gScreenH.load();
    float a = 0, b = 0, c = 0, d = 0;
    int ms = 300;
    try {
        if (sscanf_s(line.c_str(), "tap %f %f", &a, &b) == 2) {
            swipe(at(a, w), at(b, h), at(a, w), at(b, h), 60);
            return "ok\r\n";
        }
        if (sscanf_s(line.c_str(), "swipe %f %f %f %f %d", &a, &b, &c, &d, &ms) >= 4) {
            swipe(at(a, w), at(b, h), at(c, w), at(d, h), std::min(std::max(ms, 32), 5000));
            return "ok\r\n";
        }
    } catch (hresult_error const& e) {
        char said[96];
        sprintf_s(said, "? injection failed 0x%08X\r\n", unsigned(e.code()));
        return said;
    }
    return "? tap X Y | swipe X1 Y1 X2 Y2 [MS]\r\n";
}

void serve() {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(2323);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (listener == INVALID_SOCKET || bind(listener, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(listener, 2) != 0) return;
    for (;;) {
        SOCKET client = accept(listener, nullptr, nullptr);
        if (client == INVALID_SOCKET) continue;
        std::string line;
        char buf[256];
        int got;
        while ((got = recv(client, buf, sizeof(buf), 0)) > 0) {
            for (int i = 0; i < got; i++) {
                if (buf[i] != '\n' && buf[i] != '\r') {
                    if (line.size() < 200) line += buf[i];
                    continue;
                }
                if (line.empty()) continue;
                const std::string answer = command(line);
                send(client, answer.c_str(), int(answer.size()), 0);
                line.clear();
            }
        }
        closesocket(client);
    }
}

// Keeps the screen awake by itself, with no one on port 2323: every 4 minutes a swipe down the middle and back.
void autoSwipe() {
    for (;;) {
        Sleep(4 * 60 * 1000);
        const float w = float(gScreenW.load()), h = float(gScreenH.load());
        try {
            swipe(w * 0.5f, h * 0.3f, w * 0.5f, h * 0.7f, 400);
            Sleep(300);
            swipe(w * 0.5f, h * 0.7f, w * 0.5f, h * 0.3f, 400);
        } catch (hresult_error const&) {}
    }
}

fire_and_forget keepRunning() {
    gSession = ExtendedExecutionSession();
    gSession.Reason(ExtendedExecutionReason::Unspecified);
    gSession.Description(L"Listens for touches on port 2323");
    co_await gSession.RequestExtensionAsync();
}

// The close button: a faint white square frame with an X, hidden until no one has touched the screen for IDLE_MS, then
// drifting and bouncing off the four edges (as a DVD player's logo does), so it never stays on one spot of the OLED.
// A touch on it closes the app; a touch anywhere else hides it again until the next idle spell.
struct CloseButton {
    static constexpr float SIZE = 72;          // in the window's DIPs
    static constexpr float SPEED = 60;         // DIPs a second: slow enough to tap
    static constexpr ULONGLONG IDLE_MS = 3000;
    Windows::UI::Composition::Compositor compositor{nullptr};
    Windows::UI::Composition::CompositionTarget target{nullptr};
    Windows::UI::Composition::ContainerVisual root{nullptr};
    float x = 40, y = 120, dx = SPEED, dy = SPEED * 0.75f;
    ULONGLONG lastTouch = GetTickCount64(), lastTick = GetTickCount64();
    bool shown = false;

    void create(CoreWindow const& window) {
        using namespace Windows::UI::Composition;
        using namespace Windows::Foundation::Numerics;
        compositor = Compositor();
        target = compositor.CreateTargetForCurrentView();
        root = compositor.CreateContainerVisual();
        root.Size({SIZE, SIZE});
        root.Opacity(0.0f);
        const auto faint = Windows::UI::ColorHelper::FromArgb(255, 235, 235, 235);
        // A frame: a light square with a black square inside.
        auto outer = compositor.CreateSpriteVisual();
        outer.Size({SIZE, SIZE});
        outer.Brush(compositor.CreateColorBrush(faint));
        auto inner = compositor.CreateSpriteVisual();
        inner.Size({SIZE - 8, SIZE - 8});
        inner.Offset({4, 4, 0});
        inner.Brush(compositor.CreateColorBrush(Windows::UI::ColorHelper::FromArgb(255, 0, 0, 0)));
        root.Children().InsertAtTop(outer);
        root.Children().InsertAtTop(inner);
        for (float angle : {45.0f, -45.0f}) {
            auto bar = compositor.CreateSpriteVisual();
            bar.Size({SIZE * 0.55f, 6});
            bar.Brush(compositor.CreateColorBrush(faint));
            bar.CenterPoint({SIZE * 0.275f, 3, 0});
            bar.Offset({SIZE * 0.225f, SIZE / 2 - 3, 0});
            bar.RotationAngleInDegrees(angle);
            root.Children().InsertAtTop(bar);
        }
        target.Root(root);
        window.PointerPressed([this](CoreWindow const&, PointerEventArgs const& e) {
            if (GetTickCount64() < gInjectedUntil.load()) return;
            const auto p = e.CurrentPoint().Position();
            if (shown && p.X >= x && p.X <= x + SIZE && p.Y >= y && p.Y <= y + SIZE) {
                CoreApplication::Exit();
                return;
            }
            lastTouch = GetTickCount64();
        });
        auto dispatcher = window.Dispatcher();
        Windows::System::Threading::ThreadPoolTimer::CreatePeriodicTimer([this, dispatcher](auto&&) {
            dispatcher.RunAsync(CoreDispatcherPriority::Normal, [this] { tick(); });
        }, std::chrono::milliseconds(33));
    }

    void tick() {
        const ULONGLONG now = GetTickCount64();
        const float dt = float(now - lastTick) / 1000.0f;
        lastTick = now;
        const bool want = now - lastTouch >= IDLE_MS;
        if (want != shown) {
            shown = want;
            root.Opacity(shown ? 0.45f : 0.0f);   // faint white on black
        }
        if (!shown) return;
        const auto bounds = CoreWindow::GetForCurrentThread().Bounds();
        x += dx * dt;
        y += dy * dt;
        if (x < 0) { x = 0; dx = std::abs(dx); }
        if (y < 0) { y = 0; dy = std::abs(dy); }
        if (x > bounds.Width - SIZE) { x = bounds.Width - SIZE; dx = -std::abs(dx); }
        if (y > bounds.Height - SIZE) { y = bounds.Height - SIZE; dy = -std::abs(dy); }
        root.Offset({x, y, 0});
    }
};

CloseButton gClose;

struct View : implements<View, IFrameworkView> {
    void Initialize(CoreApplicationView const&) {}
    void Load(hstring const&) {}
    void Uninitialize() {}
    void SetWindow(CoreWindow const&) {}
    void Run() {
        auto display = Windows::Graphics::Display::DisplayInformation::GetForCurrentView();
        gScreenW = int(display.ScreenWidthInRawPixels());
        gScreenH = int(display.ScreenHeightInRawPixels());
        gInjector = InputInjector::TryCreate();
        if (gInjector) gInjector.InitializeTouchInjection(InjectedInputVisualizationMode::Default);
        keepRunning();
        std::thread(serve).detach();
        if (gInjector) std::thread(autoSwipe).detach();
        CoreWindow window = CoreWindow::GetForCurrentThread();
        window.Activate();
        // Full screen: no status bar, no navigation bar (both burn in on the phone's OLED when left on for hours).
        auto view = Windows::UI::ViewManagement::ApplicationView::GetForCurrentView();
        view.FullScreenSystemOverlayMode(Windows::UI::ViewManagement::FullScreenSystemOverlayMode::Minimal);
        view.TryEnterFullScreenMode();
        gClose.create(window);
        window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessUntilQuit);
    }
};

struct Source : implements<Source, IFrameworkViewSource> {
    IFrameworkView CreateView() { return make<View>(); }
};

} // namespace

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    init_apartment();
    CoreApplication::Run(make<Source>());
}
