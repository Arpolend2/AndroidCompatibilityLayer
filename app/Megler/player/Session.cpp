#include "pch.h"

#include "player/Session.h"

#include "player/BarsHost.h"
#include "player/DisplayHost.h"
#include "player/MediaControls.h"
#include "player/SystemHost.h"
#include "library/PhoneAppsList.h"
#include "player/CameraHost.h"
#include "player/CodecHost.h"
#include "player/GfxHost.h"
#include "player/KeyboardHost.h"
#include "player/BiometricHost.h"
#include "player/BluetoothHost.h"
#include "player/NfcHost.h"
#include "player/LocationHost.h"
#include "player/MicrophoneHost.h"
#include "player/MediaHost.h"
#include "player/NetworkState.h"
#include "player/PermissionHost.h"
#include "player/PhoneEvents.h"
#include "player/PhoneState.h"
#include "player/SensorHost.h"
#include "player/SpeechHost.h"
#include "player/StorageHost.h"
#include "player/WifiHost.h"

#include "shell/AppPackage.h"
#include "shell/Arm64Runtime.h"
#include "shell/Checks.h"
#include "shell/ExtendedExecution.h"
#include "shell/Files.h"
#include "shell/Graphics.h"
#include "shell/LogMirror.h"
#include "shell/PicturesDiag.h"
#include "shell/Platform.h"
#include "shell/Settings.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "shell/Text.h"

#include "megler.h"

#include <cstring>

namespace megler::app::session {
namespace {

constexpr int androidKeyBack = 4; // AKEYCODE_BACK

// gMutex guards the state below and is never held across a call into the
// core: the core may answer a call with on_exit on the same thread (megler_stop
// of an app whose driver has nothing to stop), and on_exit takes it.
std::mutex gMutex;
Snapshot gSnapshot;
std::shared_ptr<WindowHost> gWindow;
std::shared_ptr<AudioHost> gAudio;
std::shared_ptr<arm64Runtime::Controls> gArm64;
// Whether gArm64 is set, read without gMutex: touches, keys and the gamepad of an app that is not translated (every app
// but on an x64 Megler with the ARM64 translator) go to the core with no lock taken, as before PR #124.
std::atomic<bool> gArm64Set{false};
std::atomic<bool> gGamepadRequested{false};

void MEGLER_CB requestNativeGamepad() { gGamepadRequested.store(true); }

std::shared_ptr<arm64Runtime::Controls> arm64Controls() {
    if (!gArm64Set.load(std::memory_order_acquire)) return nullptr;
    std::lock_guard<std::mutex> lock(gMutex);
    return gArm64;
}
// A failed start's screen and sound are kept, not freed: nothing says the
// core has let go of their callbacks.
std::vector<std::shared_ptr<WindowHost>> gOldWindows;
std::vector<std::shared_ptr<AudioHost>> gOldAudio;
// What megler_run_config points at, alive for the rest of the process.
std::string gApkPath, gSplitsDir, gAppsDir;
bool gSuspended = false, gVisible = true, gFocused = true;
// Megler's screen saver is up over the app's window (setCovered): to the app the screen is off, as Android's is after its
// timeout -- paused and stopped, nothing drawn for nobody.
bool gCovered = false;
// The application is in Windows' background (setBackground): the sound host is told, which lets go of the output of an
// app that is silent there (player/AudioHost.h).
bool gBackground = false;
// A Java app is heard in the background, as on Android (its own music and video players keep playing there, and the
// system media controls stand for it: player/MediaControls.cpp); an engine's game is not, whether or not it stops its
// own sound when paused.
bool gBackgroundAudio = false;
/// The run is another app's request's alone, with no window (setHeadless): what only a shown app uses is not made.
std::atomic<bool> gHeadless{false};

/*
 * Settings' In the Background, Keeps Running (shell/Settings.h, background): a Java app wants an extended execution session
 * (ExtendedExecutionReason::Unspecified) while it is on the screen, asked for at its start and each time it is shown again,
 * so that minimized it runs on for as long as Windows lets it -- some ten minutes on a phone (a Lumia 650's was taken back
 * at ten, "system policy", 0.1.0.655) -- where it was suspended 0.3 s after it was minimized: Telegram on an HP Elite x3
 * (0.1.0.696, 731 and 732, its output XAudio2's or Windows.Media's player's alike). A messenger gets a message sent, a
 * download goes on, for those minutes. Rests holds none; an app that ends lets go of it. What Windows answers, and when it
 * takes the session back, is said in the log. The session is the process's one, which Megler's own work (Update All) may
 * want at the same time: shell/ExtendedExecution.h holds it for both, and lets it go when neither wants it.
 */
/*
 * The app's media session plays (setMediaPlays): no extended execution session is wanted meanwhile. Windows' background
 * media playback keeps such an app running, minimized or with the screen locked, as it did before Keeps Running held one
 * (Spotify on a Lumia 650, 0.1.0.657: 18 minutes with the screen off). Held, the session was taken back as the screen
 * locked ("system policy") and Windows suspended the app a second later while its Windows.Media player played, the
 * player's own media controls saying so: Spotify on an HP Elite x3, 0.1.0.894-897, silent on the lock screen; with Rests
 * (no session) it played on. Asked for again once the session stops playing while the app is shown. (Megler's own work
 * still holds the session meanwhile, where it wants it: Update All in Megler's own package while its app plays.)
 */
std::atomic<bool> gMediaPlays{false};

void keepRunningEnd(const char* why) { extendedExecution::unwant(extendedExecution::Holder::app, why); }

void keepRunning() {
    if (settings::get(settings::background, "") == "rest") {
        keepRunningEnd("Settings, In the Background: Rests");
        return;
    }
    if (gMediaPlays) {
        keepRunningEnd("the app's media plays: Windows' background media playback keeps it running");
        return;
    }
    extendedExecution::want(extendedExecution::Holder::app, "the app (Settings, In the Background: Keeps Running)", [](bool resumed) {
        // (A media app whose session plays is Windows' background media playback's to keep running from here on: what plays
        // its sound and which controls are its own are said, for whether Windows does.)
        std::shared_ptr<AudioHost> heard = audio();
        const bool plays = heard && heard->sessionPlays();
        if (!resumed && plays)
            shellLog::write("background: the app's media plays, which Windows' background media playback is to keep running: " + heard->describe() +
                            "; the media controls: " + mediaControls::describe());
    });
}

// The surface the app was started with or last told of (megler_set_surface), and one asked for while it was still
// starting, which is told once megler_run has returned (width 0: none).
struct Surface {
    int width = 0, height = 0, dpi = 0, rotation = 0;
};
Surface gSurface, gSurfaceWaiting;

megler_arm64_event arm64Surface(const Surface& surface) {
    return {MEGLER_ARM64_SURFACE, {surface.width, surface.height, surface.dpi, surface.rotation}, 0, 0};
}

// What the app was last told, and the order it is told in: held across the
// calls, by the one thread telling.
std::mutex gTellMutex;
bool gPausedTold = false, gFocusedTold = true;

// Called under gMutex so a visibility event also reaches a session that is still starting.
void updateXboxPresentation() {
    if (gWindow && platform::isXbox()) gWindow->setPresentationPaused(gSuspended || !gVisible);
}

/// Tells the running app what changed about its place on the phone.
void tell() {
    std::lock_guard<std::mutex> telling(gTellMutex);
    bool paused, focused, silenced;
    std::shared_ptr<AudioHost> audio;
    std::shared_ptr<arm64Runtime::Controls> arm64;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gSnapshot.state != State::running) return;
        paused = gSuspended || !gVisible || gCovered;
        focused = gFocused;
        audio = gAudio;
        arm64 = gArm64;
        silenced = gSuspended || ((!gVisible || gCovered) && !gBackgroundAudio);
    }
    const auto tellFocus = [&](bool value) {
        if (arm64) arm64->post({MEGLER_ARM64_FOCUS, {value}, 0, 0});
        else megler_set_focused(value);
    };
    // Focus goes before a pause and comes back after a resume, as Android's
    // own order has it.
    if (!focused && gFocusedTold) {
        tellFocus(false);
        gFocusedTold = false;
    }
    if (paused != gPausedTold) {
        if (arm64) arm64->post({MEGLER_ARM64_PAUSE, {paused}, 0, 0});
        else megler_set_paused(paused);
        gPausedTold = paused;
        shellLog::write(paused ? "session: paused" : "session: resumed");
    }
    if (audio) audio->setPaused(silenced);
    if (focused && !gFocusedTold) {
        tellFocus(true);
        gFocusedTold = true;
    }
}

