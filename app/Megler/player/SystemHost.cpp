#include "pch.h"

#include "player/SystemHost.h"
#include "player/PlayService.h"

#include "library/PhoneAppsList.h"
#include "player/PermissionHost.h"
#include "player/PickerHost.h"
#include "player/Session.h"
#include "player/StorageHost.h"

#include "shell/AppPackage.h"
#include "shell/Files.h"
#include "shell/Relaunch.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "shell/Text.h"

#include <winrt/Windows.ApplicationModel.DataTransfer.h>

#include <chrono>
#include <condition_variable>
#include <memory>

namespace megler::app::systemHost {

using namespace winrt;
using winrt::Windows::Foundation::Uri;
using winrt::Windows::System::Launcher;
using winrt::Windows::System::LauncherOptions;
using winrt::Windows::UI::Core::CoreDispatcher;
using winrt::Windows::UI::Core::CoreDispatcherPriority;

namespace {

std::mutex gMutex; // everything below
CoreDispatcher gDispatcher{nullptr};
Hooks gHooks;
std::string gLabel = "The app", gPackage;
std::string gShared; // what share_text was last given, for the share sheet's request

void onUi(std::function<void()> f) {
    CoreDispatcher d{nullptr};
    {
        std::lock_guard<std::mutex> lock(gMutex);
        d = gDispatcher;
    }
    if (d) d.RunAsync(CoreDispatcherPriority::Normal, [f = std::move(f)] { f(); });
}

fire_and_forget openUri(std::wstring uri) {
    try {
        const bool ok = co_await Launcher::LaunchUriAsync(Uri(uri));
        shellLog::write("system: " + narrow(uri) + (ok ? " opened" : " was not opened: Windows has nothing for it"));
    } catch (const hresult_error& e) {
        shellLog::write(format("system: %s could not be opened (0x%08X)", narrow(uri).c_str(), unsigned(e.code().value)));
    }
}

/// A megler: link opened in the package of that family name; `then` gets whether Windows did.
fire_and_forget openIn(std::wstring family, std::wstring uri, std::function<void(bool)> then) {
    bool ok = false;
    try {
        LauncherOptions options;
        options.TargetApplicationPackageFamilyName(family);
        ok = co_await Launcher::LaunchUriAsync(Uri(uri), options);
    } catch (const hresult_error& e) {
        shellLog::write(format("system: %s could not be opened in %s (0x%08X)", narrow(uri).c_str(), narrow(family).c_str(), unsigned(e.code().value)));
    }
    shellLog::write("system: " + narrow(uri) + (ok ? " opened in " : " not opened in ") + narrow(family));
    if (then) then(ok);
}

std::wstring escaped(const std::string& s) { return std::wstring(Uri::EscapeComponent(hs(s))); }

void openUrlThunk(void*, const char* uri) {
    const std::wstring u = widen(uri ? uri : "");
    onUi([u] { openUri(u); });
}

void shareTextThunk(void*, const char* text, const char*) {
    const std::string t = text ? text : "";
    onUi([t] {
        using namespace winrt::Windows::ApplicationModel::DataTransfer;
        static bool hooked = false;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            gShared = t;
        }
        try {
            auto manager = DataTransferManager::GetForCurrentView();
            if (!hooked) {
                hooked = true;
                manager.DataRequested([](auto&&, DataRequestedEventArgs const& e) {
                    std::string shared, label;
                    {
                        std::lock_guard<std::mutex> lock(gMutex);
                        shared = gShared;
                        label = gLabel;
                    }
                    e.Request().Data().Properties().Title(hs(label));
                    e.Request().Data().SetText(hs(shared));
                });
            }
            DataTransferManager::ShowShareUI();
            shellLog::write("system: the share sheet, with what the app shares");
        } catch (const hresult_error& e) {
            shellLog::write(format("system: no share sheet (0x%08X)", unsigned(e.code().value)));
        }
    });
}

/// The hooks as they are now, for calling outside the lock.
Hooks hooks() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gHooks;
}

