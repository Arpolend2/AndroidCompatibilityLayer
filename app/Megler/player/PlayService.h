// Another package of Megler's started out of sight for a request of the app's, as Android starts a process for a service
// another app binds (megler_system_host.background_app; docs/PLAY-LICENSING.md): the Play Store, for an app's licence check
// or its feature modules, without its window coming in front of the app.
//
// Windows' way to start another app's package with no window is an app service: every package of Megler's declares one,
// "megler.play" (Package.appxmanifest; in the app's own process, Windows 10 1607's single-process model: no entry point,
// App::OnBackgroundActivated), and the asking app's process opens an AppServiceConnection to that package's family name.
// Windows starts the package's process in the background, or wakes the one that runs, and keeps it while the connection is
// open and the asking app is in front.
//
//   the asking app (open, close, state)     the package asked (backgroundActivated)
//   -----------------------------------     ---------------------------------------
//   OpenAsync to <family>/megler.play  -->  the task's deferral taken; its memory limit said
//   {"request": "megler.PlayLicensing.<app>"}
//                                       -->  the app that runs here handed MEGLER_BACKGROUND_PREFIX + the request
//                                            (megler_start_activity); none running: started here with no window and no
//                                            activity (megler.AppRunner), the request its first
//                                       <--  {"taken": true}, or {"taken": false, "why": ..}
//   ... the request served through the shared folder (megler.PlayLicensing, megler.PlaySplits) ...
//   Close()                             -->  the deferral completed; a process started for this alone ends (its databases and
//                                            files settled first), and its log says so
//
// A package started so that sees no request within REQUEST_WAIT_MS of its activation, or holds a connection longer than
// LONGEST_MS, lets it go and ends. One opened by its user meanwhile (OnLaunched) shows a line that it is busy, and is
// started again, shown, once the request is over (systemHost::startAgain).
#pragma once

#include <functional>
#include <string>

namespace winrt::Windows::ApplicationModel::Background {
struct IBackgroundTaskInstance;
}

namespace megler::app::playService {

/// The name of the app service every package of Megler's declares (Package.appxmanifest).
constexpr const wchar_t* serviceName = L"megler.play";
/// The request for which a package is started only to compile its app's code ahead of time (megler_compile_ahead_only), as
/// Android's installd runs dex2oat when an app is installed: none of the app's own code runs, and the process ends.
constexpr const char* aotRequest = "megler.Aot";
/// The request for which a package is started to take up a channel another app's process made to it (megler.Ipc: Google Play
/// services in a process of their own, which an app binds over it): this word and the channel file's name. Its connection is
/// kept for as long as the asking app keeps it, not LONGEST_MS.
constexpr const char* ipcRequest = "megler.Ipc:";
inline bool isIpcRequest(const std::string& r) { return r.compare(0, 11, ipcRequest) == 0; }

/// The waits, in one place (docs/PLAY-LICENSING.md, "The waits"). The package asked: from its activation to the request
/// (the request is the connection's first message: this is for a connection that never says it), and the longest a
/// connection is kept. The asking side: from the start to the package's answer that it took the request.
constexpr int REQUEST_WAIT_MS = 60000;
constexpr int LONGEST_MS = 10 * 60000;
constexpr int TAKEN_WAIT_MS = 90000;
/// The longest a start of a package in front waits for its process started with no window to end (waitForHeadlessEnd).
constexpr int HEADLESS_END_WAIT_MS = 15000;
/// The tries of an app's compile ahead of time cut off by Megler's suspension (compileAhead), in all.
constexpr int AOT_TRIES = 3;

/// megler_system_host.background_app: MEGLER_BACKGROUND_START, _STATE or _END for `package` and `request`.
int backgroundApp(const std::string& package, const std::string& request, int what);

/// Before `package` is started in front (systemHost::launch): its process started with no window for a request, while it
/// still runs, is waited for to end -- it has no window to show, and a start in front would find it busy. The Play
/// Store's confirmation of a feature module's session, which the app shows the moment its request ends so, came so. Any
/// thread but the UI's; returns at once where no such process runs.
void waitForHeadlessEnd(const std::string& package);

/// App's own start, given to this before any activation: what makes the core and reads the library without a window (the
/// first steps of App::ensureContent), for a package started for a request alone.
void setCoreStarter(std::function<void()> start);

/// `package`'s app's code compiled ahead of time in its own package's process, started out of sight for that alone (aotRequest),
/// waited for: Megler's install and Update All (ui/SeparateApps.cpp), as Android compiles an app when it installs it. Empty
/// when it went (or there was nothing to compile: the app does not run on ART); else why not, and `cutOff` true where it was
/// cut off -- Megler suspended, its extended execution session taken back, or out of sight meanwhile -- rather than failed:
/// started again at once up to AOT_TRIES times while Megler is shown, else to be tried again once it is. A worker thread: it
/// takes as long as dex2oat does (TikTok Lite's, 31 s on the HP Elite x3; Facebook's some 200 s).
std::string compileAhead(const std::string& package, bool* cutOff = nullptr);

/// App::OnBackgroundActivated: a connection to megler.play. False for any other task.
bool backgroundActivated(winrt::Windows::ApplicationModel::Background::IBackgroundTaskInstance const& task);

/// Whether this process runs its app out of sight for a request (started by backgroundActivated, never shown).
bool headless();

/// App::OnLaunched while headless(): the user opened this app. Said on the window, and the app started again, shown, once
/// the requests are over. UI thread.
void launchedWhileHeadless();

} // namespace megler::app::playService
