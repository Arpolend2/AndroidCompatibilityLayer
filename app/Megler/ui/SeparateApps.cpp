#include "pch.h"
#include "shell/Arm64Runtime.h"

#include "ui/SeparateApps.h"

#include "megler.h"
#include "library/Library.h"
#if defined(MEGLER_XBOX)
#include "shell/DevicePortal.h"
#endif
#include "shell/BundledApks.h"
#include "shell/ExtendedExecution.h"
#include "shell/Files.h"
#include "shell/Graphics.h"
#include "shell/LogMirror.h"
#include "shell/PickedFile.h"
#include "shell/Platform.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "shell/Text.h"
#include "player/PlayService.h"
#include "ui/AppShell.h"

#include <algorithm>
#include <deque>
#include <map>
#include <optional>
#include <set>

namespace megler::app::ui::separateApps {

using i18n::plural;
using i18n::t;

namespace {

struct Job {
    bool install = true;   // else uninstall
    bool move = false;     // neither: the installed package moved to where Megler's apps are kept (appPackage::moveToKeptVolume)
    ApkEntry entry;        // the app, as the library had it when asked
    std::string package;   // its Android package (empty for a picked APK until it is read, and for a package moved that the library has no APK of)
    std::string id;        // its library id
    std::string identity;  // a move: the package's identity name
    bool whenRead = false; // the library is still to read it
    std::shared_ptr<PickedFile> picked; // an APK picked to be installed, read where it is
};

std::mutex gMutex;
unsigned gGeneration = 1;
bool gListing = false;               // the list of the apps' packages is being asked for
bool gListed = false;                // it came at least once
bool gReachable = false;             // its lister answered, whether or not its list came
std::string gProblem;                // why it could not be had last
std::vector<appPackage::InstalledApp> gInstalled;
/*
 * Of each installed package of a library's app, where Mesa's freedreno can be chosen (shell/Graphics.h), as the last listing
 * found it: whether it has Mesa's DLLs (its record) and whether its app's Graphics ask for them now. Where the two differ the
 * app is to be updated: its package made again with them, or without. By identity name.
 */
struct GraphicsState {
    bool has = false, wants = false;
};
std::map<std::string, GraphicsState> gGraphics;
std::map<std::string, Status> gStatus; // the actions' part (queued, step, made), by Android package
std::deque<Job> gJobs;
Job gRunning;                        // the job the worker is doing now (enqueue), gRunningNow while it does
bool gRunningNow = false;
bool gWorking = false;
std::string gWorkingLine;
std::vector<std::function<void()>> gListWaiters; // what waits for the list (askList)
int gDone = 0, gTotal = 0;           // of the jobs since the worker started
bool gUpdateAll = false;             // Update All asked for since the worker started (its end says "Update All")
bool gRefused = false;               // the last install or uninstall done or refused was refused for access (installsRefused)
bool gSettling = false;              // the shared folder's APK folders are being settled (settleApks): the worker's jobs wait
/*
 * The apps installed on the phone whose folder of the shared folder is known for sure and that the library has no entry of,
 * as the last settling found them (adoptInstalled): moved from another phone with Megler's shared folder (WP Migrate
 * installed their packages there, and Megler's own library stayed behind), or installed while Megler had another library
 * (Megler installed afresh). The Library offers to add them, and Settings' Rescan the Library does (rescanLibrary).
 */
std::vector<sharedApks::Known> gStray;
/*
 * Where the apps' packages are kept (appPackage::AppsStorage), as the last listing found it: one package volume for them
 * all, which the user is asked for before the first install where Windows has more than one (requirePlace).
 */
appPackage::AppsStorage gStorage;
bool gStorageKnown = false;          // a listing has looked at it
bool gPlaceAsked = false;            // the question is up
bool gPlacePutOff = false;           // ... and was answered "Not Now" (or dismissed) last: nothing is installed by itself until it is answered
std::vector<std::function<void()>> gPlaceWaiters; // the installs that wait for its answer

/// Of gStorage's volumes, the one the apps are kept on; -1 where Windows lists none. Under gMutex.
int keptVolumeLocked() {
    for (size_t i = 0; i < gStorage.volumes.size(); i++)
        if (gStorage.volumes[i].kept) return int(i);
    return -1;
}

/// How an install or an uninstall of `package` ended, as far as access goes: refused for it (Megler has not got
/// packageManagement), or not.
void setRefused(const std::string& package, bool denied) {
    std::lock_guard<std::mutex> lock(gMutex);
    if (!package.empty()) gStatus[package].accessDenied = denied;
    gRefused = denied;
    gGeneration++;
}

std::string identityOf(const std::string& package) {
    char identity[64] = {};
    return megler_appx_app_identity(package.c_str(), identity, sizeof(identity)) ? std::string(identity) : std::string();
}

/// "0.1.0.354" before "0.1.0.358".
bool older(const std::string& a, const std::string& b) {
    unsigned x[4] = {}, y[4] = {};
    sscanf_s(a.c_str(), "%u.%u.%u.%u", &x[0], &x[1], &x[2], &x[3]);
    sscanf_s(b.c_str(), "%u.%u.%u.%u", &y[0], &y[1], &y[2], &y[3]);
    for (int i = 0; i < 4; i++)
        if (x[i] != y[i]) return x[i] < y[i];
    return false;
}

/// Under gMutex.
Status statusLocked(const std::string& package) {
    Status s;
    auto it = gStatus.find(package);
    if (it != gStatus.end()) s = it->second;
    s.installed = Installed::unknown;
    s.version.clear();
    s.outdated = false;
    if (!gListed || !gProblem.empty()) return s;
    const std::string identity = identityOf(package);
    s.installed = Installed::no;
    for (const auto& app : gInstalled) {
        if (app.identity != identity) continue;
        s.installed = Installed::yes;
        s.version = app.version;
        s.outdated = older(app.version, appPackage::meglerVersion());
        const auto g = gGraphics.find(identity);
        if (g != gGraphics.end() && g->second.has != g->second.wants) {
            s.graphics = g->second.wants ? Graphics::addMesa : Graphics::dropMesa;
            s.outdated = true;
        }
    }
    return s;
}

void setStep(const std::string& package, const std::string& step) {
    std::lock_guard<std::mutex> lock(gMutex);
    if (!package.empty()) gStatus[package].step = step;
    gWorkingLine = step;
    gGeneration++;
}

/// A picked APK kept after all: copied into the library, which reads it. Empty, or why not.
std::string keepCopy(const Job& job, const std::string& package) {
    setStep(package, t("separate.keeping", {{"name", job.picked->name()}}));
    const std::string error = job.picked->copyTo(Library::instance().directory() + L"\\" + widen(job.id));
    if (error.empty())
        Library::instance().added(job.id);
    else
        shellLog::write("separate apps: " + job.id + " not kept: " + error);
    return error;
}

/// A picked APK read where it is: its report and icon into the library's cache, as the library writes them.
ApkEntry readPicked(const Job& job) {
    ApkEntry entry;
    entry.id = job.id;
    entry.path = job.picked->path();
    entry.size = job.picked->size();
    const std::wstring own = Library::instance().directory() + L"\\" + widen(job.id);
    const std::string path = narrow(entry.path);
    std::string json;
    if (char* report = megler_apk_report(path.c_str())) {
        json = report;
        megler_free(report);
    }
    entry.report = ApkReport::parse(json);
    entry.analysed = entry.report.valid;
    if (!json.empty()) files::write(own + L".json", json);
    uint8_t* icon = nullptr;
    size_t iconSize = 0;
    if (megler_apk_icon(path.c_str(), &icon, &iconSize) && icon && iconSize > 0 &&
        files::write(own + L".icon", std::string_view(reinterpret_cast<const char*>(icon), iconSize)))
        entry.iconPath = own + L".icon";
    if (icon) megler_free(icon);
    shellLog::write("separate apps: " + job.picked->name() + " read where it is: " + (entry.report.package.empty() ? "?" : entry.report.package) +
                    " -- " + i18n::english([&] { return entry.report.status(); }));
    return entry;
}

/// Said in the log once a run: the same line at each listing is not said again.
void sayOnce(const std::string& line) {
    static std::mutex mutex;
    static std::set<std::string> said;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!said.insert(line).second) return;
    }
    shellLog::write(line);
}

