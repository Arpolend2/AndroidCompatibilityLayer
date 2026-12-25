// The screen of a running app: megler_window_host (core/include/megler.h) over a
// XAML SwapChainPanel.
//
// ANGLE makes the Direct3D 11 device; this makes a composition swap chain on
// that same device -- at feature level 9_3, where most of these phones stop,
// two devices cannot share a texture -- and gives it to the panel. Each frame
// the app has rendered into the target texture handed out here, and present()
// copies that to the back buffer and presents. Nothing else is ever done on
// the device context: its pipeline state is ANGLE's.
//
// What gecko-w10m and podium-w10m learned getting a swap chain onto this
// panel on these phones, kept here:
//
//  * A DXGI 1.2 composition swap chain: FLIP_SEQUENTIAL, B8G8R8A8_UNORM and
//    three buffers -- with two, a frame that took a little longer than a
//    refresh waited for the next one and everything ran at 30 fps.
//  * ISwapChainPanelNative::SetSwapChain only ever on the panel's own (UI)
//    thread: from another thread it "works" and corrupts the system
//    compositor, which kills the app a moment later inside CoreUIComponents.
//    The callbacks arrive on the app's render thread, so attach_device posts
//    that one call to the UI thread and waits for it.
//  * XAML shows swap-chain pixels as logical units, so the chain carries a
//    matrix transform (IDXGISwapChain2) that scales its buffers -- the size
//    of the app's surface, not of the panel -- onto the panel, letterboxed if
//    the two differ in shape.
//
// The picture arrives upside down (row 0 of the target is the bottom of the
// image, OpenGL's convention kept through the copy). The swap chain's
// transform takes only scale and translation, and whether a negative scale
// passes is not something to find out on a phone; the panel is flipped
// instead, with a XAML ScaleTransform (PlayerScreen), which the compositor
// applies to the swap chain's visual like to any other.
//
// An app whose user interface is Java draws no OpenGL: its views are drawn in
// memory (player/GfxHost.h) and each finished picture of the whole window
// arrives through present_pixels, on the app's main thread, top row first.
// (One that draws with OpenGL ES on a view as well has its window composed
// by the core, the views over the GL frames read back, and the pictures
// come the same way, from the thread that swapped a frame too.)
// There is no ANGLE then and no device to share, so the device is this
// class's own, made when the first picture comes; from there on the picture
// takes the way a game's frame takes -- the same swap chain on the panel, the
// same target texture copied to the back buffer, the same scaling and the
// same screenshot. So that all of that stays as it is, the picture is put
// into the target texture bottom row first, which is how a game's frame lies
// in it: the panel's flip then shows it the right way up, and a touch needs
// no other arithmetic than a game's. Such an app shows a picture only when
// something changed, so the last one is shown again by the UI thread when
// the panel's size changes (a game's next frame does that by itself); the
// device context is then used by two threads, one at a time, under a lock
// that nothing of a game's ever takes.
//
// Where the app's views are drawn on the graphics processor (GfxHost), the
// device is GfxHost's, not one of this class's own: the window's picture is
// then drawn into the target texture there, the changed part flipped into
// place by Direct2D (GfxHost::setWindow, megler_gfx_host.present), and shown
// from it without ever being read back into memory. Direct2D uses that
// device's context from the app's threads, so every use of it here is under
// Direct2D's lock (DeviceLock). Nothing here waits for the graphics
// processor: the swap chain keeps its three buffers, and a frame latency of
// two (IDXGIDevice1::SetMaximumFrameLatency) is what makes Present hold the
// app's thread when it runs ahead of the display.
//
// Once that has shown a picture, the next ones go straight into the swap
// chain's back buffer (backTarget, GfxHost::Window::back), with no copy of the
// whole picture from the target at every frame: the buffers take turns, so
// each has the picture three back, and GfxHost draws into it the parts the
// two pictures since changed with this one's (the whole picture until three
// in a row have gone that way, directAge_). The target is then not the
// picture: a screenshot is taken from the back buffer as the next picture is
// shown, the UI thread does not show the last one again at another panel
// size (the next picture does), and the target's way gets the whole picture
// when it is taken again. The flag gfx-window-copy keeps the target's way.
// Every five seconds the log says how the pictures went, how long Present
// held the thread, and at how many of them the graphics processor had not
// finished the picture before (an event query).
//
// Every picture the app hands over is counted as it comes, whichever way it
// came and whatever Present says of it (pictures()): the player's busy
// overlay goes with the first, and the first is said in the log -- the way it
// came, its size, how long after Play, and whether Present put it on the
// screen -- and told to the player at once (onFirstPicture), not at its next
// poll. An Xbox's player stayed on "Starting <app>..." while the app drew
// (0.1.0.671), and the app's picture showed for a moment as it was closed:
// the overlay went by the count of Presents that had succeeded, and nothing in
// the log said whether a picture had come at all, nor how.
//
// One WindowHost lives from Play to the end of the process: one app runs per
// process, and the core may call it for as long as the app's threads live.
#pragma once

