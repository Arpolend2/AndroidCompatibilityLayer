// The one run of an Android app this process has (core/include/megler.h: one
// app runs per process, since Android libraries cannot be unloaded): its
// state for the screens to poll, and everything the shell tells the running
// app -- touches, Back, pause, focus, stop.
//
// The core's callbacks arrive on its own threads and only record what
// happened here; the player screen sees it at its next poll.
#pragma once

#include "library/Library.h"
#include "player/AudioHost.h"
#include "player/WindowHost.h"

#include <array>
#include <memory>
#include <string>

namespace megler::app::session {

enum class State {
    idle,     // nothing has run
    starting, // megler_run is being called
    running,
    exited, // on_exit came: by the app's own exit, a crash, or megler_stop
    failed, // megler_run returned false: nothing started
};

struct Snapshot {
    State state = State::idle;
    std::string apkId;
    std::string title;
    int exitStatus = 0;
    /// on_exit's reason (empty for a plain exit), or megler_last_error after a
    /// start that failed.
    std::string reason;
    bool stopRequested = false;
    /// The app ended to be started again (megler_restart_asked), and why that could not be done (empty: it is being done,
    /// systemHost::startAgain).
    bool restart = false;
    std::string restartFailed;
};

Snapshot snapshot();

/// Whether an app is running or has run: nothing else can start until the
/// process has ended. A start that failed (megler_run returned false) does not
/// count; forget() makes the session idle again after one.
bool spent();
void forget();
/// Why Play cannot be offered -- an app has run, or the self-test has run
/// its own -- in a sentence for the user; empty when it can.
std::string unavailable();

/// UI thread. Starts `apk` with a surface of `width` x `height` pixels shown
/// in `panel`, turned `rotation` quarter turns from the screen's natural way up
/// (Android's Surface.ROTATION_*); megler_run itself is called on a worker
/// thread, so that the UI thread stays free for the swap chain the app's render
/// thread will ask it to take (WindowHost). False when a run is already there.
bool start(const ApkEntry& apk, winrt::Windows::UI::Xaml::Controls::SwapChainPanel const& panel, int width, int height,
           int densityDpi, int rotation, bool gamepadConnected);

/// The run's screen and its sound, or null before start().
std::shared_ptr<WindowHost> window();
std::shared_ptr<AudioHost> audio();

/// megler_stop, if the app runs; on_exit follows.
void stop();
/// Surface pixels, y down. phase: 0 down, 1 move, 2 up, 3 cancel.
void touch(int phase, int pointer, float x, float y);
void gamepad(unsigned buttons, const std::array<float, 6>& axes);
bool inputForeground();
bool gamepadRequested();
/// A mouse over the app that is not a press (megler_mouse, MEGLER_MOUSE_*): surface pixels, y down; wheel notches.
void mouse(int what, float x, float y, float amount);
/// A keyboard's key, as Android's key code, with Android's meta state (megler_key_meta).
void keyboardKey(int androidKeycode, bool down, int metaState);
/// AKEYCODE_BACK, pressed and released, and what the app did with it: MEGLER_BACK_TAKEN (and for a Back that is not
/// the app's), MEGLER_BACK_LEAVE (it went to the back: the system is to have the Back), MEGLER_BACK_ENDED (it ended).
int backKey();
/// The touch keyboard's half of text entry, for a Java app (megler.h's
/// megler_text_commit and its neighbours): text the user typed, as UTF-8; an
/// editing key (MEGLER_TEXT_*); the user put the keyboard away; how many of
/// the surface's pixels it covers at the bottom (0: it is gone).
void textCommit(const std::string& utf8);
void textKey(int key);
void keyboardClosed();
void keyboardHeight(int pixels);
/// How many of the surface's pixels the phone's bars cover at each edge, for a Java app (megler_set_insets): it keeps its
/// content off them. Kept by the core for the app that starts next.
void setInsets(int left, int top, int right, int bottom);
/// The app's surface is another size, density or rotation now (megler_set_surface): the window was resized or the phone
/// turned. Said while the app is still starting, it is kept and told once megler_run has returned, the config having
/// had the size of before.
void setSurface(int width, int height, int densityDpi, int rotation);

// The app's place on the phone, from the application's and the window's
// events. Android has one "paused": here it is suspended or not visible.
void setSuspended(bool suspended);
void trimGraphicsForSuspend();
void setVisible(bool visible);
/// Megler's screen saver covers the app's window whole (AppShell::updateCovered), or no longer does: to the app the screen
/// went off and on again (paused and stopped, then started and resumed), as Android's after its own timeout. Telegram and
/// Spotify left under the saver drew 37 frames a second for nobody, 1.1 to 1.2 of the HP Elite x3's four cores
/// (0.1.0.889: "screen saver: ... Megler's process took ... 114% of one core").
void setCovered(bool covered);
void setFocused(bool focused);

/// The application is in Windows' background (its EnteredBackground: minimized, or the screen off) or out of it again
/// (LeavingBackground), said before an app runs too. It is the app's sound host's to know (AudioHost::setBackground): an
/// app silent there has no sound output, so that Windows can suspend it.
void setBackground(bool background);

/// The app's media session plays or no longer does (player/MediaControls.cpp, on the UI thread): while it plays no extended
/// execution session is held, Windows' background media playback keeping the app running (Session.cpp, gMediaPlays).
void setMediaPlays(bool plays);

/// The next run is another app's request's alone, with no window (player/PlayService.h): no sound output is made, no
/// extended execution asked for, and the phone's devices are not offered to it. Before start().
void setHeadless(bool headless);

} // namespace megler::app::session