void cannotLaunch(const std::string& why) {
    if (auto h = hooks(); h.cannotLaunch) h.cannotLaunch(why);
}

bool installApkThunk(void*, const char* hostPath, const char* name) {
    std::wstring path = widen(hostPath ? hostPath : "");
    std::string file = name && name[0] ? name : "app.apk";
    std::string from;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        from = gLabel;
    }
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        // A session of several files: one app's base and its splits. Megler's installer takes one APK or a bundle file.
        const auto inside = files::list(path, L"*.apk");
        if (inside.size() != 1) {
            onUi([from, file] {
                cannotLaunch(from + " wants to install " + file + " in several APKs at once, which Megler cannot take that way yet: "
                                                                 "install its .apks, .xapk or .apkm, or the APK, from the file manager.");
            });
            return false;
        }
        file = narrow(inside[0]);
        path += L"\\" + inside[0];
    }
    if (!appPackage::isSingleApp()) {
        onUi([path, file, from] {
            if (auto h = hooks(); h.install) h.install(path, file, from);
        });
        return true;
    }
    // An app's own package: the APK to the shared folder's incoming\, then Megler opened on it.
    std::thread([path, file] {
        const std::wstring shared = appPackage::sharedFolder();
        if (shared.empty()) {
            shellLog::write("system: no shared folder to hand " + file + " to Megler through");
            return;
        }
        const std::wstring incoming = shared + L"\\incoming";
        files::makeDirectories(incoming);
        if (!files::copy(path, incoming + L"\\" + widen(file))) {
            shellLog::write("system: " + file + " could not be handed to Megler (the copy into the shared folder failed)");
            phoneAppsList::installOutcome(file, "failed", "The APK could not be handed to Megler: the copy into the shared folder failed.");
            return;
        }
        const std::wstring uri = appPackage::linkScheme() + L":install?name=" + escaped(file);
        onUi([uri] { openIn(meglerFamilyName(), uri, nullptr); });
    }).detach();
    return true;
}

bool uninstallAppThunk(void*, const char* package) {
    const std::string p = package ? package : "";
    if (p.empty() || p.find_first_of("\\/:?&=%") != std::string::npos) return false;
    std::string from;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        from = gLabel;
    }
    if (!appPackage::isSingleApp()) {
        onUi([p, from] {
            if (auto h = hooks(); h.uninstall) h.uninstall(p, from);
        });
        return true;
    }
    // An app's own package: Megler, which has the library and the packages, is opened on it.
    const std::wstring uri = appPackage::linkScheme() + L":uninstall?package=" + escaped(p);
    onUi([uri] { openIn(meglerFamilyName(), uri, nullptr); });
    return true;
}

// megler_system_host.adb_key: a computer whose adb key the user has not allowed asks to debug (docs/ADB.md). Android's SystemUI
// asks "Allow USB debugging?" with the key's fingerprint and a check box, "Always allow from this computer"; here the choice
// is a button of its own. 2: always (the core keeps the key), 1: this once, 0: no -- and no answer, or Back, is no.
int adbKeyThunk(void*, const char* fingerprint, const char* comment) {
    const std::string fp = fingerprint ? fingerprint : "", who = comment && *comment ? comment : "";
    std::string message = i18n::t("adb.fingerprint", {{"fingerprint", fp}});
    if (!who.empty()) message += "\n\n" + i18n::t("adb.name", {{"name", who}});
    message += "\n\n" + i18n::t("adb.allowed");
    shellLog::write("system: a computer asks to debug over adb: " + (who.empty() ? std::string("(no name)") : who) + ", key " + fp);
    const int button = askUser(i18n::t("adb.title"), message, {i18n::t("adb.deny"), i18n::t("adb.once"), i18n::t("adb.always")});
    shellLog::write(std::string("system: adb's question answered ") +
                    (button == 2 ? "Always allow" : button == 1 ? "Allow once" : button == 0 ? "Don't allow" : "by nobody (put away)"));
    return button == 2 ? 2 : button == 1 ? 1 : 0;
}