#include "megler.h"
#include "player/GfxHost.h"

#if MG_MOBILE_GRAPHICS
#include <atomic>
#include <functional>
#else
#include <d2d1_1.h>
#include <d3d11_1.h>
#include <dxgi1_3.h>

#include <atomic>
#include <functional>
#include <memory>
#endif
#include <mutex>
#include <string>
#include <vector>

namespace megler::app {

class WindowHost {
public:
    struct Rect {
        float x = 0, y = 0, width = 0, height = 0;
    };
    /// The largest rectangle with the content's shape centred in the area.
    /// Used for the swap chain's transform (in panel DIPs) and for mapping
    /// touches back, so the two can never disagree.
    static Rect letterbox(float areaWidth, float areaHeight, float contentWidth, float contentHeight);

    /// UI thread. `width` x `height` is the surface the app is about to be
    /// given (megler_run_config), the swap chain's first size. A null panel
    /// (the shell's test program, which has no XAML) makes swap chains that
    /// are presented to and never shown, as the flag no-panel does.
    WindowHost(winrt::Windows::UI::Xaml::Controls::SwapChainPanel const& panel, int width, int height);
    WindowHost(const WindowHost&) = delete;
    WindowHost& operator=(const WindowHost&) = delete;

    /// The callbacks for megler_run_config.window, with this as their user.
    megler_window_host callbacks();
    /// Where GfxHost shows the window's pictures it drew on the graphics
    /// processor (GfxHost::setWindow): this window's target texture.
    GfxHost::Window gfxWindow();

    /// UI thread: the panel's size in DIPs, at first and whenever it changes.
    void setPanelSize(float width, float height);
#if MG_MOBILE_GRAPHICS
    // Xbox lifecycle calls are inert on the phone.
    void retryPanelPresent() {}
    void setPresentationPaused(bool) {}
    void trimOwnDevice() {}
    void detachPanel() {}
    void logXboxStartupStats() {}
#else
    /// UI thread: retry a resize that raced with the app's last frame.
    void retryPanelPresent();
    /// Pause swap-chain presentation during Xbox visibility and suspension transitions.
    void setPresentationPaused(bool paused);
    /// Release temporary driver allocations for the shell-owned device during suspension.
    void trimOwnDevice();
    /// Stop presentation and release the panel's swap chain on its UI thread. Callable from any thread.
    void detachPanel();
    /// Delayed startup diagnostics for views drawn on GfxHost's device.
    void logXboxStartupStats();
#endif

    /// The surface the app draws to, in pixels: megler_run_config's until the
    /// app has made its window surface, then that one's.
    int surfaceWidth() const { return surfaceWidth_.load(); }
    int surfaceHeight() const { return surfaceHeight_.load(); }
    /// Frames presented so far.
    uint32_t presented() const { return presented_.load(); }