/// The drawing for an app whose user interface is Java (player/GfxHost.h),
/// its lines in the shell's log. It makes nothing until such an app first
/// draws, so a game pays nothing for it. It draws on the graphics processor
/// where there is a device for it; the flag "gfx-software" (a file of that
/// name in LocalState\flags) has it draw in memory by Direct2D's software
/// rasterizer instead, as it did before, to compare the two on a phone. The
/// flag "gfx-copy" has every canvas drawn in memory and copied to a WIC
/// bitmap and back: the slowest way, for a phone on which the others show
/// wrong pictures.
megler_gfx_host gfxCallbacks(bool translated = false) {
    GfxHost& gfx = GfxHost::shared();
    gfx.setLog([](const char* line, void*) { shellLog::write(line); }, nullptr);
    // Android's own fonts, where the package has them (tools/dvm-android-root.sh): an app's text is then as wide and
    // as tall as its layout was made for.
    // (An app's own package Windows gave no shared folder has no Android root: the system's fonts, none looked for at the drive's root.)
    const std::wstring androidRoot = translated ? platform::installDirectory() + L"\\android-arm64"
        : appPackage::isSingleApp() ? appPackage::single().androidRoot : platform::installDirectory() + L"\\android";
    gfx.setFontFolder(androidRoot.empty() ? L"" : (androidRoot + L"\\fonts").c_str());
    if (files::exists(platform::localStateDirectory() + L"\\flags\\gfx-copy")) {
        shellLog::write("flag: gfx-copy is on");
        gfx.setCopying(true);
    }
    if (files::exists(platform::localStateDirectory() + L"\\flags\\gfx-software")) {
        shellLog::write("flag: gfx-software is on: canvases are drawn in memory, not on the graphics processor");
        gfx.setDrawing(GfxHost::Drawing::memory);
    }
    // The flag "gfx-video-drawn": a TextureView's video drawn among the views, the window drawn again for each picture, as
    // before 636, instead of laid under them (GfxHost::setVideoUnder) -- to compare.
    gfx.setXboxSharedFrames(platform::isXbox());
    // The flag "gl-copy-frames": every OpenGL ES frame copied out of its texture, none drawn from Mesa's as it is
    // (GfxHost::setCopyFrames) -- to tell a frame read too early from one drawn wrong.
    if (files::exists(platform::localStateDirectory() + L"\\flags\\gl-copy-frames")) {
        shellLog::write("flag: gl-copy-frames is on: every OpenGL ES frame is copied out of its texture and the copy waited for");
        gfx.setCopyFrames(true);
    }
    if (files::exists(platform::localStateDirectory() + L"\\flags\\gfx-video-drawn")) {
        shellLog::write("flag: gfx-video-drawn is on: a TextureView's video is drawn among the views, not laid under them");
        gfx.setVideoUnder(false);
    }
    // The flag "no-gpu-trim": what the graphics processor keeps for use again is not cut when the addresses run short
    // (GfxHost.cpp, "addresses short").
    if (files::exists(platform::localStateDirectory() + L"\\flags\\no-gpu-trim")) {
        shellLog::write("flag: no-gpu-trim is on");
        gfx.setAddressTrim(false);
    }
    // The flag "gfx-profile": where the drawing's time goes, call by call (GfxHost.cpp, "The calls profiled").
    if (files::exists(platform::localStateDirectory() + L"\\flags\\gfx-profile")) {
        shellLog::write("flag: gfx-profile is on");
        gfx.setProfiling(true);
    }
    // The flag "trace-text": short runs of text as the drawing finds them, each the first time (GfxHost::setTraceText); the
    // core and the framework say their half under the same flag.
    if (files::exists(platform::localStateDirectory() + L"\\flags\\trace-text")) {
        shellLog::write("flag: trace-text is on");
        gfx.setTraceText(true);
    }
    // The flag "trace-text-gpu": big short runs of text on the graphics processor and what becomes of their pixels; the
    // flags "gfx-text-outline" and "gfx-text-glyph-runs": every glyph there filled as its outline, or none, where only
    // the big ones are otherwise (GfxHost::setTraceTextGpu, setTextOutlines).
    if (files::exists(platform::localStateDirectory() + L"\\flags\\trace-text-gpu")) {
        shellLog::write("flag: trace-text-gpu is on");
        gfx.setTraceTextGpu(true);
    }
    if (files::exists(platform::localStateDirectory() + L"\\flags\\gfx-text-outline")) {
        shellLog::write("flag: gfx-text-outline is on");
        gfx.setTextOutlines(1);
    } else if (files::exists(platform::localStateDirectory() + L"\\flags\\gfx-text-glyph-runs")) {
        shellLog::write("flag: gfx-text-glyph-runs is on");
        gfx.setTextOutlines(2);
    }
    return gfx.callbacks();
}