// megler_system_host.background_app: another package of Megler's started out of sight for a request (player/PlayService.h).
int backgroundAppThunk(void*, const char* package, const char* request, int what) {
    return playService::backgroundApp(package ? package : "", request ? request : "", what);
}

bool launchAppThunk(void*, const char* package, const char* activity) {
    const std::string p = package ? package : "", a = activity ? activity : "";
    if (p.empty()) return false;
    // (its process started with no window for another app's request, while it still runs, ended first: player/PlayService.h)
    std::thread([p, a] {
        playService::waitForHeadlessEnd(p);
        onUi([p, a] { launch(p, a); });
    }).detach();
    return true;
}

/*
 * The user's "Restart now" (folderAdded): Windows ends this process as it restarts the package (RequestRestartAsync), and
 * what the app wrote into its shared mappings of files would end with it (megler_settle_files: they hold it, not the files,
 * until the app's end) -- so the app is stopped first and its databases and files settled, as PlayService's endProcess does
 * before it asks the same; and where Windows waits for this process to end (RestartPending), it ends.
 */
void restartForAddedFolder(const std::string& package) {
    session::stop();
    for (int i = 0; i < 60; i++) {
        const auto state = session::snapshot().state;
        if (state != session::State::running && state != session::State::starting) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (!megler_settle_databases(2000)) shellLog::write("picker: a database was still locked as Megler restarted");
    megler_settle_files();
    const auto why = startAgain(package);
    if (!why.empty()) {
        shellLog::write("picker: restart failed: " + why);
        return;
    }
    shellLog::write("picker: Megler restarts for the folder added; this process ends");
    shellLog::flush();
    try {
        winrt::Windows::ApplicationModel::Core::CoreApplication::Exit();
    } catch (...) {
    }
}

/*
 * A folder picked for the running app was added for its next start (pickerHost::setFolderAdded; issue #118). Only links given
 * to the running app can answer a tree request: the user is told before the request is answered as failed, so that the
 * app's own error cannot hide the reason, and where Windows can restart the package (RequestRestartAsync, a PC's) may ask for
 * that, made once the request is answered. Off the UI thread: askUser waits for it.
 */
void folderAdded(const std::function<void()>& answer) {
    const auto package = runningPackage();
    bool canRestart = false;
    try {
        canRestart = !package.empty() && winrt::Windows::Foundation::Metadata::ApiInformation::IsMethodPresent(
            L"Windows.ApplicationModel.Core.CoreApplication", L"RequestRestartAsync");
    } catch (const hresult_error&) {
    }
    std::vector<std::string> buttons{i18n::t("common.ok")};
    if (canRestart) buttons.push_back(i18n::t("picker.folder.restart"));
    const bool restart = askUser(i18n::t("picker.folder.added"), i18n::t("picker.folder.reopen"), buttons) == 1 && canRestart &&
                         runningPackage() == package;
    answer();
    if (restart) restartForAddedFolder(package);
}

} // namespace

void attach(Hooks hooks) {
    std::lock_guard<std::mutex> lock(gMutex);
    gDispatcher = winrt::Windows::UI::Core::CoreWindow::GetForCurrentThread().Dispatcher();
    gHooks = std::move(hooks);
    pickerHost::attach(gDispatcher);
    // A folder picked for an app (ACTION_OPEN_DOCUMENT_TREE) is found among the links the running app has, or added as one
    // for its next start. Only the links its layer was given: one added since this start is not in the app's storage yet,
    // and a tree of it was a path that led nowhere -- PPSSPP's write test failed in it on a phone, and on a PC it led into
    // the layer's own folder of the same name (issue #108). Such a folder, picked again, is not added twice.
    pickerHost::setStorage(
        [] {
            std::vector<pickerHost::LinkedFolder> l;
            for (const StorageHost::Link& link : StorageHost::shared().linksGiven())
                if (link.answers && !link.path.empty()) l.push_back({link.name, widen(link.path)});
            return l;
        },
        [](winrt::Windows::Storage::StorageFolder const& folder) {
            std::vector<pickerHost::LinkedFolder> added;
            for (const StorageHost::Link& link : StorageHost::shared().links())
                if (!link.path.empty()) added.push_back({link.name, widen(link.path)});
            const std::string already = pickerHost::pathInStorage(std::wstring(folder.Path()), added);
            if (!already.empty()) {
                shellLog::write("picker: the folder picked is /sdcard/" + already + ", added since the app started: apps have it from their next start");
                return already;
            }
            const std::string name = StorageHost::shared().nameForPicked(narrow(std::wstring(folder.Name())));
            if (name.empty()) return std::string();
            const std::string why = StorageHost::shared().add(folder, name);
            if (!why.empty()) shellLog::write("picker: the folder picked could not be added to Android's storage: " + why);
            return why.empty() ? name : std::string();
        });
    pickerHost::setFolderAdded([](std::function<void()> answer) { folderAdded(answer); });
}