    /// How a picture of the app's reached this window.
    enum class Way {
        game,       // a frame an engine rendered into the target texture with ANGLE (megler_window_host.present)
        memory,     // a Java app's views drawn in memory (present_pixels)
        memoryPart, // ... of which a part had changed (present_pixels_part)
        gpu,        // drawn on the graphics processor into the target, and copied to the swap chain (GfxHost's window)
        gpuDirect,  // drawn on the graphics processor straight into the swap chain's buffer
    };
    /// The way's words, for the log: "drawn in memory (present_pixels)".
    static const char* wayName(Way way);
    /// What is known of the app's first picture.
    struct FirstPicture {
        bool came = false;
        Way way = Way::game;
        int width = 0, height = 0;
        double ms = 0;            // after this window was made (Play)
        bool tried = false;       // the window has tried to show it (below)
        HRESULT result = S_OK;    // ... and what its Present said; S_FALSE: it was not presented (why)
        std::string why;          // when S_FALSE
        bool shown = false;       // a picture of the app's is on the screen (this one, or a later one)
        double shownMs = 0;       // since when
    };
    FirstPicture firstPicture();
    /// Pictures the app has handed over so far, however they came and whether or not Present put them on the screen:
    /// the player's busy overlay is up until the first.
    uint32_t pictures() const { return pictures_.load(); }
    /// Any thread: `f` is called once, on the thread the app's first picture came on, as soon as the window has tried
    /// to show it (at once, when that has happened already). It is called with the window's own locks held, so it may only
    /// post elsewhere: the player posts to the UI thread.
    void onFirstPicture(std::function<void()> f);
    /// Where the window stands, for the player's line when no picture has come: the device and its owner, the swap
    /// chain, the pictures and what the Presents said, the panel's size.
    std::string state();
    /// On-demand gesture measurement; intervals between successful Present calls.
    void startFrameSample();
    std::vector<double> endFrameSample();
    /// Any thread: the next frame the app presents is also written to this
    /// file, as a BMP at half its size. For a run nobody watches (the auto
    /// run's "shots"): what was on the screen, to be fetched with the logs.
    /// A Java app's last picture is written at once: it may show no other.
    void requestScreenshot(std::wstring path);
    /// "1280x720, Direct3D 11_0" once ANGLE's device is attached.
    std::string description();

private:
    static bool attachDevice(void* user, void* device);
    static void* acquireTarget(void* user, int width, int height);
    static void present(void* user);
    static void releaseTarget(void* user);
    static void presentPixels(void* user, const void* pixels, int width, int height, int stride);
    static void presentPixelsPart(void* user, const void* pixels, int width, int height, int stride, int x, int y, int partWidth, int partHeight);

    // All on the app's render thread.
    bool attach(ID3D11Device* device);
    bool createSwapChain(unsigned width, unsigned height);
#if MG_MOBILE_GRAPHICS
    ID3D11Texture2D* acquire(int width, int height);
    /// The target to the back buffer, and Present. What Present said; S_FALSE when there was nothing to present with, and
    /// then why in `notPresented`.
    HRESULT presentFrame(const char** notPresented = nullptr);
#else
    HRESULT bindSwapChainToPanel(const winrt::com_ptr<IDXGISwapChain1>& chain, std::string* onPanel = nullptr);
    ID3D11Texture2D* acquire(int width, int height);
    /// The target to the back buffer, and Present. What Present said; S_FALSE when there was nothing to present with, and
    /// then why in `notPresented`.
    HRESULT presentFrame(const char** notPresented = nullptr);
    HRESULT copyToBackBuffer();
    bool noteDeviceLoss(HRESULT hr, const char* operation);
    HRESULT submitFrame(UINT interval, UINT flags = 0);
    HRESULT prepareXboxCopy();
    void resetXboxCopy();
    HRESULT copyXboxFrame();
#endif
    /// A picture came the way `way` says (counted: pictures()); the first is kept (firstPicture).
    void came(Way way, int width, int height);
    /// The window tried to show the picture that came last, and Present said `result` (S_FALSE: not presented, `why`):
    /// for the first picture, the log's line and the player's hook (onFirstPicture).
    void tried(HRESULT result, const char* why = nullptr);
    /// A Present put a picture of the app's on the screen: the first time, the log says so if the first picture's own did
    /// not (`how`: which Present).
    void shownNow(const char* how);
    /// After a Present that went: the counts, the frame sample, and every five seconds a line in the log. `direct`: the
    /// picture was drawn straight into the back buffer; else copied there, taking `copyTicks`.
    void afterPresent(bool direct, uint64_t copyTicks, uint64_t presentTicks);
    /// Before a Present: whether the graphics processor has finished the picture before (counted), and then the marker
    /// for the next one to ask about (markShown), which the Present hands over with the picture.
    void checkGpu();
    /// A Present failed with `hr`: where that says the device is lost, GfxHost is told of its own device, and this class's
    /// own is made again for the next picture (checkDevice).
    void deviceFailed(HRESULT hr);
    void markShown();
    /// From `from`, or the target when null.
    void writeScreenshot(const std::wstring& path, ID3D11Texture2D* from = nullptr);
    void applyTransform();
#if !MG_MOBILE_GRAPHICS
    void replayResizeAfterFrame();
#endif
    void describe();