// megler_run_config.on_exit: once, from any thread.
void onExit(void*, int status, const char* reason) {
    const std::string why = reason ? reason : "";
    shellLog::write(format("session: the app has ended, status %d%s%s", status, why.empty() ? "" : ": ", why.c_str()));
    if (platform::isXbox()) {
        if (auto current = window()) current->detachPanel();
    }
    /*
     * To be started again: its process ended with activities still to come (megler_restart_asked; ProcessPhoenix's way, Viber's
     * at every start of 0.1.0.758), which the core has written down for its next start. This process is about to end -- the
     * core ends it as this returns -- and cannot start its own package again: Windows, or Megler's own package, is asked to
     * (systemHost::startAgain, which waits for its answer).
     */
    const bool again = megler_restart_asked();
    std::string notAgain;
    if (again) {
        shellLog::write("session: the app ends to be started again, a new process, for the activities its process ended with");
        notAgain = systemHost::startAgain(systemHost::runningPackage());
        shellLog::write(notAgain.empty() ? std::string("session: the app is to be started again") : "session: the app cannot be started again: " + notAgain);
    }
    NfcHost::shared().sessionRunning(false);
    // Out to the file now: an app that ends itself with exit() (System.exit) ends the process right after this, sooner
    // than the log's 200 ms, and its last lines were lost -- ACBridge's log stopped at "EXPORT ICONS START", and its
    // icons, its toast, its "Runtime.exit(0)" and this line were never in the file, so that it looked hung.
    shellLog::flush();
    // And into the log's copy in the shared folder, for Save All Logs: the process may end before the mirror's next pass.
    logMirror::now();
    std::shared_ptr<AudioHost> audio;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gSnapshot.state = State::exited;
        gSnapshot.exitStatus = status;
        gSnapshot.reason = why;
        gSnapshot.restart = again;
        gSnapshot.restartFailed = notAgain;
        audio = gAudio;
    }
    // (Nothing to run on minimized any more: Keeps Running's session goes, keepRunning. Not for an app that is to be started
    // again: this process, in the background now, ends at once, and suspended first it would hold on to what tells Megler it
    // has ended: shell/Relaunch.h.)
    if (!again) keepRunningEnd("the app has ended");
    // The app's sound output is let go of at once: an app that has ended plays nothing, and an output Windows takes for
    // playing kept Megler from being suspended. YouTube, ended, on an Elite x3: the player was given silence for five
    // hours, and the battery went from 90% to 1% (0.1.0.695).
    if (audio) audio->end();
}

} // namespace

Snapshot snapshot() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gSnapshot;
}

bool spent() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gSnapshot.state == State::starting || gSnapshot.state == State::running || gSnapshot.state == State::exited;
}

void forget() {
    std::lock_guard<std::mutex> lock(gMutex);
    if (gSnapshot.state != State::failed) return;
    gSnapshot = Snapshot();
    if (gWindow) gOldWindows.push_back(std::move(gWindow));
    if (gAudio) gOldAudio.push_back(std::move(gAudio));
    gWindow = nullptr;
    gAudio = nullptr;
    gArm64 = nullptr;
    gArm64Set.store(false, std::memory_order_release);
}

