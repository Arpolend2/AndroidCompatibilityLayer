#include "pch.h"

#include "player/PlayService.h"

#include "megler.h"

#include "library/Library.h"
#include "player/Session.h"
#include "player/SystemHost.h"
#include "shell/AppPackage.h"
#include "shell/ExtendedExecution.h"
#include "shell/Files.h"
#include "shell/LogMirror.h"
#include "shell/Platform.h"
#include "shell/Relaunch.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include <winrt/Windows.ApplicationModel.AppService.h>
#include <winrt/Windows.ApplicationModel.Background.h>

#include <chrono>
#include <cstring>
#include <map>

using namespace winrt;
using namespace winrt::Windows::ApplicationModel::AppService;
using namespace winrt::Windows::ApplicationModel::Background;
using winrt::Windows::Foundation::Collections::ValueSet;

namespace megler::app::playService {

namespace {

using Clock = std::chrono::steady_clock;

long long msSince(Clock::time_point t) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count();
}

std::string seconds(long long ms) { return format("%.1f s", double(ms) / 1000.0); }

/// The requests a package of Megler's may be started for: megler.PlayLicensing's and megler.PlaySplits' words and an app's
/// package (what megler.AppRunner.startRequested takes up without an activity).
bool requestKnown(const std::string& r) {
    if (r == aotRequest) return true;
    // A channel's: its file's name in the services' folder, made of a package's characters and "~" (megler.Ipc).
    if (isIpcRequest(r)) {
        const size_t n = strlen(ipcRequest);
        if (r.size() == n || r.size() > 240) return false;
        for (size_t i = n; i < r.size(); i++) {
            const char c = r[i];
            if (!(c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c >= '0' && c <= '9' || c == '_' || c == '.' || c == '~' || c == '-')) return false;
        }
        return true;
    }
    if (r.size() > 180) return false;
    for (const char* marker : {"megler.PlayLicensing.", "megler.PlaySplits."}) {
        const size_t n = strlen(marker);
        if (r.compare(0, n, marker) != 0 || r.size() == n) continue;
        for (size_t i = n; i < r.size(); i++) {
            const char c = r[i];
            if (!(c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c >= '0' && c <= '9' || c == '_' || c == '.')) return false;
        }
        return true;
    }
    return false;
}

// ---- the asking side

struct Outgoing {
    std::string package, request;
    AppServiceConnection connection{nullptr};
    std::atomic<int> state{MEGLER_BACKGROUND_OPENING};
    std::atomic<bool> ended{false};
    Clock::time_point started = Clock::now();
    /// The time Megler ran since: TAKEN_WAIT_MS counts that alone (a start Megler was suspended in the middle of is not one
    /// that never answered).
    extendedExecution::Stopwatch watch;
};

std::mutex gOutMutex;
std::map<std::string, std::shared_ptr<Outgoing>> gOut;

std::string keyOf(const std::string& package, const std::string& request) { return package + "\n" + request; }

void failedOut(const std::shared_ptr<Outgoing>& o, const std::string& why) {
    if (o->ended.load()) return;
    o->state = MEGLER_BACKGROUND_FAILED;
    shellLog::write("play service: " + o->package + " started in the background for " + o->request + " is not to be had, after " +
                    seconds(msSince(o->started)) + ": " + why);
}

fire_and_forget openOut(std::shared_ptr<Outgoing> o, std::wstring family) {
    co_await winrt::resume_background();
    try {
        AppServiceConnection c;
        c.AppServiceName(serviceName);
        c.PackageFamilyName(family);
        c.ServiceClosed([o](AppServiceConnection const&, AppServiceClosedEventArgs const& e) {
            if (o->ended.load()) return;
            failedOut(o, format("the connection was closed by the other side (AppServiceClosedStatus %d)", int(e.Status())));
        });
        {
            std::lock_guard<std::mutex> lock(gOutMutex);
            o->connection = c;
        }
        const AppServiceConnectionStatus status = co_await c.OpenAsync();
        if (status != AppServiceConnectionStatus::Success) {
            const char* said = status == AppServiceConnectionStatus::AppNotInstalled        ? "its package is not installed"
                               : status == AppServiceConnectionStatus::AppUnavailable       ? "its package is unavailable (being updated, or not registered)"
                               : status == AppServiceConnectionStatus::AppServiceUnavailable ? "its package has no app service megler.play (made by an older Megler)"
                               : status == AppServiceConnectionStatus::NotAuthorized        ? "Windows did not allow it"
                               : status == AppServiceConnectionStatus::DisabledByPolicy     ? "a policy of the device's forbids it"
                                                                                             : "Windows refused the connection";
            failedOut(o, format("OpenAsync answered %d: ", int(status)) + said);
            co_return;
        }
        if (o->ended.load()) {
            c.Close();
            co_return;
        }
        shellLog::write("play service: the connection to " + o->package + " is open, after " + seconds(msSince(o->started)) + "; it is asked for " + o->request);
        ValueSet message;
        message.Insert(L"request", box_value(widen(o->request)));
        const AppServiceResponse response = co_await c.SendMessageAsync(message);
        if (response.Status() != AppServiceResponseStatus::Success) {
            failedOut(o, format("its answer did not come (AppServiceResponseStatus %d)", int(response.Status())));
            co_return;
        }
        const ValueSet answer = response.Message();
        const bool taken = answer && answer.HasKey(L"taken") && unbox_value_or<bool>(answer.Lookup(L"taken"), false);
        if (!taken) {
            const std::string why = answer && answer.HasKey(L"why") ? narrow(unbox_value_or<hstring>(answer.Lookup(L"why"), L"")) : std::string("no reason given");
            failedOut(o, "it did not take the request: " + why);
            co_return;
        }
        if (!o->ended.load()) {
            o->state = MEGLER_BACKGROUND_OPEN;
            shellLog::write("play service: " + o->package + " took " + o->request + " in the background, " + seconds(msSince(o->started)) + " after the start");
        }
    } catch (const hresult_error& e) {
        failedOut(o, format("the connection failed (0x%08X: ", unsigned(e.code().value)) + narrow(e.message()) + ")");
    } catch (...) {
        failedOut(o, "the connection failed");
    }
}

/// The request asked again over a connection that is open (or opening): the package's app is handed it again -- a new
/// request of megler.PlaySplits' in the same app's folder. An answer that does not come is the connection's to say.
fire_and_forget askAgainOut(std::shared_ptr<Outgoing> o) {
    co_await winrt::resume_background();
    for (int i = 0; i < 200 && o->state.load() == MEGLER_BACKGROUND_OPENING; i++) co_await std::chrono::milliseconds(50);
    AppServiceConnection c{nullptr};
    {
        std::lock_guard<std::mutex> lock(gOutMutex);
        c = o->connection;
    }
    if (!c || o->state.load() != MEGLER_BACKGROUND_OPEN) co_return;
    try {
        ValueSet message;
        message.Insert(L"request", box_value(widen(o->request)));
        const AppServiceResponse response = co_await c.SendMessageAsync(message);
        shellLog::write("play service: " + o->package + " asked again for " + o->request + ": " +
                        (response.Status() == AppServiceResponseStatus::Success ? "handed over" : format("no answer (AppServiceResponseStatus %d)", int(response.Status()))));
    } catch (...) {
        shellLog::write("play service: " + o->package + " could not be asked again for " + o->request);
    }
}

int startOut(const std::string& package, const std::string& request) {
    if (!requestKnown(request)) {
        shellLog::write("play service: " + package + " is not started in the background for " + request + ": no request of a kind known");
        return 0;
    }
    const std::wstring family = systemHost::appFamilyName(package);
    if (family.empty()) {
        shellLog::write("play service: " + package + " has no package of Megler's name: not started in the background");
        return 0;
    }
    std::shared_ptr<Outgoing> o;
    {
        std::lock_guard<std::mutex> lock(gOutMutex);
        auto it = gOut.find(keyOf(package, request));
        if (it != gOut.end() && it->second->state.load() > 0) {
            askAgainOut(it->second);
            return 1;
        }
        o = std::make_shared<Outgoing>();
        o->package = package;
        o->request = request;
        gOut[keyOf(package, request)] = o;
    }
    shellLog::write("play service: " + package + " is started in the background for " + request + " (" + narrow(family) + ", app service " +
                    narrow(serviceName) + ")");
    openOut(o, family);
    return 1;
}

void endOut(const std::string& package, const std::string& request) {
    std::shared_ptr<Outgoing> o;
    AppServiceConnection c{nullptr};
    {
        std::lock_guard<std::mutex> lock(gOutMutex);
        auto it = gOut.find(keyOf(package, request));
        if (it == gOut.end()) return;
        o = it->second;
        gOut.erase(it);
        o->ended = true;
        c = o->connection;
    }
    const int was = o->state.exchange(MEGLER_BACKGROUND_NONE);
    shellLog::write("play service: " + package + " in the background for " + request + " is let go of, " + seconds(msSince(o->started)) + " after its start" +
                    (was == MEGLER_BACKGROUND_FAILED ? " (it had failed)" : ""));
    if (!c) return;
    try {
        c.Close();
    } catch (...) {
    }
}

int stateOut(const std::string& package, const std::string& request) {
    std::lock_guard<std::mutex> lock(gOutMutex);
    auto it = gOut.find(keyOf(package, request));
    if (it == gOut.end()) return MEGLER_BACKGROUND_NONE;
    const auto& o = it->second;
    // (A start no answer came to in so long is not to be had: Windows keeps an OpenAsync waiting for a process it cannot start.)
    if (o->state.load() == MEGLER_BACKGROUND_OPENING && o->watch.awakeMs() > TAKEN_WAIT_MS)
        failedOut(o, "it did not take the request in " + seconds(TAKEN_WAIT_MS) + " of Megler's running");
    return o->state.load();
}

// ---- the package asked

struct Incoming {
    int id = 0;
    BackgroundTaskDeferral deferral{nullptr};
    AppServiceConnection connection{nullptr};
    std::string caller, request;
    std::atomic<bool> requested{false}, done{false};
    Clock::time_point activated = Clock::now();
};

std::mutex gInMutex;
std::map<int, std::shared_ptr<Incoming>> gIn;
int gNextIn = 1;
/// The app was started here for a request (headless), and the user opened this package meanwhile (relaunch).
std::atomic<bool> gHeadless{false}, gRelaunch{false}, gEnding{false};
/// Each time the last connection goes, a number: the end waits LINGER_MS for none to come in its place.
std::atomic<int> gGeneration{0};
constexpr int LINGER_MS = 3000;
/// A process that took a channel's request (megler.Ipc: Google Play services' own, serving apps' processes) is kept this long
/// after its last connection went -- Windows suspends it meanwhile, and wakes it for the next app that asks -- so that the
/// next app's start does not wait for their process's cold start (some ten seconds on the HP Elite x3).
constexpr int IPC_LINGER_MS = 10 * 60000;
std::atomic<bool> gServedIpc{false};
Clock::time_point gHeadlessAt;
std::function<void()> gCoreStarter;
std::once_flag gCoreOnce;
std::mutex gStartMutex;

/// This process, started for requests alone, let go of: the app stopped, its databases and files settled, the log written out,
/// and the process ended (Windows would only suspend it).
void endProcess(const std::string& why) {
    if (gEnding.exchange(true)) return;
    std::thread([why] {
        shellLog::write("play service: this process was started for another app's requests and ends now (" + why + "), " +
                        seconds(msSince(gHeadlessAt)) + " after the app started here; memory: " + platform::memorySummary());
        if (session::snapshot().state == session::State::running || session::snapshot().state == session::State::starting) {
            session::stop();
            for (int i = 0; i < 60 && (session::snapshot().state == session::State::running || session::snapshot().state == session::State::starting); i++)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (!megler_settle_databases(2000)) shellLog::write("play service: a database was still locked as the process ended");
        megler_settle_files();
        if (gRelaunch.load()) {
            const std::string why = systemHost::startAgain(appPackage::single().package);
            shellLog::write(why.empty() ? std::string("play service: the app is started again, shown, as its user asked")
                                        : "play service: the app could not be started again, shown: " + why);
        }
        shellLog::write("play service: the process ends");
        shellLog::flush();
        logMirror::now();
        try {
            winrt::Windows::ApplicationModel::Core::CoreApplication::Exit();
        } catch (...) {
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2000));
        TerminateProcess(GetCurrentProcess(), 0);
    }).detach();
}

void finishIn(const std::shared_ptr<Incoming>& in, const std::string& why) {
    if (in->done.exchange(true)) return;
    bool last;
    {
        std::lock_guard<std::mutex> lock(gInMutex);
        gIn.erase(in->id);
        last = gIn.empty();
    }
    shellLog::write(format("play service: connection %d from %s", in->id, in->caller.c_str()) + (in->request.empty() ? "" : " (" + in->request + ")") +
                    " is over after " + seconds(msSince(in->activated)) + ": " + why + "; memory: " + platform::memorySummary());
    try {
        in->deferral.Complete();
    } catch (...) {
    }
    if (!last || !gHeadless.load()) return;
    const int generation = ++gGeneration;
    // (Kept longer where it serves channels -- but not when its user asked to have it shown: that start waits for this end.)
    const int linger = gServedIpc.load() && !gRelaunch.load() ? IPC_LINGER_MS : LINGER_MS;
    if (linger != LINGER_MS) shellLog::write(format("play service: no connection is left; this process serves channels and is kept %d min for the next", linger / 60000));
    std::thread([generation, linger] {
        std::this_thread::sleep_for(std::chrono::milliseconds(linger));
        bool none;
        {
            std::lock_guard<std::mutex> lock(gInMutex);
            none = gIn.empty();
        }
        if (none && gGeneration.load() == generation) endProcess(format("no connection is left, %.1f s after the last went", linger / 1000.0));
    }).detach();
}

/// BackgroundTaskCancellationReason's name: why Windows ended a connection's task -- a compile's among them, whose asking
/// Megler went out of sight (ExecutionTimeExceeded, SystemPolicy, ResourceRevocation are Windows's limits on a background
/// task; extendedBackgroundTaskTime, Package.appxmanifest, is to lift the first).
const char* cancellationName(BackgroundTaskCancellationReason reason) {
    switch (int(reason)) {
    case 0: return "Abort";
    case 1: return "Terminating";
    case 2: return "LoggingOff";
    case 3: return "ServicingUpdate";
    case 4: return "IdleTask";
    case 5: return "Uninstall";
    case 6: return "ConditionLoss";
    case 7: return "SystemPolicy";
    case 8: return "QuietHoursEntered";
    case 9: return "ExecutionTimeExceeded";
    case 10: return "ResourceRevocation";
    case 11: return "EnergySaver";
    default: return "a reason not known here";
    }
}

/// Where the app's package started for aotRequest says how its compile went (compileAhead): <shared>\aot\<package>.result,
/// its first line MEGLER_COMPILED and the rest, the second what the core said.
std::wstring aotResultFile(const std::string& package) { return appPackage::sharedFolder() + L"\\aot\\" + widen(package) + L".result"; }

/// megler_compile_ahead_only's answer, on the core's thread: written where the asking Megler reads it, and this process ended.
void MEGLER_CB compiledHere(void*, int result, const char* said) {
    const std::string package = appPackage::isSingleApp() ? appPackage::single().package : std::string();
    const std::string line = format("%d\n", result) + (said ? said : "") + "\n";
    if (!package.empty()) {
        files::makeDirectories(appPackage::sharedFolder() + L"\\aot");
        if (!files::write(aotResultFile(package), line))
            shellLog::write(format("play service: how the compile went could not be written (error %lu)", GetLastError()));
    }
    shellLog::write(format("play service: the app's code compiled ahead of time here (%d): ", result) + (said ? said : ""));
    endProcess("the app's code was compiled ahead of time, which was all it was started for");
}

/// The app started here, with no window and no activity, for `request`: its first. Empty when it started; else why not.
/// For aotRequest, the core only compiles the app's code ahead of time and ends (megler_compile_ahead_only).
std::string startHeadless(const std::string& request) {
    if (!appPackage::isSingleApp()) return "Megler's own package serves no request so";
    std::call_once(gCoreOnce, [] {
        const Clock::time_point t = Clock::now();
        if (gCoreStarter) gCoreStarter();
        shellLog::write("play service: the core and the library made without a window, in " + seconds(msSince(t)));
    });
    if (!appPackage::singleAppProblem().empty()) return "the app cannot run here: " + appPackage::singleAppProblem();
    std::optional<ApkEntry> entry;
    for (int i = 0; i < 100; i++) {
        entry = Library::instance().find(appPackage::singleAppId());
        if (entry && entry->analysed) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (!entry || !entry->analysed) return "the library has not read the app";
    if (!entry->report.ready()) return "the app is not ready to run";
    appPackage::takeHandover();
    if (request == aotRequest) megler_compile_ahead_only(compiledHere, nullptr);
    else megler_start_activity((std::string(MEGLER_BACKGROUND_PREFIX) + request).c_str());
    gHeadlessAt = Clock::now();
    gHeadless = true;
    // The file that says, to a package that starts this one in front, that this process still runs (waitForHeadlessEnd):
    // held until it ends.
    if (!relaunch::hold(appPackage::sharedFolder(), entry->report.package + ".background"))
        shellLog::write(format("play service: the file that says this process runs could not be held (error %lu)", GetLastError()));
    // (no sound output, no extended execution, none of the phone's devices: player/Session.h)
    session::setHeadless(true);
    // (A surface nobody sees: the app starts no activity, and draws nothing; its size is a phone's.)
    if (!session::start(*entry, winrt::Windows::UI::Xaml::Controls::SwapChainPanel{nullptr}, 720, 1280, 320, 0, /*gamepadConnected=*/false)) {
        gHeadless = false;
        return "an app has run in this process already";
    }
    shellLog::write("play service: " + entry->report.package + " started here with no window for " + request + "; memory: " + platform::memorySummary());
    return std::string();
}

/// A request: handed to the app that runs here, or the app started for it. Empty when it is taken; else why not.
std::string takeRequest(const std::string& request) {
    if (!requestKnown(request)) return "no request of a kind known: " + request;
    if (isIpcRequest(request)) gServedIpc = true;
    std::lock_guard<std::mutex> lock(gStartMutex);
    if (gEnding.load()) return "this process is ending";
    const session::State state = session::snapshot().state;
    if (request == aotRequest && (state == session::State::running || state == session::State::starting))
        return "the app runs here: its code is compiled when it does not";
    if (state == session::State::running || state == session::State::starting) {
        megler_start_activity((std::string(MEGLER_BACKGROUND_PREFIX) + request).c_str());
        shellLog::write(std::string("play service: ") + request + " handed to the app that runs here" + (gHeadless.load() ? " (with no window)" : ""));
        return std::string();
    }
    if (session::spent()) return "the app's run in this process has ended";
    return startHeadless(request);
}

fire_and_forget answer(std::shared_ptr<Incoming> in, AppServiceRequestReceivedEventArgs args) {
    auto deferral = args.GetDeferral();
    std::string request;
    try {
        ValueSet m = args.Request().Message();
        if (m && m.HasKey(L"request")) request = narrow(unbox_value_or<hstring>(m.Lookup(L"request"), L""));
    } catch (...) {
    }
    in->request = request;
    in->requested = true;
    shellLog::write(format("play service: connection %d from %s asks for %s, %.1f s after the activation", in->id, in->caller.c_str(), request.c_str(),
                           double(msSince(in->activated)) / 1000.0));
    co_await winrt::resume_background();
    // Answered at once, before the app is started here (its core, its library and its start take seconds, which the asking
    // side does not wait for on the connection): a start that fails after this ends the connection, which the asking side
    // hears (ServiceClosed).
    std::string why;
    if (!requestKnown(request)) why = "no request of a kind known: " + request;
    else if (gEnding.load()) why = "this process is ending";
    else if (!appPackage::isSingleApp()) why = "Megler's own package serves no request so";
    else if (session::spent() && session::snapshot().state != session::State::running && session::snapshot().state != session::State::starting) why = "the app's run in this process has ended";
    ValueSet r;
    r.Insert(L"taken", box_value(why.empty()));
    if (!why.empty()) r.Insert(L"why", box_value(widen(why)));
    try {
        co_await args.Request().SendResponseAsync(r);
    } catch (...) {
    }
    deferral.Complete();
    if (!why.empty()) {
        finishIn(in, "the request was not taken: " + why);
        co_return;
    }
    try {
        why = takeRequest(request);
    } catch (...) {
        why = "it failed as it was taken";
    }
    if (!why.empty()) finishIn(in, "the request could not be taken: " + why);
}

} // namespace

int backgroundApp(const std::string& package, const std::string& request, int what) {
    if (what == MEGLER_BACKGROUND_START) return startOut(package, request);
    if (what == MEGLER_BACKGROUND_STATE) return stateOut(package, request);
    endOut(package, request);
    return 0;
}

void waitForHeadlessEnd(const std::string& package) {
    const std::wstring shared = appPackage::sharedFolder();
    if (shared.empty() || relaunch::holdFile(shared, package + ".background").empty()) return;
    const Clock::time_point t = Clock::now();
    const bool ended = relaunch::waitForEnd(shared, package + ".background", HEADLESS_END_WAIT_MS);
    const long long ms = msSince(t);
    if (ms > 100 || !ended)
        shellLog::write("play service: " + package + " runs with no window for a request; its start in front waited " + seconds(ms) +
                        (ended ? " for that process to end" : ", and it still runs: started all the same"));
}

void setCoreStarter(std::function<void()> start) { gCoreStarter = std::move(start); }

std::string compileAhead(const std::string& package, bool* cutOff) {
    if (cutOff) *cutOff = false;
    const std::wstring result = aotResultFile(package);
    const Clock::time_point t = Clock::now();
    std::string got, why;
    /*
     * A compile Megler was suspended in the middle of, or whose extended execution session Windows took back, or that went
     * on while Megler was out of sight -- where Windows keeps an app service's task for an asking app that is not in front
     * for so long -- is cut off, not failed: Subway Surfers' was "let go of, 777.8 s after its start (it had failed)" as the
     * owner minimized Megler during Update All (0.1.0.947, suspended for 13 minutes). Started again at once, up to
     * AOT_TRIES in all, where Megler is shown now; else said so (`cutOff`), for a later try (ui/SeparateApps.cpp). Its ten
     * minutes count the time Megler ran alone.
     */
    for (int attempt = 1;; attempt++) {
        files::remove(result);
        why.clear();
        // (The process of the try before, where it still ends, has its end waited for: a start meanwhile would find it ending.)
        if (attempt > 1) waitForHeadlessEnd(package);
        const extendedExecution::Stopwatch watch;
        if (!startOut(package, aotRequest)) return "its package could not be started out of sight";
        int failedFor = 0;
        bool hidden = !extendedExecution::visible();
        for (;;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            if (files::read(result, got) && !got.empty()) break;
            got.clear();
            hidden = hidden || !extendedExecution::visible();
            const int state = stateOut(package, aotRequest);
            // (Closed by the other side as its process ends: its result is written first, and read on the next turns.)
            if (state == MEGLER_BACKGROUND_FAILED || state == MEGLER_BACKGROUND_NONE) {
                if (++failedFor >= 6) {
                    why = "its process ended without saying how the compile went";
                    break;
                }
            }
            if (watch.awakeMs() > LONGEST_MS) {
                why = "it was not over in " + seconds(LONGEST_MS) + " of Megler's running";
                break;
            }
        }
        endOut(package, aotRequest);
        if (why.empty()) break;
        const bool interrupted = watch.interrupted();
        if (!interrupted && !hidden) break;
        // Said for the app's next compile (artvm/mg_artvm.c, compile_app): the cut it finds in its stamp was Megler's, not
        // its process's own end -- Windows ending it, over its memory -- which it counts, and compiles light after two.
        files::makeDirectories(appPackage::sharedFolder() + L"\\aot");
        if (!files::write(appPackage::sharedFolder() + L"\\aot\\" + widen(package) + L".suspended", "cut off by Megler's suspension or its going out of sight\r\n"))
            shellLog::write(format("play service: %s.suspended could not be written (error %lu)", package.c_str(), GetLastError()));
        const std::string how = std::string(interrupted ? "Megler was suspended or its extended execution session taken back" : "Megler was out of sight") +
                                " during it (" + extendedExecution::duration(watch.totalMs()) + ", " + extendedExecution::duration(watch.awakeMs()) +
                                " of them running)";
        if (attempt < AOT_TRIES && extendedExecution::visible()) {
            shellLog::write("play service: " + package + "'s compile was cut off: " + why + "; " + how + ": started again, try " + std::to_string(attempt + 1) +
                            " of " + std::to_string(AOT_TRIES));
            continue;
        }
        shellLog::write("play service: " + package + "'s compile was cut off: " + why + "; " + how + ": " +
                        (attempt < AOT_TRIES ? "Megler is out of sight now, and it is tried again once Megler is shown" : "tried " + std::to_string(attempt) + " times"));
        if (cutOff) *cutOff = true;
        break;
    }
    if (!why.empty()) {
        shellLog::write("play service: " + package + "'s code was not compiled ahead of time: " + why + ", after " + seconds(msSince(t)));
        return why;
    }
    const size_t nl = got.find('\n');
    const int code = atoi(got.c_str());
    std::string said = nl == std::string::npos ? std::string() : got.substr(nl + 1);
    while (!said.empty() && (said.back() == '\n' || said.back() == '\r')) said.pop_back();
    shellLog::write(format("play service: %s's code compiled ahead of time out of sight (%d) in ", package.c_str(), code) + seconds(msSince(t)) + ": " + said);
    return code == MEGLER_COMPILED || code == MEGLER_COMPILED_ALREADY || code == MEGLER_COMPILE_NONE ? std::string() : said;
}

bool headless() { return gHeadless.load(); }

void launchedWhileHeadless() {
    gRelaunch = true;
    shellLog::write("play service: the user opens the app, which runs here with no window for another app's request: it is started again, shown, "
                    "once that is over");
    try {
        systemHost::attach(systemHost::Hooks{});
    } catch (...) {
    }
    bool none;
    {
        std::lock_guard<std::mutex> lock(gInMutex);
        none = gIn.empty();
    }
    if (none) endProcess("the user opened the app");
}

bool backgroundActivated(IBackgroundTaskInstance const& task) {
    AppServiceTriggerDetails details = task.TriggerDetails().try_as<AppServiceTriggerDetails>();
    if (!details) return false;
    if (std::wstring(details.Name()) != serviceName) {
        shellLog::write("play service: a connection to an app service of another name, " + narrow(std::wstring(details.Name())) + ": refused");
        return true;
    }
    auto in = std::make_shared<Incoming>();
    try {
        in->caller = narrow(std::wstring(details.CallerPackageFamilyName()));
    } catch (...) {
    }
    // Only Megler's own packages, which are one publisher's (the family name ends with its id).
    const std::wstring publisher = std::wstring(winrt::Windows::ApplicationModel::Package::Current().Id().PublisherId());
    const std::wstring caller = widen(in->caller);
    if (caller.size() <= publisher.size() + 1 || caller.compare(caller.size() - publisher.size(), publisher.size(), publisher) != 0 ||
        caller[caller.size() - publisher.size() - 1] != L'_') {
        shellLog::write("play service: a connection from " + in->caller + ", a package of another publisher's: refused");
        return true;
    }
    in->deferral = task.GetDeferral();
    in->connection = details.AppServiceConnection();
    {
        std::lock_guard<std::mutex> lock(gInMutex);
        in->id = gNextIn++;
        gIn[in->id] = in;
        ++gGeneration;
    }
    shellLog::write(format("play service: connection %d from %s, activated in the background (the app here %s); memory: ", in->id, in->caller.c_str(),
                           gHeadless.load() ? "runs with no window" : session::snapshot().state == session::State::running ? "runs" : "does not run yet") +
                    platform::memorySummary());
    task.Canceled([in](IBackgroundTaskInstance const&, BackgroundTaskCancellationReason reason) {
        finishIn(in, format("Windows canceled the task (BackgroundTaskCancellationReason %d, ", int(reason)) + cancellationName(reason) + ")");
    });
    in->connection.ServiceClosed([in](AppServiceConnection const&, AppServiceClosedEventArgs const& e) {
        finishIn(in, format("the asking app closed the connection (AppServiceClosedStatus %d)", int(e.Status())));
    });
    in->connection.RequestReceived([in](AppServiceConnection const&, AppServiceRequestReceivedEventArgs const& args) { answer(in, args); });
    std::weak_ptr<Incoming> weak = in;
    std::thread([weak] {
        // (A channel's connection is kept as long as the asking app keeps it: its process's channel lives that long, megler.Ipc.)
        for (int waited = 0;; waited += 500) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            auto in = weak.lock();
            if (!in || in->done.load()) return;
            const bool requested = in->requested.load();
            if (!requested && waited + 500 >= REQUEST_WAIT_MS) {
                finishIn(in, "no request came in " + seconds(REQUEST_WAIT_MS));
                return;
            }
            if (waited + 500 >= LONGEST_MS && !(requested && isIpcRequest(in->request))) {
                finishIn(in, "it was open " + seconds(LONGEST_MS) + ", the longest a connection is kept");
                return;
            }
        }
    }).detach();
    return true;
}

} // namespace megler::app::playService