/// Whether the library's own copy `entry` is the APK `apk` (a folder's of the shared folder, which make copied from it byte
/// for byte): of one size, its report (beside it) of the same package and version, and its last 64 KB, the ZIP's central
/// directory, the same.
bool sameApk(const ApkEntry& entry, const std::wstring& apk) {
    const uint64_t size = files::size(apk);
    if (!size || files::size(entry.path) != size) return false;
    std::string json;
    if (!files::read(apk + L".json", json)) return false;
    const ApkReport report = ApkReport::parse(json);
    if (!report.valid || report.package != entry.report.package || report.versionCode != entry.report.versionCode ||
        !files::sameEnd(entry.path, apk, 65536))
        return false;
    /*
     * And the same splits, by name and size: an app's bundle unpacked again keeps its base byte for byte and may keep other
     * splits. Ozon from RuStore, reinstalled under 778, whose unpacking had learnt to keep the density split that 775's left
     * out, was its installed package's base: the library's new copy, splits and all, would have been removed for the
     * installed package's folder without that split.
     */
    std::vector<std::wstring> mine, theirs;
    if (!entry.splitsDir.empty()) mine = files::list(entry.splitsDir, L"*");
    const std::wstring splits = Library::splitsDirFor(apk);
    if (files::exists(splits)) theirs = files::list(splits, L"*");
    if (mine.size() != theirs.size()) return false;
    std::sort(mine.begin(), mine.end());
    std::sort(theirs.begin(), theirs.end());
    for (size_t i = 0; i < mine.size(); i++)
        if (_wcsicmp(mine[i].c_str(), theirs[i].c_str()) != 0 || files::size(entry.splitsDir + L"\\" + mine[i]) != files::size(splits + L"\\" + theirs[i]))
            return false;
    return true;
}

/*
 * An installed package whose folder of the shared folder is known for sure (appPackage::settleSharedApks: the one folder whose
 * made.txt names its full name), installed by another than Megler -- Windows's own installer (Open the Package), a file
 * manager, Windows after Megler had given up on it -- taken as Megler's own install is (run): the library's entry of its app
 * reads that APK (Library::adopt), so that Update All makes the next package from it, Uninstall copies it back first, and
 * Google Play services' is registered for the apps (registerInstalledServices, after this); and the package made that waited
 * for Windows's installer, which settleSharedApks removed, is no longer offered on the app's page. An entry that is Megler's
 * copy of another APK (one picked since, to be installed) is left as it is, and none is made where the library has none (the
 * user took the app out of it, or the app came from another phone): true then, and the Library offers to add it, as
 * Settings' Rescan the Library does (addToLibrary). Off the UI thread.
 */
bool adoptInstalled(const sharedApks::Known& known, const std::vector<ApkEntry>& entries) {
    const std::string identity = narrow(known.identity);
    if (known.waitingDone) {
        std::lock_guard<std::mutex> lock(gMutex);
        for (auto& [package, s] : gStatus)
            if (_stricmp(s.made.identity.c_str(), identity.c_str()) == 0) s.made = appPackage::Made();
        gGeneration++;
    }
    const std::wstring folder = L"apks\\" + known.identity + L"\\" + known.token;
    const std::wstring apk = appPackage::sharedFolder() + L"\\" + folder + L"\\app.apk";
    std::optional<ApkEntry> entry;
    for (const ApkEntry& e : entries)
        if (!e.report.package.empty() && _stricmp(identityOf(e.report.package).c_str(), identity.c_str()) == 0) {
            entry = e;
            break;
        }
    if (!entry) {
        sayOnce("separate apps: the installed " + known.fullName + " reads " + narrow(folder) +
                "; the library has no entry of its app, and none is made unless asked (Add to Library, Rescan the Library)");
        return files::exists(apk);
    }
    if (entry->installedPackage == known.fullName && _wcsicmp(entry->path.c_str(), apk.c_str()) == 0) return false;
    if (!files::exists(apk)) {
        sayOnce("separate apps: the installed " + known.fullName + " reads " + narrow(folder) + ", which has no app.apk: " + entry->id +
                " is left as it is");
        return false;
    }
    if (entry->installedPackage.empty() && !sameApk(*entry, apk)) {
        sayOnce("separate apps: " + entry->id + " is Megler's copy of another APK than the installed " + known.fullName + " reads (" +
                narrow(folder) + "): left as it is, to be installed");
        return false;
    }
    // An entry of another installed package's APK (Google Play services' of before, where its package was made from Megler's
    // newer APK): its report and icon are those of the APK it reads now, from beside it.
    if (!entry->installedPackage.empty() && _wcsicmp(entry->path.c_str(), apk.c_str()) != 0) {
        const std::wstring own = Library::instance().directory() + L"\\" + widen(entry->id);
        const std::pair<std::wstring, std::wstring> besides[] = {{apk + L".json", own + L".json"}, {apk + L".icon", own + L".icon"}};
        for (const auto& [from, to] : besides)
            if (files::exists(from) && (!files::copy(from, to + L".part") || !files::move(to + L".part", to)))
                shellLog::write(format("separate apps: %s could not be copied for %s (error %lu)", narrow(from).c_str(), entry->id.c_str(),
                                       GetLastError()));
    }
    shellLog::write("separate apps: the installed " + known.fullName + ", installed by another than Megler, reads " + narrow(folder) +
                    ": the library's " + entry->id + " is its APK now");
    Library::instance().adopt(entry->id, known.fullName, folder);
    return false;
}

/*
 * An installed app the library has no entry of (adoptInstalled), added to it: an entry that reads its APK in the shared
 * folder, as Megler's own install leaves one (Library::adopt), with the report and icon its package was made with beside
 * that APK (the APK read again where there is no report). Its id is its Android package's, as an APK of that name picked
 * would have. Nothing where the library has an entry of its package by now. True when added. Off the UI thread.
 */
bool addToLibrary(const sharedApks::Known& known) {
    const std::wstring shared = appPackage::sharedFolder();
    const std::wstring folder = L"apks\\" + known.identity + L"\\" + known.token;
    const std::wstring apk = shared + L"\\" + folder + L"\\app.apk";
    if (shared.empty() || !files::exists(apk)) {
        shellLog::write("separate apps: " + known.fullName + " not added to the library: " + narrow(folder) + " has no app.apk");
        return false;
    }
    std::string json;
    files::read(apk + L".json", json);
    ApkReport report = ApkReport::parse(json);
    if (!report.valid || report.package.empty()) {
        json.clear();
        if (char* read = megler_apk_report(narrow(apk).c_str())) {
            json = read;
            megler_free(read);
        }
        report = ApkReport::parse(json);
    }
    if (!report.valid || report.package.empty()) {
        shellLog::write("separate apps: " + known.fullName + " not added to the library: its APK in " + narrow(folder) + " could not be read");
        return false;
    }
    Library& library = Library::instance();
    for (const ApkEntry& e : library.entries())
        if (e.report.package == report.package) return false;
    std::string id = Library::idFor(report.package + ".apk");
    if (library.find(id)) id = Library::idFor(report.package + "-" + narrow(known.token) + ".apk");
    const std::wstring own = library.directory() + L"\\" + widen(id);
    if (!files::write(own + L".json", json)) {
        shellLog::write(format("separate apps: %s not added to the library: its report could not be written (error %lu)", known.fullName.c_str(),
                               GetLastError()));
        return false;
    }
    if (files::exists(apk + L".icon")) files::copy(apk + L".icon", own + L".icon");
    library.adopt(id, known.fullName, folder);
    shellLog::write("separate apps: the installed " + known.fullName + ", which the library had no entry of, added to it as " + id + " (it reads " +
                    narrow(folder) + ")");
    return true;
}

