// What a Java app asks of the phone beyond its window: megler_system_host (core/include/megler.h). Its calls arrive on the
// app's threads and return at once; what they ask is done on the UI thread.
//   open_url     Windows opens the link (Launcher.LaunchUriAsync): the browser, the mail app, the phone app.
//   share_text   Windows' share sheet with the text (DataTransferManager).
//   install_apk  Megler's installer (ui/AppShell.h, installApkPath), which asks the user. An app's own package hands the
//                APK to Megler: copied into the shared folder's incoming\, then Megler opened with megler:install
//                (App.cpp, OnActivated).
//   launch_app   The app's own package, if it is installed (megler:run, with that package as the target); else Megler with
//                megler:run, which plays it when nothing has run yet in its process.
//   uninstall_app  Megler's uninstaller (ui/AppShell.h, uninstallApp), which asks the user; an app's own package opens
//                Megler with megler:uninstall?package=.
//   permission   player/PermissionHost.h: what Windows' privacy settings or the user said of a permission group, and its
//                question (Windows' own, or Megler's dialog through `ask`) when the app requests one.
//   pick         player/PickerHost.h: Windows' FileOpenPicker and CameraCaptureUI for the app's intents to Android's documents
//                UI, photo picker and camera app, what the user picked or took copied into a folder of the app's.
#pragma once

#include "megler.h"

#include <functional>
#include <string>
#include <vector>

namespace megler::app::systemHost {

struct Hooks {
    /// UI thread: an APK at a path of Megler's own that the app (`from`, its name) wants installed.
    std::function<void(const std::wstring& path, const std::string& name, const std::string& from)> install;
    /// UI thread: another app the phone has (an Android package) that the app (`from`, its name) wants uninstalled.
    std::function<void(const std::string& package, const std::string& from)> uninstall;
    /// UI thread: another app could not be started; `why` says so in a sentence.
    std::function<void(const std::string& why)> cannotLaunch;
    /// UI thread: a question for the user, Material's dialog with these buttons (the confirming one last), shown once no
    /// other is up; `done` gets the button pressed, -1 when it was put away unanswered (Back).
    std::function<void(const std::string& title, const std::string& message, const std::vector<std::string>& buttons, std::function<void(int)> done)> ask;
};

/// UI thread, once: where the app's requests go from now on.
void attach(Hooks hooks);
/// The callbacks for megler_run_config.system, with nothing as their user.
megler_system_host callbacks();
/// The app that runs, for saying who asks (session::start).
void setRunningApp(const std::string& label, const std::string& package);
/// Its label ("The app" before one runs) and its Android package (empty before one runs).
std::string runningLabel();
std::string runningPackage();
/// The question of hooks' `ask`, from a thread that may wait (never the UI thread): the button pressed, -1 when it was put
/// away unanswered, or when there is no one to ask (no shell attached, or no answer within ten minutes).
int askUser(const std::string& title, const std::string& message, const std::vector<std::string>& buttons);
/// UI thread: another app the phone has started -- its own package if it has one, else Megler with it (megler:run). With an
/// activity's class, that activity of it (megler:run's activity; its own package starts it, ui/AppShell.cpp).
void launch(const std::string& package, const std::string& activity = std::string());
/// The family name of Megler's own package (appPackage::meglerFamilyName), and of an app's own package.
std::wstring meglerFamilyName();
std::wstring appFamilyName(const std::string& package);
/// UI thread: Megler's own package opened on its link `what` ("library"), in that package alone: every app's own package
/// declares the links' protocol too, and a link opened with no package named had Windows ask which of them should open it.
void openMegler(const std::wstring& what);
/// The app (Android package `package`) has ended to be started again (megler_restart_asked, session's on_exit; any thread
/// but the UI thread, which this waits for, five seconds at most): Windows asked to restart this package
/// (CoreApplication.RequestRestartAsync, 1709 on) -- in Megler's own package with the app named in the launch's arguments
/// ("megler-restart:<package>", App.cpp) --, else, in an app's own package, Megler asked to start it again once this
/// process has ended (megler:relaunch, which this process's held file tells it of: shell/Relaunch.h). Empty when one of them
/// took it; why not, in a sentence, otherwise.
std::string startAgain(const std::string& package);

} // namespace megler::app::systemHost