megler_system_host callbacks() {
    megler_system_host host = {};
    host.open_url = &openUrlThunk;
    host.share_text = &shareTextThunk;
    host.install_apk = &installApkThunk;
    host.launch_app = &launchAppThunk;
    host.uninstall_app = &uninstallAppThunk;
    host.permission = &permissionHost::thunk;
    host.pick = &pickerHost::thunk;
    host.adb_key = &adbKeyThunk;
    host.background_app = &backgroundAppThunk;
    return host;
}

void setRunningApp(const std::string& label, const std::string& package) {
    std::lock_guard<std::mutex> lock(gMutex);
    gLabel = label.empty() ? std::string("The app") : label;
    gPackage = package;
}

std::string runningLabel() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gLabel;
}

std::string runningPackage() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gPackage;
}

int askUser(const std::string& title, const std::string& message, const std::vector<std::string>& buttons) {
    struct State {
        std::mutex mutex;
        std::condition_variable cv;
        bool done = false;
        int button = -1;
    };
    auto state = std::make_shared<State>();
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (!gDispatcher || !gHooks.ask) return -1;
    }
    onUi([state, title, message, buttons] {
        auto finish = [state](int button) {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->button = button;
            state->done = true;
            state->cv.notify_all();
        };
        if (auto h = hooks(); h.ask) h.ask(title, message, buttons, finish);
        else finish(-1);
    });
    std::unique_lock<std::mutex> lock(state->mutex);
    if (!state->cv.wait_for(lock, std::chrono::minutes(10), [&state] { return state->done; })) {
        shellLog::write("system: no answer to \"" + title + "\" within ten minutes: taken as put away");
        return -1;
    }
    return state->button;
}

std::wstring meglerFamilyName() { return appPackage::meglerFamilyName(); }

void openMegler(const std::wstring& what) { openIn(meglerFamilyName(), appPackage::linkScheme() + L":" + what, nullptr); }