/// The folders of apps' APKs in the shared folder set right with what is installed (appPackage::settleSharedApks): the
/// installed packages' kept however they were installed, those the library's entries are in kept, the rest removed; and an
/// installed package that another than Megler installed taken as Megler's own install is (adoptInstalled). Only while no job
/// is queued or running, and a job asked for meanwhile waits for it (gSettling): the package made that waited for Windows's
/// installer may be removed here, which a job of the same app would be writing again. (A package being made has a folder
/// nothing names yet; a folder of the last hour is left alone besides.) Off the UI thread.
void settleApks(const std::vector<appPackage::InstalledApp>& installed) {
    if (appPackage::isSingleApp()) return;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gWorking || !gJobs.empty() || gSettling) return;
        gSettling = true;
    }
    struct Settled {
        ~Settled() {
            std::lock_guard<std::mutex> lock(gMutex);
            gSettling = false;
        }
    } settled;
    const std::vector<ApkEntry> entries = Library::instance().entries();
    std::vector<std::wstring> read;
    for (const ApkEntry& entry : entries)
        if (appPackage::inSharedApks(entry.path)) read.push_back(entry.path.substr(0, entry.path.find_last_of(L'\\')));
    std::vector<sharedApks::Known> stray;
    for (const sharedApks::Known& known : appPackage::settleSharedApks(installed, read))
        if (adoptInstalled(known, entries)) stray.push_back(known);
    std::lock_guard<std::mutex> lock(gMutex);
    gStray = std::move(stray);
    gGeneration++;
}

/// Google Play services installed as an app of its own (Google's or microG's) and not the apps' registered service: its
/// registration after the install failed -- one tried while the once-a-build check of the bundled APKs held its APK open
/// failed so after an Update All, and the record of the package it replaced was then forgotten -- and the apps ran with
/// microG, Play Store refusing to start, until Google Play services' own package was opened. Registered from the library's
/// entry, which costs nothing where it is registered already (appPackage::registerServiceApk). Off the UI thread.
void registerInstalledServices(const std::vector<appPackage::InstalledApp>& installed) {
    if (appPackage::isSingleApp()) return;
    for (const ApkEntry& e : Library::instance().entries()) {
        if (!appPackage::serviceEntry(e) || e.installedPackage.empty()) continue;
        if (std::none_of(installed.begin(), installed.end(), [&](const appPackage::InstalledApp& a) { return a.fullName == e.installedPackage; }))
            continue;
        if (!appPackage::registerServiceApk(e, e.installedPackage, false))
            shellLog::write("separate apps: " + e.installedPackage + " is installed and still not the apps' Google Play services");
    }
}

/// The list of the apps' packages, asked for again: Windows's package manager's, on an Xbox its Device Portal's
/// (appPackage::installedApps). Off the UI thread.
void listInstalled() {
    std::vector<appPackage::InstalledApp> apps;
    std::string error;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gReachable = false;
    }
    const bool ok = appPackage::installedApps(apps, error, [] {
        std::lock_guard<std::mutex> lock(gMutex);
        gReachable = true;
        gGeneration++;
    });
    // Where they are kept, and which volume each is on (Windows's package manager again, each volume's packages).
    appPackage::AppsStorage storage;
    if (ok) storage = appPackage::appsStorage(apps);
    // Whether each library's app's package has Mesa's freedreno, and whether its Graphics ask for it now.
    std::map<std::string, GraphicsState> graphicsOf;
    if (ok && appPackage::mesaChoosable()) {
        const std::wstring shared = appPackage::sharedFolder();
        for (const ApkEntry& e : Library::instance().entries()) {
            if (e.report.package.empty()) continue;
            const std::string identity = identityOf(e.report.package);
            for (const auto& a : apps) {
                if (a.identity != identity) continue;
                GraphicsState& g = graphicsOf[identity];
                g.has = graphics::recordedMesa(shared, identity, a.fullName);
                g.wants = appPackage::glesFor(e.report.package) == "mesa";
                if (g.has != g.wants)
                    sayOnce("separate apps: " + e.report.package + "'s package " + (g.has ? "has" : "lacks") + " Mesa's freedreno, which its Graphics " +
                            (g.wants ? "ask for" : "no longer ask for") + ": to update");
            }
        }
    }
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (ok) {
            gInstalled = apps;
            gGraphics = graphicsOf;
            gListed = true;
            gProblem.clear();
            gStorage = storage;
            gStorageKnown = true;
        } else {
            gProblem = error;
        }
        gListing = false;
        gGeneration++;
    }
    // What the packages no longer need: the Android files of builds none of them is of (after Update All, the older ones'),
    // the folders of apps' APKs none of them reads (an installed package another than Megler installed taken as Megler's
    // own install first, so that Google Play services' is registered for the apps next), the copies of Google Play services'
    // APK but the one registered, and the APKs apps handed over that were left. Then what the shared folder holds, once a run.
    if (ok) appPackage::removeUnusedAndroidRoots(apps);
    if (ok) settleApks(apps);
    if (ok) registerInstalledServices(apps);
    // And the logs' copies of the packages that are gone (shell/LogMirror.h), which would grow in number for ever.
    if (ok) logMirror::removeUninstalled(apps);
    appPackage::removeUnusedServiceCopies();
    appPackage::removeOldHandedApks();
    appPackage::logSharedSpace();
}

/// Whether this Megler runs its apps' Java on Android's own runtime, ART (docs/ART-PLAN.md): its Android files have
/// libart.so (32-bit ARM, a phone's), and so its apps' code is compiled ahead of time when they are installed.
bool artHere() {
    static const bool here = files::exists(platform::installDirectory() + L"\\android\\lib-art\\libart.so");
    return here;
}

/// `package`'s code compiled ahead of time in its own package's process, out of sight (playService::compileAhead), as Android
/// compiles an app when it installs it: the app's first start then runs compiled code, not dex2oat's 30 s or the JIT's
/// warm-up. Its .wanted file, which the app leaves when it started with none (artvm/mg_artvm.c), goes once it went. Off the
/// UI thread; a step of the job, said.
std::mutex gCompileMutex;            // one compile at a time: the worker's after an install, compileWanted's
/*
 * A compile cut off by Megler's suspension, or while it was out of sight (playService::compileAhead, cutOff), is not the app's
 * failure: its .wanted file is left -- as an app that started uncompiled leaves one -- and compileWanted takes it up again
 * once Megler is shown (takeUpCutOff) or at the next start, where Megler was ended meanwhile.
 */