std::string unavailable() {
    const std::string reopen = " " + i18n::t("session.reopen");
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gSnapshot.state == State::starting || gSnapshot.state == State::running) return i18n::t("session.running");
        if (gSnapshot.state == State::exited) return i18n::t("session.alreadyRan") + reopen;
    }
    if (checks::selfTestStarted()) return i18n::t("session.selfTest") + reopen;
    return std::string();
}

std::shared_ptr<WindowHost> window() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gWindow;
}

std::shared_ptr<AudioHost> audio() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gAudio;
}

bool start(const ApkEntry& apk, winrt::Windows::UI::Xaml::Controls::SwapChainPanel const& panel, int width, int height,
           int densityDpi, int rotation, bool gamepadConnected) {
    std::shared_ptr<WindowHost> window;
    std::shared_ptr<AudioHost> audio;
    auto arm64 = arm64Runtime::canRun(apk) ? std::make_shared<arm64Runtime::Controls>() : nullptr;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gSnapshot.state != State::idle) return false;
        gArm64 = arm64;
        gArm64Set.store(arm64 != nullptr, std::memory_order_release);
        gSnapshot = Snapshot();
        gSnapshot.state = State::starting;
        gSnapshot.apkId = apk.id;
        gSnapshot.title = apk.title();
        gApkPath = narrow(apk.path);
        // An app in several APKs: the folder of its splits beside its base (library/Library.h).
        gSplitsDir = apk.splitsDir.empty() ? std::string() : narrow(apk.splitsDir);
        window = gWindow = std::make_shared<WindowHost>(panel, width, height);
        updateXboxPresentation();
        audio = gAudio = std::make_shared<AudioHost>();
        // (An app may be started with Megler in the background already.)
        audio->setBackground(gBackground);
        gBackgroundAudio = apk.report.engine == "java";
        gMediaPlays = false;
        gSurface = Surface{width, height, densityDpi, rotation};
        gSurfaceWaiting = Surface{};
        // The other apps the phone has, for a launcher (library/PhoneAppsList.h), where the folder is there.
        const std::wstring apps = phoneAppsList::folder();
        gAppsDir = !apps.empty() && files::exists(apps + L"\\apps.txt") ? narrow(apps) : std::string();
    }
    systemHost::setRunningApp(apk.title(), apk.report.package);
    if (arm64) {
        // Read the initial profile on the UI thread before the translated runtime takes its snapshot.
        networkState::watch();
        audio->prepare(44100);
        const bool java = apk.report.engine == "java";
        if (java) GfxHost::shared().setWindow(window->gfxWindow());
        std::thread([arm64, window, audio, apk, width, height, densityDpi, rotation, gamepadConnected, java] {
            const auto onStarted = [arm64] {
                {
                    std::lock_guard<std::mutex> lock(gMutex);
                    gSnapshot.state = State::running;
                    if (gSurfaceWaiting.width > 0)
                        arm64->post(arm64Surface(gSurfaceWaiting));
                    gSurfaceWaiting = Surface{};
                }
                shellLog::write("session: running with ARM64 translation");
                tell();
            };
            arm64Runtime::Result result;
            try {
                const auto graphics = java ? gfxCallbacks(true) : megler_gfx_host{};
                result = arm64Runtime::run(apk, width, height, densityDpi, rotation, gamepadConnected, window->callbacks(), audio->callbacks(),
                                           KeyboardHost::shared().callbacks(), graphics, *arm64, onStarted);
            } catch (const std::exception& error) {
                result.error = error.what();
            }
            if (java) GfxHost::shared().setWindow({});
            if (platform::isXbox()) window->detachPanel();
            audio->end();
            {
                std::lock_guard<std::mutex> lock(gMutex);
                const bool failedToStart = !result.error.empty() && gSnapshot.state == State::starting;
                gSnapshot.state = failedToStart ? State::failed : State::exited;
                gSnapshot.exitStatus = result.error.empty() ? result.exitStatus : -1;
                gSnapshot.reason = result.error;
            }
            if (!result.error.empty()) shellLog::write("session: ARM64 runtime: " + result.error);
            shellLog::flush();
            tell();
        }).detach();
        return true;
    }
    // The app's data to be cleared as it starts (Android's Clear storage, megler_ask_clear_data): the user's answers to its
    // permissions go with it, as Android resets them; the core clears the files when it starts the app.
    if (megler_clear_data_asked(apk.report.package.c_str())) permissionHost::forgetAll(apk.report.package);
    audio->setMedia(gBackgroundAudio && !gHeadless);
    // (And, a Java app, it is to run on minimized: Keeps Running's session, above. Not a run with no window, which Windows
    // keeps for the connection it serves, and which ends with it.)
    if (gBackgroundAudio && !gHeadless) keepRunning();
    // The sound output takes a second and a half to build the first time:
    // begun now, at the rate the core's mixer runs at, it is there before the
    // app's first sound. (A run with no window makes none: it plays nothing, and Windows allows it little memory.)
    if (!gHeadless) audio->prepare(44100);
    // The phone's time zone and battery, which an app asks the layer for.
    phoneState::tell();
    shellLog::write(format("session: starting %s (%s%s) at %dx%d, %d dpi, turned %d degrees", apk.id.c_str(), apk.report.package.c_str(),
                           apk.report.splits.empty() ? "" : format(", with %u splits", unsigned(apk.report.splits.size())).c_str(), width, height,
                           densityDpi, rotation * 90));
    // Google Play Store with Google's own Google Play services always, which it waits for to be installed (AppShell::playStoreCanStart):
    // with microG's its front page had no Android ID ("Server error").
    const bool playStore = apk.report.package == "com.android.vending";
    // An app that is Java, which has Android's /system (one with a native engine has none).
    const bool java = apk.report.engine == "java";
    // What the app's own package declares to Windows of the phone's messages and calls, which are watched for it alone
    // (megler_appx_capabilities; -1, a report that names no permissions: both, as before).
    const int capabilities = apk.report.capabilities();
    const bool messages = capabilities < 0 || (capabilities & MEGLER_APPX_CAP_CHAT), calls = capabilities < 0 || (capabilities & MEGLER_APPX_CAP_CALL_HISTORY);
    /*
     * A microG of another name -- ReVanced's MicroG RE, app.revanced.android.gms -- is the Google Play services of an app that
     * asks for it (its permissions name it: appPackage::gmsVariantFor), hosted under that name (megler_run_config.gms_package):
     * an app ReVanced patched (YouTube ReVanced Extended) binds to it by that name and no other. Such a microG run as an app
     * names itself, its private files being the hosted one's.
     */
    const std::vector<std::string> permissions = apk.report.permissions;
    const std::string ownVariant = apk.report.microg && appPackage::gmsName(apk.report.package) && apk.report.package != "com.google.android.gms"
                                       ? apk.report.package
                                       : std::string();
    /*
     * Its Graphics (shell/Graphics.h): ANGLE, or Mesa's freedreno where the app goes by it -- its own setting, else Megler's --
     * and this package has Mesa's DLLs; an app's own package made while it went by ANGLE has none, and draws with ANGLE until
     * the Library makes it again. The core takes ANGLE too where Mesa, asked for, cannot be had, and says why.
     */
    std::string gles = "angle";
    if (appPackage::mesaChoosable()) {
        std::string missing;
        const bool here = graphics::hasMesaFiles(platform::installDirectory(), &missing);
        const graphics::Start start = graphics::atStart(appPackage::glesFor(apk.report.package), here, missing, appPackage::isSingleApp());
        const bool xboxMesa = start.gles == "mesa" && platform::isXbox();
        gles = xboxMesa ? "mesa-d3d12" : start.gles;
        shellLog::write(std::string("session: graphics: ") +
                        (xboxMesa ? "Mesa D3D12 (experimental)" : gles == "mesa" ? "Mesa freedreno" : "ANGLE") +
                        (start.why.empty() ? std::string() : " -- " + start.why));
    }
    std::thread([window, audio, width, height, densityDpi, rotation, playStore, java, messages, calls, permissions, ownVariant, gles, gamepadConnected] {
        // The flags a diagnosis over USB asked for, in place before the run reads them (shell/PicturesDiag.h).
        picturesDiag::waitForFlags();
        gGamepadRequested.store(false);
        // (The Xbox's player follows the controller itself, PlayerScreen's pollGamepad, and switches to gamepad mode for an
        // app that asks for one; elsewhere the controllers are Android's input devices as ever, and an app is told it has
        // android.hardware.gamepad whatever is plugged in, mg_run_gamepad_feature.)
        megler_set_gamepad_request_host(platform::isXbox() ? requestNativeGamepad : nullptr);
        megler_gamepad(gamepadConnected ? MEGLER_PAD_CONNECTED : 0, 0, 0, 0, 0, 0, 0);
        megler_run_config config = {};
        config.apk_path = gApkPath.c_str();
        // Google's own Google Play services, or microG's where the app (or Megler) is set to it (ui/SettingsScreen.cpp).
        const bool microg = !playStore && settings::get(settings::googleServices, "") == "microg";
        std::wstring variantApk;
        const std::string variant = ownVariant.empty() ? appPackage::gmsVariantFor(permissions, variantApk) : std::string();
        const std::string servicePath = !variant.empty() ? narrow(variantApk) : narrow(appPackage::serviceApk(microg));
        // Said as what was chosen: Google's own when its package is installed, else microG's even where the setting is Google's
        // own (the log said "Google's own" for microG then, and a user's Play Store failed with microG's settings).
        const bool usesMicroG = !servicePath.empty() && servicePath == narrow(appPackage::microgApk());
        shellLog::write(std::string("session: Google Play services: ") +
                        (!variant.empty()      ? variant + ", a microG of its own name that the app asks for"
                         : servicePath.empty() ? "none registered"
                         : !usesMicroG         ? "Google's own"
                         : microg              ? "microG's"
                                               : "microG's (Google's own is not installed as an app of its own: the library installs it)") +
                        (ownVariant.empty() ? std::string() : "; the app is " + ownVariant + ", a microG of its own name, and goes by it"));
        config.gms_package = !variant.empty() ? variant.c_str() : !ownVariant.empty() ? ownVariant.c_str() : nullptr;
        config.gms_apk_path = servicePath.empty() ? nullptr : servicePath.c_str();
        // And its splits (Google's own from Play Store: a base and splits of the phone's density and languages), beside it.
        const std::string serviceSplits = narrow(appPackage::serviceSplits(widen(servicePath)));
        config.gms_splits_dir = serviceSplits.empty() ? nullptr : serviceSplits.c_str();
        const std::string gsfPath = narrow(appPackage::gsfApk());
        config.gsf_apk_path = gsfPath.empty() ? nullptr : gsfPath.c_str();
        /*
         * Held open, with no one let delete them, as long as the app runs: the core opens Google Play services' APK only when
         * the app first wants it, and Megler, registering Google Play services' next copy (Update All), removes the copies no
         * one has open. Play Store and Gmail, started during an Update All with the copy registered a second before, found
         * it gone when they first wanted it ("the file cannot be opened"): no Google Play services for as long as they ran,
         * "Authentication required" in Play Store and "NO_NETWORK" in Gmail. (Others may still read and write them: the
         * check of the bundled APKs mends a copy in place, files::mend.)
         */
        // (Its splits too: the removal of an old copy's folder takes what nobody holds, and the core opens them when the app first
        // wants Google Play services.)
        std::vector<std::string> heldOpen = {servicePath, gsfPath};
        if (!serviceSplits.empty())
            for (const auto& name : files::list(widen(serviceSplits), L"*.apk")) heldOpen.push_back(serviceSplits + "\\" + narrow(name));
        for (const std::string& held : heldOpen) {
            if (held.empty()) continue;
            const HANDLE h = CreateFile2(widen(held).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING, nullptr);
            if (h == INVALID_HANDLE_VALUE) shellLog::write(format("session: %s could not be held open (error %lu)", held.c_str(), GetLastError()));
            // (Never closed: the process ends with the app.)
        }
        config.splits_dir = gSplitsDir.empty() ? nullptr : gSplitsDir.c_str();
        config.split_apks = nullptr;
        config.split_count = 0;
        config.width = width;
        config.height = height;
        config.density_dpi = densityDpi;
        config.rotation = rotation;
        config.window = window->callbacks();
        config.audio = audio->callbacks();
        config.media = MediaHost::shared().callbacks();
        // A Java app's MediaCodec: Media Foundation's decoder transforms, one sample at a time (player/CodecHost.h).
        config.codec = CodecHost::shared().callbacks();
        config.storage = StorageHost::shared().callbacks();
        // The phone's devices -- cameras, location, microphone, Windows Hello, voices, sensors, Bluetooth, Wi-Fi, NFC -- for a run
        // that is shown. A run with no window for another app's request (setHeadless: the Play Store for a licence check) has
        // none of them, as the core lets a run have none: their hosts look the phone over as they start, and Windows allows
        // such a process little memory (70 MB on the HP Elite x3, its own use 190-270 MB).
        if (!gHeadless) {
            // A Java app's android.hardware.Camera: the phone's cameras through Windows.Media.Capture (player/CameraHost.h), held
            // upright by nature on a phone, what was learnt of them kept in LocalState.
            CameraHost::shared().configure(platform::localStateDirectory() + L"\\camera.txt", platform::localStateDirectory() + L"\\flags",
                                           platform::isMobile());
            config.camera = CameraHost::shared().callbacks();
            // A Java app's LocationManager: the phone's location through Windows.Devices.Geolocation, or the place set in Settings
            // (player/LocationHost.h).
            config.location = LocationHost::shared().callbacks();
            config.microphone = MicrophoneHost::shared().callbacks();
            // A Java app's BiometricPrompt and FingerprintManager: Windows Hello (player/BiometricHost.h).
            config.biometric = biometricHost::callbacks();
            // Its TextToSpeech: Megler's engine speaks with Windows' voices, Windows.Media.SpeechSynthesis (player/SpeechHost.h).
            config.speech = SpeechHost::shared().callbacks();
            // A Java app's SensorManager and native code's ASensorManager: Windows.Devices.Sensors (player/SensorHost.h); what
            // the device has is looked for from here on, while the app starts.
            config.sensors = SensorHost::shared().callbacks();
            // Its android.bluetooth: Bluetooth LE's central side over Windows.Devices.Bluetooth (player/BluetoothHost.h); the radio is
            // looked at from here on, while the app starts.
            config.bluetooth = BluetoothHost::shared().callbacks();
            // Its WifiManager's scans and connection: Windows.Devices.WiFi (player/WifiHost.h), which Google Play services in the app
            // finds the phone's location from.
            config.wifi = WifiHost::shared().callbacks();
            // Its android.nfc: tags read and card emulation over Windows.Networking.Proximity and Windows.Devices.SmartCards
            // (player/NfcHost.h, docs/NFC.md); a reader's APDUs reach this session while it runs.
            config.nfc = NfcHost::shared().callbacks();
            NfcHost::shared().sessionRunning(true);
        }
        // For an app that is Java: its drawing, and where Android's libcore and the framework are -- NULL is the folder
        // `android` of the installed package, which is where tools/build-appx.sh --libcore (or --java) puts them. An app
        // with a native engine uses neither.
        config.gfx = gfxCallbacks();
        // The window's pictures drawn on the graphics processor are shown from there, in this window (WindowHost.h).
        GfxHost::shared().setWindow(window->gfxWindow());
        // An app's own package has them in the shared folder, where Megler put them for its build (shell/AppPackage.h).
        // (With '/', as the core joins its paths.)
        static const std::string sharedRoot = [] {
            std::string root = appPackage::isSingleApp() ? narrow(appPackage::single().androidRoot) : std::string();
            for (char& c : root)
                if (c == '\\') c = '/';
            return root;
        }();
        config.android_root = sharedRoot.empty() ? nullptr : sharedRoot.c_str();
        config.keyboard = KeyboardHost::shared().callbacks();
        // The phone's bars a Java app wants hidden (player/BarsHost.h); what they cover goes back through setInsets.
        config.bars = BarsHost::shared().callbacks();
        // Which way up the app wants its screen (player/DisplayHost.h); the surface's new size goes back through setSurface.
        config.display = DisplayHost::shared().callbacks();
        config.media_session = mediaControls::callbacks();
        config.system = systemHost::callbacks();
        config.apps_dir = gAppsDir.empty() ? nullptr : gAppsDir.c_str();
        // Windows' own fonts for the writing Android's fonts in the root have nothing for (issue #7): what draws its own text
        // by Android's font list -- a WebView's Chromium -- gets them after Android's own (megler_run_config.host_fonts;
        // GfxHost::hostFonts finds them, and says what it found). A font Windows does not let the app open is copied once,
        // for every app, into the shared folder; the flag "test-font-copies" has all of them copied, to try that way.
        std::vector<GfxHost::HostFont> fontsFound;
        std::vector<std::string> fontPaths;
        std::vector<megler_host_font> fontsGiven;
        // (not for a run with no window, which draws nothing)
        if (java && !gHeadless) {
            const std::wstring shared = appPackage::sharedFolder();
            std::string said;
            fontsFound = GfxHost::hostFonts(shared.empty() ? platform::localStateDirectory() + L"\\host-fonts" : shared + L"\\fonts",
                                            files::exists(platform::localStateDirectory() + L"\\flags\\test-font-copies"), &said);
            shellLog::write("session: " + said);
            fontPaths.reserve(fontsFound.size());
            for (const GfxHost::HostFont& font : fontsFound) {
                fontPaths.push_back(narrow(font.path));
                fontsGiven.push_back(megler_host_font{fontPaths.back().c_str(), font.index, font.langs.c_str()});
            }
            config.host_fonts = fontsGiven.empty() ? nullptr : fontsGiven.data();
            config.host_font_count = int(fontsGiven.size());
        }
        config.gles = gles.c_str();
        config.on_exit = &onExit;
        config.user = nullptr;
        const bool started = megler_run(&config);
        // (An app that did not start plays nothing: its sound host, which is kept, lets go of its output.)
        if (!started && audio) audio->end();
        Surface waiting;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            if (!started) {
                const char* error = megler_last_error();
                gSnapshot.state = State::failed;
                gSnapshot.reason = error && *error ? error : i18n::t("session.notStarted");
                shellLog::write("session: megler_run failed: " + (error && *error ? std::string(error) : std::string("the app could not be started")));
                return;
            }
            // (on_exit may already have come: an app that ends at once.)
            if (gSnapshot.state != State::starting) return;
            gSnapshot.state = State::running;
            shellLog::write("session: running");
            waiting = gSurfaceWaiting;
            gSurfaceWaiting = Surface{};
        }
        // The window was resized or turned while the app was starting: its surface follows now (megler_run took the size of before).
        if (waiting.width > 0) {
            shellLog::write(format("session: the surface asked for while the app started: %dx%d, %d dpi, turned %d degrees", waiting.width,
                                   waiting.height, waiting.dpi, waiting.rotation * 90));
            megler_set_surface(waiting.width, waiting.height, waiting.dpi, waiting.rotation);
        }
        // The phone's text messages and calls from now on, for the app (megler_sms_received, megler_call_logged): those its
        // permissions ask for. An app that asks for neither has Windows asked for neither store.
        phoneEvents::start(messages, calls);
        // Should the phone have been locked, or the app left, meanwhile.
        tell();
    }).detach();
    return true;
}

