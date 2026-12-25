// The screen saver, against an AMOLED screen's burn-in: on a phone whenever the screen is on (kept on by Megler -- an app
// running, packages being installed, the flag keep-screen-on -- or by the phone's own timeout setting), on a PC when Megler
// keeps the display on, and one of Megler's own screens -- the Library, an app's page, Settings, the install
// screens, the busy overlay of an app not drawn yet -- has had no touch for the minutes Settings say (Screen Saver, 2 where
// nothing is set), the whole screen goes black but for Megler's mark, which drifts across it at a slow, even speed,
// bounces off the edges and takes another colour at each, as the DVD players' screen saver of old did (shell/ScreenSaver.h
// has its clock and its path). Nothing else is lit and nothing stays in one place; on a phone the status bar and the
// navigation bar go while it is up. The display request stays as it was: the screen stays on, the Device Portal and the
// tests awake.
//
// Any touch, key, mouse wheel or Back takes it away and leaves the screen as it was: the touch that does so goes no
// further (the saver's layer keeps it until the finger is lifted). On a phone over a running app's own window too, once
// nothing has touched it for the time set -- but not over an app that keeps the screen on itself (a video, a game), whose
// picture is meant to be looked at untouched; an app whose window first comes in front while the saver is up takes it
// away. On a PC never over an app's window. The flag ui-saver shows it at once (ui/UiShots.h).
//
// Light: the mark's visual is moved by an animation of Windows' compositor (Windows.UI.Composition), a stretch at a time
// from edge to edge; the UI thread wakes only at each bounce, for the next stretch and the colour. Gone, nothing of it
// runs. It says in the log what Megler's process took of the processor while it was up, at 1, 2, 4, 8... minutes and when
// it goes, beside what it took in the time without input before it. The page under it is not refreshed meanwhile
// (AppShell::poll). The flag saver-still leaves the mark where it is first put, to measure what the motion costs.
#pragma once

#include "shell/ScreenSaver.h"

#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>

#include <chrono>
#include <functional>
#include <string>

namespace megler::app::ui {

class ScreenSaver {
public:
    /// Over `root` (the window's grid of three rows), above everything in it. `changed`: it came or went, and the phone's
    /// bars are to be hidden or shown again (AppShell::refreshChrome, which asks hidesBars).
    ScreenSaver(winrt::Windows::UI::Xaml::Controls::Grid root, std::function<void()> changed);

    /// Input to the window, any: the time without it starts again.
    void input();
    /// At every poll (UI thread). `eligible`: one of Megler's own screens is in front while Megler keeps the display on;
    /// `over`, what that screen is, for the log. Shows the saver once its time has come; while it is up, says what it costs.
    void poll(bool eligible, const std::string& over);
    /// Shown at once, whatever the clock says (the flag ui-saver).
    void show(const std::string& why);
    /// Taken away, the screen as it was. `why` for the log.
    void dismiss(const std::string& why);
    /// Up now (a touch that took it away and is still down counts as gone).
    bool shown() const { return shown_; }
    /// The phone's bars hidden for it: up, on a phone.
    bool hidesBars() const;
    /// A picture of the window is being taken (ui-shot, which renders XAML's own tree, not the compositor's offset): the
    /// mark held where it is by its XAML transform while `hold`, then set off again from there.
    void holdForPicture(bool hold);

private:
    struct Cpu {
        uint64_t at = 0, process = 0, thread = 0; // ms of the clock; ms of the processor, the process's and this thread's
    };
    static Cpu cpuNow();
    static std::string cpuBetween(const Cpu& from, const Cpu& to);

    void build();
    /// The room or the mark's size changed: set off, or on from where it is.
    void layout();
    /// The next stretch of the path, animated; after a bounce, in its new colour.
    void nextStretch();
    /// The compositor's animation stopped, and the batch of the stretch it was let be.
    void stopMotion();
    /// Where the mark is now along its stretch.
    void whereNow(double& x, double& y) const;
    /// The layer out of the window (once no finger that took the saver away is down on it).
    void remove();
    /// `work` of an event handler's: what it throws said, and the saver taken away, rather than the app ended.
    void guarded(const char* what, const std::function<void()>& work);

    winrt::Windows::UI::Xaml::Controls::Grid root_{nullptr};
    std::function<void()> changed_;
    screenSaver::IdleClock clock_;
    bool shown_ = false;
    bool held_ = false;     // a finger (or a button) that took it away is still down on the layer
    uint64_t heldSince_ = 0;
    bool moving_ = false;   // the mark has been set off in this showing
    bool still_ = false;    // the flag saver-still: no motion (a diagnosis of what it costs)
    const char* step_ = ""; // how far build() came, for the log when it fails
    uint64_t shownAt_ = 0;
    Cpu idleFrom_, shownFrom_, reportFrom_;
    uint64_t idleSampled_ = 0; // the clock's since() idleFrom_ was taken for
    uint64_t nextReport_ = 0;  // ms of the clock
    int reports_ = 0;
    bool mouseSeen_ = false;
    winrt::Windows::Foundation::Point mouseAt_{};
    screenSaver::Motion motion_;
    screenSaver::Segment stretch_;
    std::chrono::steady_clock::time_point stretchAt_{};
    double roomW_ = -1, roomH_ = -1;

    winrt::Windows::UI::Xaml::Controls::ContentControl layer_{nullptr};
    winrt::Windows::UI::Xaml::Controls::Grid area_{nullptr};
    winrt::Windows::UI::Xaml::Controls::StackPanel mark_{nullptr};
    winrt::Windows::UI::Xaml::Media::TranslateTransform move_{nullptr};
    winrt::Windows::UI::Xaml::Media::SolidColorBrush colour_{nullptr};
    winrt::Windows::UI::Composition::Visual visual_{nullptr}; // the mark's, which the compositor moves
    winrt::Windows::UI::Composition::Compositor compositor_{nullptr};
    winrt::Windows::UI::Composition::CompositionEasingFunction linear_{nullptr};
    unsigned stretchNumber_ = 0; // the stretch going on: a batch that completes for another is let be
    double heldAt_[2] = {0, 0};  // where the mark was held for a picture
};

} // namespace megler::app::ui