std::atomic<bool> gCutOff{false};
void compileAhead(const std::string& package, const std::function<void(const std::string&)>& step) {
    if (!artHere() || package.empty()) return;
    std::lock_guard<std::mutex> one(gCompileMutex);
    step(t("separate.compiling"));
    bool cutOff = false;
    const std::string why = playService::compileAhead(package, &cutOff);
    const std::wstring wanted = appPackage::sharedFolder() + L"\\aot\\" + widen(package) + L".wanted";
    if (why.empty()) {
        files::remove(wanted);
    } else if (cutOff) {
        files::makeDirectories(appPackage::sharedFolder() + L"\\aot");
        if (!files::exists(wanted) && !files::write(wanted, "cut off by Megler's suspension\r\n"))
            shellLog::write(format("separate apps: %s.wanted could not be written (error %lu)", package.c_str(), GetLastError()));
        gCutOff = true;
        shellLog::write("separate apps: " + package + "'s compile ahead of time was cut off (" + why + "): it is compiled again once Megler is shown; it runs by the JIT until it is");
    } else {
        shellLog::write("separate apps: " + package + "'s code is not compiled ahead of time (" + why + "): it runs by the JIT until it is");
    }
}

/// The apps that started with their code not compiled ahead of time -- installed by a Megler that did not compile, or whose
/// compile out of sight was not over -- and left a .wanted file in the shared folder's aot (artvm/mg_artvm.c): compiled now,
/// each that is installed and has no job waiting, one at a time. Off the UI thread: after the worker's jobs, and once
/// after Megler's first list of its apps.
std::atomic<bool> gWantedRunning{false};
void compileWanted() {
    if (!artHere()) return;
    // (One look at a time: another under way takes up what this one would; a compile cut off meanwhile is taken up after it.)
    if (gWantedRunning.exchange(true)) return;
    struct Done {
        ~Done() { gWantedRunning = false; }
    } done;
    // Megler's own work while it compiles (shell/ExtendedExecution.h): begun with the first compile.
    std::optional<extendedExecution::Work> work;
    const std::wstring folder = appPackage::sharedFolder() + L"\\aot";
    for (const std::wstring& name : files::list(folder, L"*.wanted")) {
        const std::string package = narrow(name.substr(0, name.size() - 7));
        bool installed = false, queued = false, working;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            const std::string identity = identityOf(package);
            for (const auto& a : gInstalled)
                if (a.identity == identity) installed = true;
            queued = std::any_of(gJobs.begin(), gJobs.end(), [&](const Job& j) { return j.package == package; });
            working = gWorking && gRunningNow && gRunning.package == package;
        }
        if (!installed) {
            files::remove(folder + L"\\" + name);
            continue;
        }
        if (queued || working) continue;
        shellLog::write("separate apps: " + package + " started with its code not compiled ahead of time, or its compile was cut off: compiled now, out of sight");
        if (!work) work.emplace("the compiles ahead of time wanted");
        compileAhead(package, [&](const std::string& said) {
            std::lock_guard<std::mutex> lock(gMutex);
            gStatus[package].step = said;
            gGeneration++;
        });
        std::lock_guard<std::mutex> lock(gMutex);
        gStatus[package].step.clear();
        gGeneration++;
    }
}