void stop() {
    std::shared_ptr<arm64Runtime::Controls> arm64;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        arm64 = gArm64;
        if (gSnapshot.state != State::running && !(arm64 && gSnapshot.state == State::starting)) return;
        gSnapshot.stopRequested = true;
    }
    shellLog::write("session: stop requested");
    if (platform::isXbox()) {
        if (auto current = window()) current->detachPanel();
    }
    if (arm64) arm64->post({MEGLER_ARM64_STOP, {}, 0, 0});
    else megler_stop();
}

void touch(int phase, int pointer, float x, float y) {
    if (auto arm64 = arm64Controls()) arm64->post({MEGLER_ARM64_TOUCH, {phase, pointer}, x, y});
    else megler_touch(phase, pointer, x, y);
}

void gamepad(unsigned buttons, const std::array<float, 6>& axes) {
    if (auto arm64 = arm64Controls()) {
        megler_arm64_event event{MEGLER_ARM64_GAMEPAD};
        event.args[0] = static_cast<int32_t>(buttons);
        for (size_t i = 0; i < axes.size(); ++i)
            std::memcpy(&event.args[i + 1], &axes[i], sizeof(float));
        arm64->post(event);
    } else {
        megler_gamepad(buttons, axes[0], axes[1], axes[2], axes[3], axes[4], axes[5]);
    }
}