namespace {

/// What startAgain waits for: the UI thread's answer.
struct Again {
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    std::string why;
};

void againDone(const std::shared_ptr<Again>& a, std::string why) {
    std::lock_guard<std::mutex> lock(a->mutex);
    a->why = std::move(why);
    a->done = true;
    a->cv.notify_all();
}

fire_and_forget againOnUi(std::shared_ptr<Again> a, std::string package) {
    using winrt::Windows::ApplicationModel::Core::AppRestartFailureReason;
    using winrt::Windows::ApplicationModel::Core::CoreApplication;
    std::string why;
    // Windows' own restart of the package, a PC's (Windows 10 1709 on): the process ends, and Windows starts the package anew,
    // with these arguments for its launch (App.cpp, OnLaunched).
    bool can = false;
    try {
        can = winrt::Windows::Foundation::Metadata::ApiInformation::IsMethodPresent(L"Windows.ApplicationModel.Core.CoreApplication", L"RequestRestartAsync");
    } catch (const hresult_error&) {
    }
    if (can) {
        try {
            const std::wstring arguments = appPackage::isSingleApp() ? std::wstring(L"megler-restart") : L"megler-restart:" + widen(package);
            const AppRestartFailureReason r = co_await CoreApplication::RequestRestartAsync(arguments);
            if (r == AppRestartFailureReason::RestartPending) {
                shellLog::write("system: Windows restarts the package once this process has ended (RequestRestartAsync)");
                againDone(a, std::string());
                co_return;
            }
            why = format("Windows refused to restart the package (RequestRestartAsync: %s)", r == AppRestartFailureReason::NotInForeground ? "not in the foreground"
                                                                                        : r == AppRestartFailureReason::InvalidUser ? "an invalid user"
                                                                                                                                    : "another reason");
        } catch (const hresult_error& e) {
            why = format("Windows could not restart the package (RequestRestartAsync, 0x%08X)", unsigned(e.code().value));
        }
    } else {
        why = "this Windows restarts no package (RequestRestartAsync came with Windows 10 1709)";
    }
    shellLog::write("system: " + why);
    // Megler's own package, for an app's own: it starts the app again once this process has let go of its file.
    if (!appPackage::isSingleApp()) {
        againDone(a, why + "; Megler runs one app each time it is opened, and has nothing to start it again with");
        co_return;
    }
    if (!relaunch::hold(appPackage::sharedFolder(), package)) {
        againDone(a, why + format("; the file that tells Megler when this process has ended could not be made (error %lu)", GetLastError()));
        co_return;
    }
    bool ok = false;
    try {
        LauncherOptions options;
        options.TargetApplicationPackageFamilyName(meglerFamilyName());
        ok = co_await Launcher::LaunchUriAsync(Uri(appPackage::linkScheme() + L":relaunch?package=" + escaped(package)), options);
    } catch (const hresult_error& e) {
        shellLog::write(format("system: Megler could not be opened to start the app again (0x%08X)", unsigned(e.code().value)));
    }
    if (ok) shellLog::write("system: Megler starts the app again once this process has ended (megler:relaunch)");
    againDone(a, ok ? std::string() : why + "; and Megler could not be opened to start it again");
}

} // namespace

std::string startAgain(const std::string& package) {
    CoreDispatcher d{nullptr};
    {
        std::lock_guard<std::mutex> lock(gMutex);
        d = gDispatcher;
    }
    if (!d) return "there is no window to ask Windows from";
    auto a = std::make_shared<Again>();
    if (d.HasThreadAccess()) {
        // (On the UI thread nothing can be waited for: asked, and the process may end before the answer.)
        againOnUi(a, package);
        return std::string();
    }
    d.RunAsync(CoreDispatcherPriority::High, [a, package] { againOnUi(a, package); });
    std::unique_lock<std::mutex> lock(a->mutex);
    if (!a->cv.wait_for(lock, std::chrono::seconds(5), [&a] { return a->done; })) return "no answer within five seconds";
    return a->why;
}

std::wstring appFamilyName(const std::string& package) {
    char identity[64];
    if (!megler_appx_app_identity(package.c_str(), identity, sizeof(identity))) return L"";
    return widen(identity) + L"_" + std::wstring(winrt::Windows::ApplicationModel::Package::Current().Id().PublisherId());
}

void launch(const std::string& package, const std::string& activity) {
    // The activity's class goes with it: microG's sign-in, which Play Store's AccountManager asks for, is not microG's launcher.
    const std::wstring uri = appPackage::linkScheme() + L":run?package=" + escaped(package) + (activity.empty() ? L"" : L"&activity=" + escaped(activity));
    const std::wstring own = appFamilyName(package);
    shellLog::write("system: starting " + package + (activity.empty() ? "" : "/" + activity));
    // Its own package first; without one, Megler, which plays it from its library.
    openIn(own, uri, [package, uri](bool ok) {
        if (ok) return;
        if (appPackage::isSingleApp()) {
            openIn(meglerFamilyName(), uri, [package](bool started) {
                if (!started) cannotLaunch(package + " is not an app of the phone's own, and Megler could not be opened.");
            });
            return;
        }
        cannotLaunch(package + " runs in Megler only, which runs one app at a time. Install it as an app of the phone's own (its page "
                               "in the Library: Install), and a launcher can start it.");
    });
}

} // namespace megler::app::systemHost