/// One job. Off the UI thread.
void run(Job& job, int number, int total) {
    const std::string title = job.move && job.entry.id.empty() ? job.identity : job.entry.title();
    auto stepOf = [&](const std::string& what) {
        return total > 1 ? t("separate.ofTotal", {{"app", title}, {"index", std::to_string(number)}, {"count", std::to_string(total)}, {"step", what}}) : what;
    };
    if (job.move) {
        // The installed package, with its private files, to the volume Megler's apps are kept on: Windows moves it, and
        // closes the app first. The APK is not the package's (the shared folder's), and stays where it is.
        appPackage::InstalledApp app;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            for (const auto& a : gInstalled)
                if (a.identity == job.identity) app = a;
        }
        if (app.fullName.empty()) {
            setStep(job.package, t("separate.notInstalled"));
            return;
        }
        setStep(job.package, stepOf(t("separate.moving")));
        const appPackage::InstallResult result =
            appPackage::moveToKeptVolume(app, [&](const std::string& said) { setStep(job.package, stepOf(said)); });
        if (result.ok) {
            std::lock_guard<std::mutex> lock(gMutex);
            const int kept = keptVolumeLocked();
            for (auto& a : gInstalled)
                if (a.identity == job.identity) a.volume = kept;
        }
        shellLog::write("separate apps: " + job.identity + (result.ok ? " moved: " : " not moved: ") + result.said);
        setStep(job.package, total > 1 && !result.ok ? title + ": " + result.said : result.said);
    } else if (job.install) {
        // The app as it is to be packed: a picked APK read where it is, one the library is reading once it has, or the
        // library's entry.
        ApkEntry entry = job.entry;
        std::string package = job.package;
        if (job.picked) {
            setStep("", stepOf(t("separate.reading", {{"name", job.picked->name()}})));
            entry = readPicked(job);
            package = entry.report.package;
            job.package = package;
            if (!arm64Runtime::canPackage(entry)) {
                const std::string kept = keepCopy(job, package);
                setStep(package, t("separate.cannotRun", {{"why", arm64Runtime::packagingProblem(entry)}}) + (kept.empty() ? " " + t("separate.keptInLibrary") : " (" + kept + ")"));
                return;
            }
            std::lock_guard<std::mutex> lock(gMutex);
            gStatus[package].queued = true;
        } else {
            /*
             * The library's entry as it is now, read first where it is still being read: not as it was when the job was asked
             * for. Update All's jobs wait their turn for an hour on a phone, and meanwhile the user may remove the app or add
             * another APK of it: Ozon's, unpacked again from RuStore, was replaced in its job by the entry Update All had taken
             * an hour before, whose package was made from the old APK and its splits, and the new copy was removed (778).
             */
            if (job.whenRead) setStep(package, stepOf(t("separate.readingApk")));
            bool found = false;
            for (int i = 0; i < 600; i++) {
                const auto now = Library::instance().find(job.id);
                if (!now) break;
                found = true;
                entry = *now;
                if (entry.analysed && !entry.analysing) break;
                // After a new build every APK is read again, in the library's order: Update All's first app (2GIS, read
                // among the last) waited 40 s for the 73 before it on the HP's 847.
                if (i == 0) Library::instance().readNext(job.id);
                if (i == 0 && !job.whenRead) setStep(package, stepOf(t("separate.readingApk")));
                Sleep(500);
            }
            if (!found || (!job.whenRead && entry.report.package != job.package)) {
                shellLog::write("separate apps: " + job.id + " is no longer in the library" +
                                (found ? " as " + job.package + "'s APK" : std::string()) + ": not installed");
                setStep(package, t("separate.notInLibrary"));
                return;
            }
            package = entry.report.package;
            job.package = package;
            if (!entry.analysed || !arm64Runtime::canPackage(entry)) {
                setStep(package, t("separate.cannotRun", {{"why", arm64Runtime::packagingProblem(entry)}}));
                return;
            }
        }
        // The APK is not packed: make keeps it in the shared folder, where the package's app reads it. An update takes it
        // from there as it is, or, from a package made before 645, copies it there while that package is still installed.
        setStep(package, stepOf(t("separate.making")));
        // Google Play services or Google Play Store, installed from an older APK than Megler's package brings now: its next
        // package (Update All, after an update of Megler) is made from Megler's (bundledApks::replacementFor), whose report is
        // the library's once it is installed. (An APK of the library's not installed yet is the user's choice, and installed
        // as it is.)
        bundledApks::Replacement replacement;
        if (!job.picked && !entry.installedPackage.empty()) replacement = bundledApks::replacementFor(entry);
        if (!replacement.path.empty()) {
            shellLog::write("separate apps: " + entry.id + ": " + replacement.why + ": its package is made from Megler's " +
                            narrow(replacement.path.substr(replacement.path.find_last_of(L'\\') + 1)));
            entry.path = replacement.path;
            entry.splitsDir.clear();
            entry.size = files::size(replacement.path);
            entry.report = ApkReport::parse(replacement.report);
            entry.analysed = true;
        }
        // The installed package's version, which a package made again by this Megler goes past (appPackage::appPackageVersion).
        std::string installedVersion;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            const std::string identity = identityOf(entry.report.package);
            for (const auto& a : gInstalled)
                if (a.identity == identity) installedVersion = a.packageVersion.empty() ? a.version : a.packageVersion;
        }
        const appPackage::Made made =
            appPackage::make(entry, [&](const std::string& step) { setStep(package, stepOf(step)); }, job.picked.get(), installedVersion);
        if (!made.error.empty()) {
            const std::string kept = job.picked ? keepCopy(job, package) : std::string();
            setStep(package, made.error + (kept.empty() ? std::string() : " (" + kept + ")"));
            return;
        }
        // (make put the library's report of the APK before beside it, which the package's app reads as its own.)
        if (!replacement.path.empty() &&
            !files::write(appPackage::sharedFolder() + L"\\" + made.apkFolder + L"\\app.apk.json", replacement.report))
            shellLog::write("separate apps: the report of " + entry.id + " could not be put beside its APK in the shared folder");
        {
            std::lock_guard<std::mutex> lock(gMutex);
            gStatus[package].made = made;
        }
        // Windows's deployment engine reads the package where it lies; on an Xbox, the console's portal is sent it (shell/AppPackage.h).
        const auto step = [&](const std::string& said) { setStep(package, stepOf(said)); };
        const appPackage::InstallResult result = appPackage::install(made, step);
        setRefused(package, !result.ok && result.accessDenied);
        if (!result.ok) {
            const std::string kept = job.picked ? keepCopy(job, package) : std::string();
#if defined(MEGLER_XBOX)
            // (An Xbox has no installer of its own for a package Megler made: what the console's portal said is all there is.)
            setStep(package, result.said + (kept.empty() ? std::string() : " (" + kept + ")"));
#else
            /*
             * Refused for access at every try: Megler has not got packageManagement, which a phone grants only with the capability
             * part of its interop unlock. Windows's own words, "Access is denied." four times, said nothing of why nor of what to
             * do (a user's phone, 0.1.0.671); the package is made all the same, for Windows's own installer.
             */
            if (result.accessDenied) {
                setStep(package, appPackage::accessDeniedText(t("separate.accessDenied.below")) +
                                     (kept.empty() ? std::string() : " (" + kept + ")"));
                return;
            }
            /*
             * CERT_E_UNTRUSTEDROOT: Windows trusts no certificate of Megler's making (its key is this phone's own, in
             * LocalState) unless it is installed for the machine, which an app may not do. Until 2026-11-07 the phone's Device
             * Portal, asked where the engine refused, installed it with the first package; now the user installs it once,
             * through Windows's own installer of certificates, which the app's page hands the file to.
             */
            const bool untrusted = appPackage::untrustedCertificate(result.said);
            // (Desktop Windows opens no certificate an app hands it: the command that makes the machine trust it, or the
            // certificate in File Explorer.)
            const std::string trust = " " + (platform::isMobile() ? t("separate.untrusted.phone") : t("separate.untrusted.pc", {{"command", appPackage::trustCommand()}}));
            setStep(package, result.said + (untrusted ? trust : " " + t("separate.madeForInstaller")) +
                                 (kept.empty() ? std::string() : " (" + kept + ")"));
#endif
            return;
        }
        // The APK as the installed package's app reads it, in the shared folder (that of a package made before is gone now).
        ApkEntry inShared = entry;
        inShared.path = appPackage::sharedFolder() + L"\\" + made.apkFolder + L"\\app.apk";
        inShared.splitsDir = files::exists(Library::splitsDirFor(inShared.path)) ? Library::splitsDirFor(inShared.path) : std::wstring();
        const bool servicePublished = appPackage::registerServiceApk(inShared, made.fullName, true);
        if (!servicePublished) shellLog::write("microG: installed, but its shared service APK could not be published; launch microG to retry");
        // Installed: the package made is the installed one now, and goes with its record (Windows's installer is not wanted for
        // it). The app is listed as installed at once; the list is asked for again once the queue is done.
        sharedApks::removeWaiting(made.appx);
        {
            std::lock_guard<std::mutex> lock(gMutex);
            gStatus[package].made = appPackage::Made();
            gInstalled.erase(std::remove_if(gInstalled.begin(), gInstalled.end(),
                                            [&](const appPackage::InstalledApp& a) { return a.identity == made.identity; }),
                             gInstalled.end());
            // (On the volume the apps are kept on, unless the install says it could not be moved there: the next list says where.)
            gInstalled.push_back({made.identity, appPackage::meglerVersion(), made.fullName, made.version,
                                  result.note.empty() ? keptVolumeLocked() : -1});
            // (Its Graphics as it was made with them, until the next list.)
            if (appPackage::mesaChoosable()) gGraphics[made.identity] = GraphicsState{made.mesa, made.mesa};
            gGeneration++;
        }
        // The library's entry is that APK now, and Megler's own copy, if it had one, goes: one copy of it on the phone. (In the
        // package, as before 645, Megler could not read it once Windows installed it as the Store installs an app.)
        // Unless the library has another APK of the app by now, added while this package was made: that one is kept, for its
        // own job (enqueue), and not removed as the APK just installed.
        const std::optional<ApkEntry> now = job.picked ? std::optional<ApkEntry>() : Library::instance().find(job.id);
        const bool replaced = now && now->installedPackage.empty() && _wcsicmp(now->path.c_str(), entry.path.c_str()) != 0;
        if (!replacement.path.empty() && !replaced)
            files::write(Library::instance().directory() + L"\\" + widen(job.id) + L".json", replacement.report);
        appPackage::sharedApkInstalled(made);
        if (replaced)
            shellLog::write("separate apps: " + job.id + " is another APK in the library since its package was made: kept, to be installed");
        else
            Library::instance().adopt(job.id, made.fullName, made.apkFolder);
        // Its code compiled ahead of time, as Android does at an install (and Update All after an update of Megler's).
        compileAhead(package, [&](const std::string& said) { setStep(package, stepOf(said)); });
        // (And where it is, when Windows did not move it to where Megler's apps are kept: InstallResult::note.)
        setStep(package, t("separate.installed") + (result.note.empty() ? std::string() : " " + result.note));
    } else {
        appPackage::InstalledApp app;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            const std::string identity = identityOf(job.package);
            for (const auto& a : gInstalled)
                if (a.identity == identity) app = a;
        }
        if (app.fullName.empty()) {
            setStep(job.package, t("separate.notInstalled"));
            return;
        }
        // An app whose APK is the installed package's: copied back first, so that the library keeps it -- as the library has
        // it now: one removed from the library meanwhile (an app's uninstall removes it at once, AppShell::uninstallApp) is
        // not, and was then never uninstalled, restore having no entry to copy into.
        const std::optional<ApkEntry> now = job.id.empty() ? std::optional<ApkEntry>() : Library::instance().find(job.id);
        if (now && !now->installedPackage.empty()) {
            setStep(job.package, stepOf(t("separate.copyingBack")));
            const std::string error = Library::instance().restore(now->id);
            if (!error.empty()) {
                setStep(job.package, t("separate.notUninstalled", {{"why", error}}));
                return;
            }
        }
        setStep(job.package, stepOf(t("separate.uninstalling")));
        const appPackage::InstallResult result = appPackage::uninstall(app);
        setRefused(job.package, !result.ok && result.accessDenied);
        if (result.ok) {
            std::lock_guard<std::mutex> lock(gMutex);
            gInstalled.erase(std::remove_if(gInstalled.begin(), gInstalled.end(),
                                            [&](const appPackage::InstalledApp& a) { return a.identity == app.identity; }),
                             gInstalled.end());
        }
        // (Refused for access, as an install is where Megler has not got packageManagement: Windows uninstalls it itself.)
        const std::string elsewhere = t(platform::isMobile() ? "separate.uninstallElsewhere.phone" : "separate.uninstallElsewhere.pc");
        setStep(job.package, result.ok             ? t("separate.uninstalled")
                             : result.accessDenied ? appPackage::accessDeniedText(elsewhere)
                                                   : result.said);
    }
}