bool gamepadRequested() {
    if (auto arm64 = arm64Controls()) return arm64->gamepadRequested.load();
    return gGamepadRequested.load();
}

bool inputForeground() {
    std::lock_guard<std::mutex> lock(gMutex);
    return !gSuspended && gFocused && gVisible;
}

void mouse(int what, float x, float y, float amount) { megler_mouse(what, x, y, amount); }

void keyboardKey(int androidKeycode, bool down, int metaState) { megler_key_meta(androidKeycode, down, metaState); }

/*
 * A Back within a second of the window's coming back is taken for the one that brought it back, and not given to the app. On a
 * phone, Back on the Start screen returns to the app last shown, and the press reached that app too: Spotify on a Lumia 650
 * was given Back 0.7 s after it was resumed so, finished its main activity, and Megler said it had ended (653).
 */
static std::atomic<unsigned long long> gShownAt{0};

/*
 * The app is given Back, and its answer waited for (megler_back): an app that went to the back with it (Android 12's Back on
 * its first screen) leaves the Back to the system, which takes the window away as it does a phone app's on its first page;
 * the app stays as it was until it is shown again. 0.4 s for an app that showed nothing new (React Native's, Flutter's: their
 * Back goes on to JavaScript or Dart), 1.5 s at most for an answer from a busy main thread.
 */