    // A Java app's pictures (present_pixels): on the app's main thread, or
    // on a thread of its that swaps OpenGL ES frames (the core composes the
    // window then, and calls one at a time), but for showAgain, which is the
    // UI thread's. All of it under pixelsMutex_.
    void showPixels(const void* pixels, int width, int height, int stride, Way way = Way::memory);
    void showPixelsPart(const void* pixels, int width, int height, int stride, int x, int y, int partWidth, int partHeight);
    bool makeOwnDevice(unsigned width, unsigned height);
    void showAgain();
    void writePixelsShot(const std::wstring& path);
    // ... and those GfxHost draws on the graphics processor (gfxWindow), on the thread that draws them.
    static ID3D11Texture2D* gfxTarget(void* user, int width, int height);
#if MG_MOBILE_GRAPHICS
    static void gfxShow(void* user);
    static ID3D11Texture2D* gfxBack(void* user, int width, int height, int* age);
    static void gfxShowBack(void* user);
    ID3D11Texture2D* pictureTarget(int width, int height);
    void showTarget();
    ID3D11Texture2D* backTarget(int width, int height, int* age);
    void showBackBuffer();
    /// Before a Java app's picture: the device its swap chain is on let go of where it is gone -- GfxHost's lost, or replaced by
    /// a new one (GfxHost::deviceGeneration), or this class's own lost (a Present said so) -- for the picture to make one again.
    void checkDevice();
    /// Everything made on the device goes (`line` says why, in the log), and the next picture makes a device again
    /// (makeOwnDevice): GfxHost's where it draws on the graphics processor, else one of this class's own.
    void leaveDevice(const char* line);
    struct DeviceLock;

    winrt::Windows::UI::Xaml::Controls::SwapChainPanel panel_{nullptr};
    winrt::Windows::UI::Core::CoreDispatcher dispatcher_{nullptr};

    winrt::com_ptr<ID3D11Device> device_;
    winrt::com_ptr<ID3D11DeviceContext> context_;
    winrt::com_ptr<IDXGISwapChain1> swapChain_;
    winrt::com_ptr<IDXGISwapChain2> swapChain2_;
    winrt::com_ptr<ID3D11Texture2D> backBuffer_;
    winrt::com_ptr<ID3D11Texture2D> target_;
    D3D_FEATURE_LEVEL featureLevel_ = D3D_FEATURE_LEVEL_9_1;
    unsigned bufferWidth_ = 0, bufferHeight_ = 0;
    HRESULT lastPresentError_ = S_OK;

    // Written on the UI thread, read on the render thread.
    std::atomic<float> panelWidth_{0}, panelHeight_{0};
    std::atomic<bool> transformDirty_{true};
#else
    static void gfxShow(void* user, ID3D11Texture2D* texture);
    static ID3D11Texture2D* gfxBack(void* user, int width, int height, int* age);
    static void gfxShowBack(void* user);
    ID3D11Texture2D* pictureTarget(int width, int height);
    void showTarget(ID3D11Texture2D* texture);
    ID3D11Texture2D* backTarget(int width, int height, int* age);
    void showBackBuffer();
    /// The device was GfxHost's and is lost (or GfxHost's was made again after a loss), or this class's own is lost: everything
    /// made on it goes, and the next picture makes a device again. `backToDrawing`: also when GfxHost draws on the graphics
    /// processor again while the pictures are on a device of this class's own.
    void recoverWindowDevice(bool backToDrawing = false);
    void setOwnTrimDevice(winrt::com_ptr<IDXGIDevice3> device);
    struct DeviceLock;

    winrt::Windows::UI::Xaml::Controls::SwapChainPanel panel_{nullptr};
    winrt::Windows::UI::Core::CoreDispatcher dispatcher_{nullptr};
    struct PanelLifetime {
        std::atomic<bool> closing{false};
        bool detached = false; // panel UI thread only
    };
    // Dispatcher callbacks may outlive the host.
    std::shared_ptr<PanelLifetime> panelLifetime_ = std::make_shared<PanelLifetime>();

    // Suspension can take this snapshot without waiting for a resize or a panel callback.
    std::mutex trimDeviceMutex_;
    winrt::com_ptr<IDXGIDevice3> ownTrimDevice_;
    winrt::com_ptr<ID3D11Device> device_;
    winrt::com_ptr<ID3D11DeviceContext> context_;
    winrt::com_ptr<IDXGISwapChain1> swapChain_;
    winrt::com_ptr<IDXGISwapChain2> swapChain2_;
    winrt::com_ptr<ID3D11Texture2D> backBuffer_;
    winrt::com_ptr<ID3D11Texture2D> target_;
    winrt::com_ptr<ID3D11Texture2D> angleTarget_; // Keeps the borrowed acquire_target result alive until release_target or replacement.
    winrt::com_ptr<ID2D1DeviceContext> xboxCopyContext_;
    winrt::com_ptr<ID3DDeviceContextState> xboxCopyState_;
    winrt::com_ptr<ID2D1Bitmap1> xboxCopyInput_;
    winrt::com_ptr<ID2D1Bitmap1> xboxCopyOutput_;
    HRESULT lastCopyError_ = S_OK;
    D3D_FEATURE_LEVEL featureLevel_ = D3D_FEATURE_LEVEL_9_1;
    unsigned bufferWidth_ = 0, bufferHeight_ = 0;
    HRESULT lastPresentError_ = S_OK;
    HRESULT deviceRemoved_ = S_OK;   // guarded by pixelsMutex_