/// A listing ended: what waited for it goes on (and, after the first since Megler started, the apps whose code is wanted
/// compiled ahead of time: compileWanted, on a thread of its own, a few seconds on). UI thread.
void listAnswered() {
    static bool wantedLooked = false;
    if (!wantedLooked && artHere()) {
        wantedLooked = true;
        std::thread([] {
            std::this_thread::sleep_for(std::chrono::seconds(5));
            try {
                compileWanted();
            } catch (...) {
                shellLog::write("separate apps: the apps wanted compiled ahead of time could not be looked at");
            }
        }).detach();
    }
    std::vector<std::function<void()>> waiters;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        waiters.swap(gListWaiters);
    }
    for (auto& then : waiters) then();
}

/// The worker: the jobs one after another, then the list again. UI thread.
void startWorker(AppShell& shell) {
    bool updateAll;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gWorking || gJobs.empty()) return;
        gWorking = true;
        gDone = 0;
        gTotal = int(gJobs.size());
        updateAll = gUpdateAll;
    }
    /*
     * Megler's own work from here to the jobs' end (shell/ExtendedExecution.h): an extended execution session asked for now,
     * while Megler is shown -- one asked for once it is minimized and suspended is too late (0.1.0.947: the owner minimized
     * Megler during Update All, and Windows suspended it for 13 minutes) --, let go of at the end, where a line says how long
     * the jobs took and how much of it Megler was out of sight and suspended. Taken back by Windows meanwhile, the line said
     * then names the job under way; the jobs go on where they stopped once Megler runs again.
     */
    auto work = std::make_shared<extendedExecution::Work>(updateAll ? "Update All" : "the installs", [] {
        std::lock_guard<std::mutex> lock(gMutex);
        return format("job %d of %d", gDone, gTotal) + (gRunningNow ? ", " + (gRunning.package.empty() ? gRunning.identity : gRunning.package) : std::string());
    });
    AppShell* shellPointer = &shell;
    shell.runInBackground(
        [work] {
            // (Not while a listing settles the shared folder's APK folders: settleApks, which no longer begins once this has.)
            for (;;) {
                {
                    std::lock_guard<std::mutex> lock(gMutex);
                    if (!gSettling) break;
                }
                Sleep(50);
            }
            for (;;) {
                Job job;
                int number = 0, total = 0;
                {
                    std::lock_guard<std::mutex> lock(gMutex);
                    if (gJobs.empty()) break;
                    job = gJobs.front();
                    gJobs.pop_front();
                    gRunning = job;
                    gRunningNow = true;
                    number = ++gDone;
                    total = std::max(gTotal, gDone + int(gJobs.size()));
                    gTotal = total;
                }
                run(job, number, total);
                std::lock_guard<std::mutex> lock(gMutex);
                gRunningNow = false;
                gRunning = Job();
                // (Queued still where another job of the app waits: one asked for while this ran.)
                if (!job.package.empty())
                    gStatus[job.package].queued =
                        std::any_of(gJobs.begin(), gJobs.end(), [&](const Job& j) { return j.package == job.package; });
                gGeneration++;
            }
            compileWanted();
            {
                std::lock_guard<std::mutex> lock(gMutex);
                gListing = true;
            }
            listInstalled();
            int total;
            bool updateAll;
            {
                std::lock_guard<std::mutex> lock(gMutex);
                total = gTotal;
                updateAll = gUpdateAll;
                gUpdateAll = false;
            }
            work->end(format("%s, %d %s", updateAll ? "Update All" : "the installs", total, total == 1 ? "job" : "jobs"));
        },
        [shellPointer] {
            {
                std::lock_guard<std::mutex> lock(gMutex);
                gWorking = false;
                gWorkingLine.clear();
                gGeneration++;
            }
            listAnswered();
            // Asked for while the last was going on.
            startWorker(*shellPointer);
        });
}

/// Whether two jobs ask for the same thing: of one app, one kind, and for an install the same APK the same way.
bool sameRequest(const Job& a, const Job& b) {
    if (a.install != b.install || a.move != b.move || a.package != b.package) return false;
    if (a.move || !a.install) return a.identity == b.identity;
    return !a.picked && !b.picked && a.id == b.id && a.whenRead == b.whenRead && _wcsicmp(a.entry.path.c_str(), b.entry.path.c_str()) == 0;
}

/*
 * A job of an app that has one waiting or running already. Each used to be dropped while the app had a job queued: an
 * uninstall asked for while Update All's install of the app waited its turn did nothing, nor did the install of the app's
 * APK added again meanwhile -- and Update All's job, with the library's entry as it was an hour before, installed the
 * old APK and removed the new one (a user's Ozon from RuStore, 778). Now the newer request takes the place of a job of the
 * app that waits, as what the user wants now, and waits for one that runs; the same request again is all that is dropped.
 */
void enqueue(AppShell& shell, Job job) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (!job.package.empty()) {
            Status& s = gStatus[job.package];
            const auto waiting = std::find_if(gJobs.begin(), gJobs.end(), [&](const Job& j) { return j.package == job.package; });
            const std::string step = t(job.move ? "separate.waiting.move" : job.install ? "separate.waiting" : "separate.waiting.uninstall");
            if (waiting != gJobs.end()) {
                if (sameRequest(*waiting, job)) return;
                shellLog::write("separate apps: " + job.package + ": " + (job.move ? "the move" : job.install ? "the install" : "the uninstall") +
                                " asked for now takes the place of the job that waited");
                *waiting = std::move(job);
                s.queued = true;
                s.step = step;
                gGeneration++;
                return;
            }
            const bool running = gRunningNow && gRunning.package == job.package;
            if (running && sameRequest(gRunning, job)) return;
            if (running)
                shellLog::write("separate apps: " + job.package + ": " + (job.move ? "the move" : job.install ? "the install" : "the uninstall") +
                                " asked for now waits for the job of the app that runs");
            else
                s.step = step;
            s.queued = true;
        }
        gTotal++;
        if (!gWorking) gWorkingLine = job.picked ? t("separate.reading", {{"name", job.picked->name()}}) : t("separate.starting");
        gJobs.push_back(std::move(job));
        gGeneration++;
    }
    startWorker(shell);
}

/// The volumes one may choose of: those that are there and have a name, by which the choice is kept (placement::appsPlace).
bool choosable(const appPackage::AppsVolume& volume) { return !volume.place.offline && !volume.place.name.empty(); }

/// "12.3 GB free · Megler is here".
std::string volumeDetail(const appPackage::AppsVolume& volume) {
    std::string said = volume.freeBytes ? t("settings.storage.free", {{"free", formattedByteCount(volume.freeBytes)}}) : std::string();
    if (volume.megler) said += std::string(said.empty() ? "" : " · ") + t("settings.storage.meglerHere");
    return said;
}