int backKey() {
    const unsigned long long shown = gShownAt.load();
    if (shown && GetTickCount64() - shown < 1000) {
        shellLog::write("session: a Back as the window came back, the one that brought it back: not the app's");
        return MEGLER_BACK_TAKEN;
    }
    if (auto arm64 = arm64Controls()) {
        arm64->post({MEGLER_ARM64_KEY, {androidKeyBack, 1}, 0, 0});
        arm64->post({MEGLER_ARM64_KEY, {androidKeyBack, 0}, 0, 0});
        return MEGLER_BACK_TAKEN;
    }
    const int answer = megler_back(400, 1500);
    if (answer == MEGLER_BACK_LEAVE) shellLog::write("session: the app went to the back with Back: the system has the Back, and takes the window away");
    else if (answer == MEGLER_BACK_ENDED) shellLog::write("session: the app ended its last activity with Back");
    return answer;
}

// (Like touch: the core takes these from any thread and ignores them when no Java app runs.)
void textCommit(const std::string& utf8) {
    if (utf8.empty()) return;
    if (auto arm64 = arm64Controls()) arm64->post({MEGLER_ARM64_TEXT_COMMIT}, utf8);
    else megler_text_commit(utf8.c_str());
}

void textKey(int key) {
    if (auto arm64 = arm64Controls()) arm64->post({MEGLER_ARM64_TEXT_KEY, {key}});
    else megler_text_key(key);
}