    // Written together on the UI thread and read under descriptionMutex_.
    float panelWidth_ = 0, panelHeight_ = 0;
    std::atomic<bool> transformDirty_{true};
    std::atomic<bool> presentationPaused_{false};
#endif

    std::atomic<int> surfaceWidth_, surfaceHeight_;
    std::atomic<uint32_t> presented_{0};

    // The pictures as they came (came, tried, shownNow), and what the player and its line when none has come are told.
    const uint64_t created_;                  // when this window was made (QueryPerformanceCounter)
    std::atomic<uint32_t> pictures_{0};
    std::atomic<bool> firstTried_{false}, shownOnce_{false};
    std::mutex firstMutex_;                   // the two below
    FirstPicture first_;
    std::function<void()> firstHook_;
    std::atomic<uint32_t> presentsFailed_{0};
    std::atomic<HRESULT> lastFailure_{S_OK};
    std::atomic<int> swapChainState_{0};      // 0 none made yet, 1 made, -1 the last try failed (problem_ says why)
    std::string problem_;                     // under descriptionMutex_
    /// The flag "fail-present" (WindowHost.cpp): Present is not called, and taken as failed.
    bool failPresent_ = false;
    std::atomic<bool> samplingFrames_{false};
    std::mutex frameSampleMutex_;
    uint64_t frameSampleLast_ = 0;
    std::vector<double> frameSampleMs_;
    /// The flag "no-present" (WindowHost.cpp): frames are counted and dropped.
    bool noPresent_ = false;
    std::mutex descriptionMutex_;
    std::string description_;
    std::mutex shotMutex_;
    std::wstring shotPath_;
    std::atomic<bool> shotWanted_{false};

    /// Whose device it is, for the log: ANGLE's, or this class's own. (Read by state(), on the UI thread.)
    std::atomic<const char*> deviceOwner_{"ANGLE's"};
#if MG_MOBILE_GRAPHICS
    // A Java app's pictures. pixelsMutex_ guards the device context while
    // pictures are shown through it; a game never takes it.
    std::mutex pixelsMutex_;
#else
    // Serializes host callbacks and panel replay. Producers can draw into the target outside this lock.
    std::mutex pixelsMutex_;
    bool targetReadyForReplay_ = false;    // only a completed compositor frame or pixel upload can be replayed
#endif
    std::atomic<bool> showsPixels_{false}; // the device is this class's own and a picture has been shown
    int ownDeviceState_ = 0;                // 0 not tried, 1 made, -1 cannot be
    std::vector<uint8_t> flipped_;          // the picture, bottom row first: what goes into the target texture
    int flippedWidth_ = 0, flippedHeight_ = 0;
    bool flippedStale_ = false;             // GfxHost drew into the texture since: flipped_ is not the picture any more
    bool sharedDevice_ = false;             // the device is GfxHost's: its context is used under Direct2D's lock
    unsigned gfxGeneration_ = 0;            // ... and which of GfxHost's (GfxHost::deviceGeneration)
    std::atomic<bool> deviceGone_{false};   // a Present on this class's own device said the device was lost
    uint64_t picturesDropped_ = 0;

    // GfxHost's pictures straight into the back buffer (backTarget).
    bool directOff_ = false;                // the flag gfx-window-copy: the target's way only
    std::atomic<int> directAge_{0};         // pictures in a row that went straight in since anything else was shown, at most 3
    std::atomic<bool> showsDirect_{false};  // the last picture went straight in: the target is not the picture

    // What the log says of the pictures every five seconds (the threads that present, one at a time).
    winrt::com_ptr<ID3D11Query> doneQuery_; // an event after the last Present: done, the graphics processor had finished it
    bool queryIssued_ = false, queryFailed_ = false;
    uint64_t statsFrom_ = 0, statsCopyTicks_ = 0, statsPresentTicks_ = 0;
    uint32_t statsDirect_ = 0, statsCopied_ = 0, statsGpuBehind_ = 0, statsChecked_ = 0;
};

} // namespace megler::app