/// A move of every installed package of Megler's apps that is on another volume than the one they are kept on -- Google
/// Play services and Google Play Store as any other, and those the library has no APK of. How many. UI thread.
int moveElsewhere(AppShell& shell) {
    std::vector<appPackage::InstalledApp> elsewhere;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        const int kept = keptVolumeLocked();
        if (kept < 0) return 0;
        for (const auto& a : gInstalled)
            if (a.volume >= 0 && a.volume != kept) elsewhere.push_back(a);
    }
    if (elsewhere.empty()) return 0;
    const auto entries = Library::instance().entries();
    int asked = 0;
    for (const auto& app : elsewhere) {
        Job job;
        job.install = false;
        job.move = true;
        job.identity = app.identity;
        for (const auto& e : entries)
            if (!e.report.package.empty() && identityOf(e.report.package) == app.identity) {
                job.entry = e;
                job.id = e.id;
                job.package = e.report.package;
            }
        enqueue(shell, std::move(job));
        asked++;
    }
    shellLog::write(format("separate apps: %d of Megler's apps' packages are on another volume than the one they are kept on: each is moved", asked));
    return asked;
}

/// The apps are kept on the volume named `name` from now on: remembered, the installs that waited for the answer go on,
/// and the packages installed elsewhere are moved. UI thread.
void placeChosen(AppShell& shell, const std::string& name, const char* where) {
    appPackage::keepAppsOn(name);
    std::vector<std::function<void()>> waiters;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gStorage.ask = false;
        gStorage.chosen = true;
        for (auto& volume : gStorage.volumes) volume.kept = narrow(volume.place.name) == name;
        gPlacePutOff = false;
        waiters.swap(gPlaceWaiters);
        gGeneration++;
    }
    shellLog::write(std::string("separate apps: where Megler's apps are kept was chosen ") + where + ": " + name);
    // (Those asked for first: each is installed on the volume chosen, or updated where it is and moved after.)
    for (auto& then : waiters) then();
    moveElsewhere(shell);
}

/// The question before the first install where Windows has more than one package volume: which of them Megler's apps are
/// kept on, one for them all. UI thread.
void askPlace(AppShell& shell) {
    appPackage::AppsStorage storage;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        storage = gStorage;
    }
    const bool mobile = platform::isMobile();
    AppShell::DialogSpec spec;
    spec.title = t("separate.place.title");
    spec.message = t(mobile ? "separate.place.phone" : "separate.place.pc");
    spec.buttons = {t("settings.folders.notNow.title")};
    std::vector<std::string> names;
    for (const auto& volume : storage.volumes) {
        if (!choosable(volume)) continue;
        spec.choices.push_back({volume.title, volumeDetail(volume)});
        names.push_back(narrow(volume.place.name));
    }
    shellLog::write(format("separate apps: asking where Megler's apps are kept, of %u volumes, before the first install", unsigned(names.size())));
    std::weak_ptr<AppShell> weak = shell.weak_from_this();
    shell.dialogWhenFree(std::move(spec), [weak, names](int button, std::string) {
        const int chosen = button - 1;  // (after the one button)
        {
            std::lock_guard<std::mutex> lock(gMutex);
            gPlaceAsked = false;
        }
        auto self = weak.lock();
        if (self && chosen >= 0 && size_t(chosen) < names.size()) {
            placeChosen(*self, names[size_t(chosen)], "before the first install");
            return;
        }
        // Not Now, or dismissed: nothing is installed, and what waited for the answer is dropped. An install asked for by
        // hand asks again; Google Play's own (ui/GooglePlay.cpp) waits for the answer.
        {
            std::lock_guard<std::mutex> lock(gMutex);
            gPlaceWaiters.clear();
            gPlacePutOff = true;
            gGeneration++;
        }
        shellLog::write("separate apps: where Megler's apps are kept was not chosen: nothing is installed until it is");
    });
}

} // namespace

void refresh(AppShell& shell) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gListing || gWorking) return;
        gListing = true;
    }
    shell.runInBackground([] { listInstalled(); }, [] { listAnswered(); });
}

void askList(AppShell& shell, std::function<void()> then) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gListWaiters.push_back(std::move(then));
    }
    // (A listing or the worker under way runs them as it ends.)
    refresh(shell);
}

unsigned generation() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gGeneration;
}

std::string listProblem() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gProblem;
}

bool checking() {
    std::lock_guard<std::mutex> lock(gMutex);
    return !gListed && gProblem.empty();
}

Status status(const std::string& androidPackage) {
    std::lock_guard<std::mutex> lock(gMutex);
    return statusLocked(androidPackage);
}

#if defined(MEGLER_XBOX)
namespace {

void askPortalSignIn(AppShell& shell) {
    /*
     * The user name and password of the console's Device Portal (Dev Home, Remote access settings, where its authentication
     * is on), one field at a time: a dialog has one. Kept in Windows's credential locker (shell/DevicePortal.h), forgotten
     * when the portal refuses them, and the list asked for again with them at once.
     */
    AppShell::DialogSpec name;
    name.title = t("portal.xbox.title");
    name.message = t("portal.xbox.user");
    name.field = true;
    name.fieldText = devicePortal::savedCredentials().user;
    name.fieldPlaceholder = t("portal.xbox.userName");
    name.buttons = {t("common.cancel"), t("common.next")};
    std::weak_ptr<AppShell> weak = shell.weak_from_this();
    shell.dialog(std::move(name), [weak](int button, std::string user) {
        auto self = weak.lock();
        if (!self || button != 1 || user.empty()) return;
        AppShell::DialogSpec password;
        password.title = t("portal.xbox.title");
        password.message = t("portal.xbox.password", {{"user", user}});
        password.field = true;
        password.secret = true;
        password.fieldPlaceholder = t("portal.xbox.passwordField");
        password.buttons = {t("common.cancel"), t("portal.xbox.signIn")};
        self->dialog(std::move(password), [weak, user](int button, std::string word) {
            auto self = weak.lock();
            if (!self || button != 1) return;
            devicePortal::saveCredentials({user, word});
            shellLog::write("separate apps: the Xbox's Device Portal's user name and password given, for " + user);
            refresh(*self);
        });
    });
}

} // namespace
#endif

List list() {
    std::lock_guard<std::mutex> lock(gMutex);
    if (gReachable) return List::ready;
    if (!gProblem.empty()) return List::unavailable;
    return gListed ? List::ready : List::unknown;
}

bool requireList(AppShell& shell, std::function<void()> retry) {
    const List state = list();
    if (state == List::ready) return true;
    /*
     * Asked for before the first list came: done once it has. The flag ui-update-all is acted on a second after the start,
     * and a Lumia 650's Megler 648 acted on it 156 ms before Windows listed the apps' packages: it said "Asking the Device
     * Portal", and Update All waited for the owner's tap, 18 s later.
     */
    if (state == List::unknown && retry) {
        shellLog::write("separate apps: waiting for the list of the installed apps");
        std::weak_ptr<AppShell> weak = shell.weak_from_this();
        askList(shell, [weak, retry = std::move(retry)] {
            auto self = weak.lock();
            if (!self) return;
            // (Once: a list still not known has the shell say so.)
            if (list() == List::unknown)
                requireList(*self);
            else
                retry();
        });
        return false;
    }
    refresh(shell);  // asked again, for the next try
    if (state == List::unknown) {
        shell.alert(t("separate.listing.title"), t("separate.listing"));
        return false;
    }
    const std::string why = listProblem();
    shellLog::write("separate apps: nothing installed while no list of the installed apps can be had: " + why);
#if defined(MEGLER_XBOX)
    // The Xbox's Device Portal, which lists, installs and uninstalls the apps' packages on a console: its user name and
    // password asked for where it wants them, else what it said and the way to it (appPackage::portalHelp, in `why` where
    // it was not reached at all).
    if (appPackage::portalWantsSignIn()) {
        askPortalSignIn(shell);
        return false;
    }
    shell.alert(t("portal.xbox.title"), t("portal.xbox.noList", {{"why", why}}));
#else
    /*
     * Windows's package manager, which lists, installs and uninstalls the apps' packages, did not answer. Until 2026-11-07
     * the phone's Device Portal was asked then, and this said to turn the portal on; nothing is asked of the portal any more,
     * and there is nothing to turn on: the restricted capabilities packageQuery and packageManagement are in Megler's
     * manifest, and Windows grants them when it installs Megler.
     */
    shell.alert(t("separate.noList.title"), t("separate.noList", {{"why", why}}));
#endif
    return false;
}