void keyboardClosed() {
    if (auto arm64 = arm64Controls()) arm64->post({MEGLER_ARM64_KEYBOARD_CLOSED});
    else megler_keyboard_closed();
}

void keyboardHeight(int pixels) {
    const int height = pixels < 0 ? 0 : pixels;
    if (auto arm64 = arm64Controls()) arm64->post({MEGLER_ARM64_KEYBOARD_HEIGHT, {height}});
    else megler_keyboard_height(height);
}

void setInsets(int left, int top, int right, int bottom) {
    if (auto arm64 = arm64Controls()) arm64->post({MEGLER_ARM64_INSETS, {left, top, right, bottom}});
    else megler_set_insets(left, top, right, bottom);
}

void setSurface(int width, int height, int densityDpi, int rotation) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gSurface.width == width && gSurface.height == height && gSurface.dpi == densityDpi && gSurface.rotation == rotation) return;
        gSurface = Surface{width, height, densityDpi, rotation};
        if (gSnapshot.state == State::starting) {
            gSurfaceWaiting = gSurface;
            return;
        }
        if (gSnapshot.state != State::running) return;
        if (gArm64) {
            gArm64->post(arm64Surface(gSurface));
            return;
        }
    }
    // (Like touch: the core takes it from any thread, and it returns at once.)
    megler_set_surface(width, height, densityDpi, rotation);
}

void setSuspended(bool suspended) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gSuspended = suspended;
        updateXboxPresentation();
    }
    tell();
}

void trimGraphicsForSuspend() {
    if (!platform::isXbox()) return;
    if (const auto current = window()) current->trimOwnDevice();
    // This device can also be used by the window, which trims only devices it created itself.
    if (auto* drawing = GfxHost::shared().device()) {
        winrt::com_ptr<IDXGIDevice3> compositor;
        if (SUCCEEDED(drawing->QueryInterface(IID_PPV_ARGS(compositor.put())))) {
            compositor->Trim();
            shellLog::write("gfx: trimmed the compositor's Direct3D device for suspension");
        }
    }
}

void setVisible(bool visible) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (visible && !gVisible) gShownAt.store(GetTickCount64());
        gVisible = visible;
        updateXboxPresentation();
    }
    tell();
}

void setCovered(bool covered) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gCovered == covered) return;
        if (!covered && gVisible) gShownAt.store(GetTickCount64());
        gCovered = covered;
    }
    shellLog::write(covered ? "session: the screen saver covers the app: paused and stopped, as Android's screen off"
                            : "session: the screen saver is gone: the app is shown again");
    tell();
}

void setFocused(bool focused) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gFocused = focused;
    }
    tell();
}

void setHeadless(bool headless) { gHeadless = headless; }

void setMediaPlays(bool plays) {
    if (gMediaPlays.exchange(plays) == plays) return;
    if (plays) {
        keepRunningEnd("the app's media plays: Windows' background media playback keeps it running");
        return;
    }
    bool keep;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        keep = !gBackground && gVisible && gBackgroundAudio && !gHeadless && gSnapshot.state == State::running;
    }
    if (keep) keepRunning();
}

void setBackground(bool background) {
    // (The sound host alone is told, and whether or not the app runs yet: the app itself knows of paused and not, above.)
    bool keep;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gBackground = background;
        if (gAudio) gAudio->setBackground(background);
        keep = !background && gBackgroundAudio && (gSnapshot.state == State::running || gSnapshot.state == State::starting);
    }
    // Shown again: Keeps Running's session asked for anew, should Windows have taken it back meanwhile (keepRunning).
    if (keep) keepRunning();
}

} // namespace megler::app::session
