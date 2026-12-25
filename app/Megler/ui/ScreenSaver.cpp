#include "pch.h"

#include "ui/ScreenSaver.h"

#include "shell/Files.h"
#include "shell/Platform.h"
#include "shell/Settings.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "ui/Theme.h"

#include <winrt/Windows.Devices.Input.h>

#include <cmath>

namespace megler::app::ui {

using namespace winrt;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using namespace winrt::Windows::UI::Xaml::Input;
using namespace winrt::Windows::UI::Xaml::Media;
using winrt::Windows::Devices::Input::PointerDeviceType;

namespace {

uint64_t milliseconds(const FILETIME& t) { return ((uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 10000; }

/// "2 min 05 s", "40 s".
std::string span(uint64_t ms) {
    const unsigned long long s = ms / 1000;
    return s >= 60 ? format("%llu min %02llu s", s / 60, s % 60) : format("%llu s", s);
}

/// The mark's side, in view pixels, and the word's size beside it.
constexpr double markSide = 44, wordSize = 34;

} // namespace

ScreenSaver::Cpu ScreenSaver::cpuNow() {
    Cpu cpu;
    cpu.at = GetTickCount64();
    FILETIME created{}, ended{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user)) cpu.process = milliseconds(kernel) + milliseconds(user);
    if (GetThreadTimes(GetCurrentThread(), &created, &ended, &kernel, &user)) cpu.thread = milliseconds(kernel) + milliseconds(user);
    return cpu;
}

std::string ScreenSaver::cpuBetween(const Cpu& from, const Cpu& to) {
    if (from.at == 0 || to.at <= from.at) return "the processor's time not measured";
    // (Windows counts a thread's time at each tick of its clock, some 15.6 ms: over minutes that is near enough.)
    const double wall = double(to.at - from.at), process = double(to.process - from.process), thread = double(to.thread - from.thread);
    return format("Megler's process took %.2f s of the processor (%.2f%% of one core), its UI thread %.2f s (%.2f%%)", process / 1000,
                  100 * process / wall, thread / 1000, 100 * thread / wall);
}

ScreenSaver::ScreenSaver(Grid root, std::function<void()> changed) : root_(std::move(root)), changed_(std::move(changed)) {}

bool ScreenSaver::hidesBars() const { return shown_ && platform::isMobile(); }

void ScreenSaver::input() { clock_.input(GetTickCount64()); }

void ScreenSaver::poll(bool eligible, const std::string& over) {
    const uint64_t now = GetTickCount64();
    // A finger that took it away whose lifting was never told: the layer goes all the same.
    if (held_ && !shown_ && now - heldSince_ > 3000) remove();
    if (shown_) {
        if (now >= nextReport_) {
            const Cpu cpu = cpuNow();
            shellLog::write(format("screen saver: up %s, %d bounces; in the last %s ", span(now - shownAt_).c_str(), motion_.bounces(),
                                   span(cpu.at - reportFrom_.at).c_str()) +
                            cpuBetween(reportFrom_, cpu));
            reportFrom_ = cpu;
            // At 1, 2, 4, 8... minutes: a few lines in an hour, however long it is up.
            ++reports_;
            nextReport_ = shownAt_ + (uint64_t(60000) << (reports_ < 16 ? reports_ : 16));
        }
        return;
    }
    const int minutes = screenSaver::minutesOf(settings::get(settings::screenSaver, ""));
    const bool due = clock_.due(now, eligible, minutes);
    // What the process took while there was no input, for the log's comparison once the saver is up.
    if (clock_.since() != idleSampled_) {
        idleSampled_ = clock_.since();
        idleFrom_ = cpuNow();
    }
    if (!due) return;
    // The phone's keyboard up: someone is typing, and its keys are not the window's touches.
    try {
        if (winrt::Windows::UI::ViewManagement::InputPane::GetForCurrentView().OccludedRect().Height > 0) {
            clock_.input(now);
            return;
        }
    } catch (const hresult_error&) {
    }
    show(format("after %d min without input, over ", minutes) + over);
}

void ScreenSaver::show(const std::string& why) {
    if (shown_ || !root_) return;
    // (A layer still kept for a finger that took the last one away goes first.)
    if (layer_) remove();
    const uint64_t now = GetTickCount64();
    shown_ = true;
    moving_ = false;
    mouseSeen_ = false;
    roomW_ = roomH_ = -1;
    shownAt_ = now;
    motion_ = screenSaver::Motion(uint32_t(now * 2654435761u) ^ 0x9E3779B9u);
    // (The flag saver-still: the mark put somewhere and left there, for measuring what its motion costs; a diagnosis only.)
    still_ = files::exists(platform::localStateDirectory() + L"\\flags\\saver-still");
    try {
        build();
        step_ = "the window";
        root_.Children().Append(layer_);
    } catch (const hresult_error& e) {
        // (0.1.0.768: a z-index past XAML's million was refused, and the saver stood "up" with nothing of it shown.)
        shown_ = false;
        shellLog::write(format("screen saver: could not be shown, at %s (0x%08X %s)", step_, unsigned(e.code()), narrow(e.message()).c_str()));
        try {
            remove();
        } catch (const hresult_error&) {
        }
        clock_.input(now);
        if (changed_) changed_();
        return;
    }
    shownFrom_ = reportFrom_ = cpuNow();
    reports_ = 0;
    nextReport_ = now + 60000;
    std::string line = "screen saver: shown " + why + (still_ ? " (still, by the flag saver-still)" : "");
    if (idleFrom_.at && shownFrom_.at - idleFrom_.at >= 10000)
        line += "; in the " + span(shownFrom_.at - idleFrom_.at) + " without input before it, " + cpuBetween(idleFrom_, shownFrom_);
    shellLog::write(line);
    if (changed_) changed_();
}

void ScreenSaver::dismiss(const std::string& why) {
    if (!shown_) return;
    shown_ = false;
    moving_ = false;
    const uint64_t now = GetTickCount64();
    shellLog::write("screen saver: gone (" + why + ") after " + span(now - shownAt_) + format(", %d bounces; ", motion_.bounces()) +
                    cpuBetween(shownFrom_, cpuNow()));
    clock_.input(now);
    try {
        stopMotion();
        if (held_) {
            // The finger that took it away is still down: the layer stays, see-through and empty, so that what is under it
            // is not touched by it, until it is lifted.
            if (area_) area_.Background(brush(withAlpha(rgb(0x000000), 0)));
            if (mark_) mark_.Visibility(Visibility::Collapsed);
        } else {
            remove();
        }
    } catch (const hresult_error& e) {
        shellLog::write(format("screen saver: taking it away failed (0x%08X %s)", unsigned(e.code()), narrow(e.message()).c_str()));
        try {
            if (layer_) layer_.Visibility(Visibility::Collapsed);
            remove();
        } catch (const hresult_error&) {
        }
    }
    if (changed_) changed_();
}

void ScreenSaver::remove() {
    held_ = false;
    if (layer_ && root_) {
        uint32_t at = 0;
        if (root_.Children().IndexOf(layer_, at)) root_.Children().RemoveAt(at);
    }
    layer_ = nullptr;
    area_ = nullptr;
    mark_ = nullptr;
    move_ = nullptr;
    colour_ = nullptr;
    visual_ = nullptr;
    compositor_ = nullptr;
    linear_ = nullptr;
}

void ScreenSaver::build() {
    // A control, to have the keyboard's focus while it is up: a key that takes it away is its own, not the button's that had
    // the focus. Above every other child of the window's grid (a dialog that comes while it is up is put under it).
    step_ = "the layer";
    layer_ = ContentControl();
    layer_.IsTabStop(true);
    try {
        layer_.UseSystemFocusVisuals(false);
    } catch (const hresult_error&) {
    }
    layer_.HorizontalAlignment(HorizontalAlignment::Stretch);
    layer_.VerticalAlignment(VerticalAlignment::Stretch);
    layer_.HorizontalContentAlignment(HorizontalAlignment::Stretch);
    layer_.VerticalContentAlignment(VerticalAlignment::Stretch);
    Grid::SetRowSpan(layer_, 3);
    // (XAML refuses a z-index past a million, E_INVALIDARG: 0.1.0.768 asked for 2^20. Refused all the same, the layer is the
    // grid's last child, above the rest but a dialog that comes after it.)
    try {
        Canvas::SetZIndex(layer_, 100000);
    } catch (const hresult_error& e) {
        shellLog::write(format("screen saver: its z-index was refused (0x%08X)", unsigned(e.code())));
    }

    area_ = Grid();
    area_.Background(brush(rgb(0x000000)));
    colour_ = SolidColorBrush(rgb(screenSaver::colours[motion_.colour()]));

    step_ = "the mark";
    // Megler's mark, as its tiles have it (Assets/make-assets.ps1): an M of round strokes with a dot under its middle, in a
    // square of 44, and the word beside it; all of it in the one colour, as the DVD logo was.
    mark_ = StackPanel();
    mark_.Orientation(Orientation::Horizontal);
    mark_.HorizontalAlignment(HorizontalAlignment::Left);
    mark_.VerticalAlignment(VerticalAlignment::Top);
    move_ = TranslateTransform();
    mark_.RenderTransform(move_);
    Grid icon;
    icon.Width(markSide);
    icon.Height(markSide);
    icon.VerticalAlignment(VerticalAlignment::Center);
    Shapes::Polyline m;
    const double strokes[][2] = {{0.14, 0.80}, {0.14, 0.20}, {0.50, 0.60}, {0.86, 0.20}, {0.86, 0.80}};
    for (const auto& point : strokes) m.Points().Append(winrt::Windows::Foundation::Point{float(point[0] * markSide), float(point[1] * markSide)});
    m.Stroke(colour_);
    m.StrokeThickness(0.15 * markSide);
    m.StrokeLineJoin(PenLineJoin::Round);
    m.StrokeStartLineCap(PenLineCap::Round);
    m.StrokeEndLineCap(PenLineCap::Round);
    icon.Children().Append(m);
    Shapes::Ellipse dot;
    const double r = 0.075 * markSide;
    dot.Width(2 * r);
    dot.Height(2 * r);
    dot.Fill(colour_);
    dot.HorizontalAlignment(HorizontalAlignment::Left);
    dot.VerticalAlignment(VerticalAlignment::Top);
    dot.Margin(ThicknessHelper::FromLengths(0.50 * markSide - r, 0.86 * markSide - r, 0, 0));
    icon.Children().Append(dot);
    mark_.Children().Append(icon);
    auto word = text("Megler", wordSize, weightMedium());
    word.Foreground(colour_);
    word.VerticalAlignment(VerticalAlignment::Center);
    word.Margin(ThicknessHelper::FromLengths(10, 0, 2, 4));
    mark_.Children().Append(word);
    area_.Children().Append(mark_);
    layer_.Content(area_);

    step_ = "its events";
    // The room it has: the screen less the mark, known once both are laid out, and again when either changes (the phone's
    // bars gone, the window resized or turned).
    area_.SizeChanged([this](auto&&, auto&&) { guarded("its layout", [this] { layout(); }); });
    mark_.SizeChanged([this](auto&&, auto&&) { guarded("its layout", [this] { layout(); }); });
    layer_.Loaded([this](auto&&, auto&&) {
        try {
            if (layer_ && shown_) layer_.Focus(FocusState::Programmatic);
        } catch (const hresult_error&) {
        }
    });

    // What takes it away. A finger, a pen or a mouse button pressed: it is gone at once, and the layer keeps the pointer
    // until it is lifted, so that the press goes no further.
    layer_.PointerPressed([this](auto&&, PointerRoutedEventArgs const& e) {
        e.Handled(true);
        if (!layer_ || !shown_) return;
        held_ = true;
        heldSince_ = GetTickCount64();
        try {
            layer_.CapturePointer(e.Pointer());
        } catch (const hresult_error&) {
        }
        const PointerDeviceType type = e.Pointer().PointerDeviceType();
        dismiss(type == PointerDeviceType::Touch ? "a touch" : type == PointerDeviceType::Pen ? "the pen" : "a mouse button");
    });
    auto lifted = [this](auto&&, PointerRoutedEventArgs const& e) {
        e.Handled(true);
        held_ = false;
        if (!shown_ && layer_) remove();
    };
    layer_.PointerReleased(lifted);
    layer_.PointerCanceled(lifted);
    layer_.PointerCaptureLost(lifted);
    // A mouse moved (not merely there when it came up, which XAML may tell as a move).
    layer_.PointerMoved([this](auto&&, PointerRoutedEventArgs const& e) {
        e.Handled(true);
        if (!shown_ || !layer_ || e.Pointer().PointerDeviceType() == PointerDeviceType::Touch) return;
        const auto at = e.GetCurrentPoint(layer_).Position();
        if (!mouseSeen_) {
            mouseSeen_ = true;
            mouseAt_ = at;
            return;
        }
        if (std::fabs(at.X - mouseAt_.X) + std::fabs(at.Y - mouseAt_.Y) > 8) dismiss("the mouse");
    });
    layer_.PointerWheelChanged([this](auto&&, PointerRoutedEventArgs const& e) {
        e.Handled(true);
        dismiss("the mouse wheel");
    });
    layer_.KeyDown([this](auto&&, KeyRoutedEventArgs const& e) {
        e.Handled(true);
        dismiss("a key");
    });

    step_ = "its visual";
    // The motion: the offset of the mark's visual animated from one edge to the next by Windows' compositor, which moves it
    // at every frame with nothing of Megler's process; at the end of each stretch the UI thread gives it the next. (A XAML
    // storyboard of its transform, 0.1.0.770's, was ticked on the UI thread at every frame: 9% of a core more than Megler
    // idle on the Library took, on an HP Elite x3.)
    visual_ = winrt::Windows::UI::Xaml::Hosting::ElementCompositionPreview::GetElementVisual(mark_);
    compositor_ = visual_.Compositor();
    linear_ = compositor_.CreateLinearEasingFunction();
}

void ScreenSaver::guarded(const char* what, const std::function<void()>& work) {
    // An exception out of an event handler of XAML's ends the app: a saver that cannot go on goes, and says why.
    try {
        work();
    } catch (const hresult_error& e) {
        shellLog::write(format("screen saver: %s failed (0x%08X %s)", what, unsigned(e.code()), narrow(e.message()).c_str()));
        dismiss(std::string(what) + " failed");
    } catch (const std::exception& e) {
        shellLog::write(format("screen saver: %s failed (%s)", what, e.what()));
        dismiss(std::string(what) + " failed");
    }
}

void ScreenSaver::layout() {
    if (!shown_ || !area_ || !mark_) return;
    const double areaW = area_.ActualWidth(), areaH = area_.ActualHeight(), markW = mark_.ActualWidth(), markH = mark_.ActualHeight();
    if (areaW <= 0 || areaH <= 0 || markW <= 0 || markH <= 0) return;
    const double w = areaW - markW, h = areaH - markH;
    if (moving_ && w == roomW_ && h == roomH_) return;
    if (!moving_) {
        motion_.place(w, h);
        moving_ = true;
    } else {
        double x = 0, y = 0;
        whereNow(x, y);
        motion_.resize(w, h, x, y);
    }
    roomW_ = w;
    roomH_ = h;
    nextStretch();
}

void ScreenSaver::whereNow(double& x, double& y) const {
    screenSaver::Motion::at(stretch_, std::chrono::duration<double>(std::chrono::steady_clock::now() - stretchAt_).count(), x, y);
}

void ScreenSaver::stopMotion() {
    // (A stretch's batch that completes for being stopped is not the end of a stretch: its number is no longer the last.)
    ++stretchNumber_;
    if (visual_) visual_.StopAnimation(L"Offset");
}

void ScreenSaver::nextStretch() {
    if (!visual_) return;
    stretch_ = motion_.next();
    stretchAt_ = std::chrono::steady_clock::now();
    // (After a bounce, the next colour; the same after a resize.)
    colour_.Color(rgb(screenSaver::colours[motion_.colour()]));
    stopMotion();
    using winrt::Windows::Foundation::Numerics::float3;
    const float3 from{float(stretch_.fromX), float(stretch_.fromY), 0}, to{float(stretch_.toX), float(stretch_.toY), 0};
    visual_.Offset(from);
    if (stretch_.seconds <= 0 || still_) return; // no room to move in: it stays (a window smaller than the mark)
    using namespace winrt::Windows::UI::Composition;
    auto animation = compositor_.CreateVector3KeyFrameAnimation();
    animation.InsertKeyFrame(0.0f, from, linear_);
    animation.InsertKeyFrame(1.0f, to, linear_);
    animation.Duration(std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(std::chrono::duration<double>(stretch_.seconds)));
    const unsigned number = stretchNumber_;
    auto batch = compositor_.CreateScopedBatch(CompositionBatchTypes::Animation);
    visual_.StartAnimation(L"Offset", animation);
    batch.End();
    batch.Completed([this, number](auto&&, auto&&) {
        if (number == stretchNumber_ && shown_ && moving_) guarded("its next stretch", [this] { nextStretch(); });
    });
}

void ScreenSaver::holdForPicture(bool hold) {
    if (!shown_ || !moving_ || !visual_ || !move_) return;
    try {
        if (hold) {
            // The compositor's offset is not in a picture XAML renders: the mark is put where it is by its transform, still.
            double x = 0, y = 0;
            whereNow(x, y);
            stopMotion();
            visual_.Offset({0, 0, 0});
            move_.X(x);
            move_.Y(y);
            heldAt_[0] = x;
            heldAt_[1] = y;
        } else {
            move_.X(0);
            move_.Y(0);
            // On from there, at a new angle (no bounce, no colour).
            motion_.resize(roomW_, roomH_, heldAt_[0], heldAt_[1]);
            nextStretch();
        }
    } catch (const hresult_error& e) {
        shellLog::write(format("screen saver: held for a picture: 0x%08X", unsigned(e.code())));
    }
}

} // namespace megler::app::ui