bool requirePlace(AppShell& shell, std::function<void()> retry) {
    bool listing = false;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gStorageKnown) {
            if (!gStorage.ask) return true;
            if (retry) gPlaceWaiters.push_back(std::move(retry));
            if (gPlaceAsked) return false;
            gPlaceAsked = true;
        } else {
            // (Not looked at yet: the list's lister has answered and the list is still coming, which looks at it.)
            listing = gListing;
            if (!listing || !retry) return true;
        }
    }
    if (listing)
        askList(shell, std::move(retry));
    else
        askPlace(shell);
    return false;
}

bool placePutOff() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gStorageKnown && gStorage.ask && gPlacePutOff;
}

Storage storage() {
    Storage s;
    std::lock_guard<std::mutex> lock(gMutex);
    s.known = gStorageKnown;
    s.storage = gStorage;
    s.apps.assign(gStorage.volumes.size(), 0);
    const int kept = keptVolumeLocked();
    for (const auto& a : gInstalled) {
        if (a.volume < 0 || size_t(a.volume) >= s.apps.size()) continue;
        s.apps[size_t(a.volume)]++;
        if (kept >= 0 && a.volume != kept) s.elsewhere++;
    }
    return s;
}

void keepAppsOn(AppShell& shell, const std::string& volumeName) { placeChosen(shell, volumeName, "in Megler's Settings"); }

void moveAllToKept(AppShell& shell) { moveElsewhere(shell); }

void install(AppShell& shell, const std::string& apkId, bool whenRead) {
    if (!requireList(shell, [&shell, apkId, whenRead] { install(shell, apkId, whenRead); })) return;
    if (!requirePlace(shell, [&shell, apkId, whenRead] { install(shell, apkId, whenRead); })) return;
    const auto entry = Library::instance().find(apkId);
    if (!entry || (!whenRead && entry->report.package.empty())) return;
    shellLog::write("separate apps: install " + apkId);
    Job job;
    job.entry = *entry;
    job.package = entry->report.package;
    job.id = apkId;
    job.whenRead = whenRead;
    enqueue(shell, std::move(job));
}

void installPicked(AppShell& shell, std::shared_ptr<PickedFile> picked, const std::string& apkId) {
    if (!requireList(shell, [&shell, picked, apkId] { installPicked(shell, picked, apkId); })) return;
    if (!requirePlace(shell, [&shell, picked, apkId] { installPicked(shell, picked, apkId); })) return;
    shellLog::write("separate apps: install " + picked->name() + " where it is, as " + apkId);
    Job job;
    job.id = apkId;
    job.picked = std::move(picked);
    enqueue(shell, std::move(job));
}

void uninstall(AppShell& shell, const std::string& androidPackage) {
    shellLog::write("separate apps: uninstall " + androidPackage);
    Job job;
    job.install = false;
    job.package = androidPackage;
    for (const auto& e : Library::instance().entries())
        if (e.report.package == androidPackage) {
            job.entry = e;
            job.id = e.id;
        }
    enqueue(shell, std::move(job));
}

std::vector<std::string> outdatedIds() {
    std::vector<std::string> ids;
    const auto entries = Library::instance().entries();
    std::lock_guard<std::mutex> lock(gMutex);
    for (const auto& e : entries) {
        if (e.report.package.empty() || !arm64Runtime::canPackage(e)) continue;
        const Status s = statusLocked(e.report.package);
        if (s.installed == Installed::yes && s.outdated && !s.queued) ids.push_back(e.id);
    }
    return ids;
}

std::optional<bool> packageHasMesa(const std::string& androidPackage) {
    const std::string identity = identityOf(androidPackage);
    std::lock_guard<std::mutex> lock(gMutex);
    const auto g = gGraphics.find(identity);
    if (g == gGraphics.end() ||
        std::none_of(gInstalled.begin(), gInstalled.end(), [&](const appPackage::InstalledApp& a) { return a.identity == identity; }))
        return std::nullopt;
    return g->second.has;
}

void updateAll(AppShell& shell) {
    // (Which apps are outdated is known from the list: asked for before it came, as the flag ui-update-all is, it waits.)
    if (!requireList(shell, [&shell] { updateAll(shell); })) return;
    const auto ids = outdatedIds();
    shellLog::write(format("separate apps: update all, %u", unsigned(ids.size())));
    if (!ids.empty()) {
        std::lock_guard<std::mutex> lock(gMutex);
        gUpdateAll = true;
    }
    for (const auto& id : ids) install(shell, id);
}

std::string working() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gWorking || !gJobs.empty() ? gWorkingLine : std::string();
}

void takeUpCutOff(AppShell& shell) {
    if (!gCutOff.load()) return;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gWorking || !gJobs.empty() || gListing) return;
    }
    if (gWantedRunning.load() || !gCutOff.exchange(false)) return;
    shellLog::write("separate apps: Megler is shown again after a compile ahead of time was cut off: the compiles wanted are taken up");
    shell.runInBackground([] {
        try {
            compileWanted();
        } catch (...) {
            shellLog::write("separate apps: the compiles cut off could not be taken up");
        }
    });
}

bool installsRefused() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gRefused;
}

unsigned strayCount() {
    std::lock_guard<std::mutex> lock(gMutex);
    return unsigned(gStray.size());
}

void rescanLibrary(AppShell& shell, bool tell) {
    if (appPackage::isSingleApp()) return;
    shellLog::write("separate apps: the library rescanned");
    // The APKs a PC has put in Pictures\Megler\apks since the start.
    Library::instance().takeUsbApksNow();
    // The list asked for again, which settles the shared folder's APK folders and finds the installed apps the library has
    // no entry of (gStray); each added; then the list once more, which takes them as Megler's own installs.
    AppShell* shellPointer = &shell;
    askList(shell, [shellPointer, tell] {
        auto added = std::make_shared<unsigned>(0);
        auto stray = std::make_shared<unsigned>(0);
        shellPointer->runInBackground(
            [added, stray] {
                std::vector<sharedApks::Known> apps;
                {
                    std::lock_guard<std::mutex> lock(gMutex);
                    apps = gStray;
                }
                *stray = unsigned(apps.size());
                for (const auto& known : apps)
                    if (addToLibrary(known)) ++*added;
                {
                    std::lock_guard<std::mutex> lock(gMutex);
                    gStray.clear();
                    gGeneration++;
                }
                shellLog::write(format("separate apps: the rescan added %u of the %u installed apps the library had no entry of", *added, *stray));
            },
            [shellPointer, tell, added, stray] {
                refresh(*shellPointer);
                if (!tell) return;
                const std::string title = t("separate.rescanned.title");
                if (!listProblem().empty())
                    shellPointer->alert(title, t("library.noList", {{"why", listProblem()}}));
                else if (*added)
                    shellPointer->alert(title, plural("separate.rescanned.added", *added));
                else if (*stray)
                    shellPointer->alert(title, t("separate.rescanned.failed"));
                else
                    shellPointer->alert(title, t("separate.rescanned.none"));
            });
    });
}

} // namespace megler::app::ui::separateApps
