#include "pch.h"

#include "ui/GooglePlay.h"

#include "library/Library.h"
#include "shell/AppPackage.h"
#include "shell/BundledApks.h"
#include "shell/Files.h"
#include "shell/Platform.h"
#include "shell/Settings.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "shell/Text.h"
#include "ui/AppShell.h"
#include "ui/SeparateApps.h"

#include <memory>
#include <optional>

namespace megler::app::ui::googlePlay {

namespace {

constexpr const char* gmsPackage = "com.google.android.gms";
constexpr const char* storePackage = "com.android.vending";

struct Bundled {
    const char* package;
    const wchar_t* file;      // in the package's bitgapps folder, and the library's copy is bitgapps-<file>
    ULONGLONG installAsked;   // when an install of it was last asked for (GetTickCount64), 0 never
    ULONGLONG restoreAsked;   // when its copy was last put back in the library
};
Bundled gBundled[] = {{gmsPackage, L"PrebuiltGmsCore.apk", 0, 0}, {storePackage, L"Phonesky.apk", 0, 0}};

/// A failed install, or a copy that could not be made, is tried again after this long.
constexpr ULONGLONG retryMs = 60000;

bool gAsking = false;   // the question is up
bool gCopying = false;  // a copy of the bundle's is being put in the library

std::wstring bundleFile(const wchar_t* name) { return platform::installDirectory() + L"\\bitgapps\\" + name; }

/// Google's own (the registered app, else the list of the apps' packages says its package is installed), or Google Play Store.
bool installed(const std::string& package) {
    if (package == gmsPackage && appPackage::hasGoogleServices()) return true;
    return separateApps::status(package).installed == separateApps::Installed::yes;
}

/// Whether the last install of it was refused because Windows does not trust the certificate of Megler's apps' packages
/// (CERT_E_UNTRUSTEDROOT, ui/SeparateApps.cpp).
bool untrusted(const separateApps::Status& s) { return s.step.find("0x800b0109") != std::string::npos; }

/// The library's entry of Google's own Google Play services (not microG's) or of Google Play Store.
std::optional<ApkEntry> entryOf(const std::string& package) {
    for (const ApkEntry& e : Library::instance().entries())
        if (e.report.package == package && !(package == gmsPackage && e.report.microg)) return e;
    return std::nullopt;
}

/// The phone's memory, for the question's word on Google Play Store's speed; 0 when Windows does not say.
uint64_t phoneMemory() {
    MEMORYSTATUSEX status = {};
    status.dwLength = sizeof(status);
    return GlobalMemoryStatusEx(&status) ? status.ullTotalPhys : 0;
}

void answer(bool wanted) {
    settings::setMegler(settings::googlePlay, wanted ? "yes" : "no");
    // Not wanted: every app with microG (Settings can't choose Google's own until it is installed). Wanted: Google's own.
    settings::setMegler(settings::googleServices, wanted ? "google" : "microg");
    shellLog::write(wanted ? "google play: wanted at the first start: Megler installs its Google Play services and Google Play Store"
                           : "google play: not wanted at the first start: apps run with microG");
}

void ask(AppShell& shell) {
    gAsking = true;
    const uint64_t memory = phoneMemory();
    // (Windows keeps some of a phone's memory for itself: a phone of 1 GB says a little less.)
    const bool littleMemory = memory && memory <= (uint64_t(1280) << 20);
    AppShell::DialogSpec spec;
    spec.title = i18n::t("googlePlay.title");
    spec.message = i18n::t("googlePlay.message") +
                   // (A phone's memory alone: desktop Windows has gigabytes for it.)
                   (platform::isMobile() ? "\n\n" + i18n::t("googlePlay.slow") : std::string()) +
                   (littleMemory ? " " + i18n::t("googlePlay.memory", {{"size", formattedByteCount(memory)}}) : std::string());
    spec.buttons = {i18n::t("googlePlay.microg"), i18n::t("googlePlay.install")};
    std::weak_ptr<AppShell> weak = shell.weak_from_this();
    shell.dialog(std::move(spec), [weak](int button, std::string) {
        gAsking = false;
        // Dismissed (Back, a tap beside it): asked again at the next poll.
        if (button < 0) return;
        answer(button == 1);
        if (auto self = weak.lock()) self->refreshChrome();
    });
}

/// The bundle's copy put in the library again, on a worker thread: it had gone from there (removed, or lost to an update).
void restore(AppShell& shell, Bundled& b) {
    if (gCopying || bundledApks::copying() || !files::exists(bundleFile(b.file))) return;
    const ULONGLONG now = GetTickCount64();
    if (b.restoreAsked && now - b.restoreAsked < retryMs) return;
    b.restoreAsked = now;
    gCopying = true;
    const std::string id = "bitgapps-" + narrow(b.file);
    const std::wstring source = bundleFile(b.file), target = Library::instance().directory() + L"\\" + widen(id);
    auto copied = std::make_shared<bool>(false);
    shell.runInBackground(
        [source, target, copied, what = std::string(strcmp(b.package, gmsPackage) ? "Google Play Store" : "Google Play services")] {
            *copied = bundledApks::copy(source, target, what);
        },
        [id, copied] {
            gCopying = false;
            if (!*copied) {
                shellLog::write("google play: " + id + " could not be put back in the library from Megler's package");
                return;
            }
            shellLog::write("google play: " + id + " was not in the library: put back from Megler's package");
            Library::instance().added(id);
        });
}

/// Once Google Play is wanted: what of it is not installed, installed (Google Play services first), when Windows has listed
/// the phone's apps and nothing else is being installed.
void ensureInstalled(AppShell& shell) {
    const bool listed = separateApps::list() == separateApps::List::ready && separateApps::listProblem().empty();
    if ((installed(gmsPackage) && installed(storePackage)) || !listed) return;
    // (Nor while the library's copies of the package's APKs are being made after the start: they are its entries to be.)
    if (!separateApps::working().empty() || gCopying || bundledApks::copying()) return;
    // Nor once the question where Megler's apps are kept (separateApps::requirePlace, which this install asks first where
    // Windows has more than one package volume) was put off: asked every minute, it would come back every minute. An
    // install by hand, or Settings' Apps' Storage, answers it, and this goes on.
    if (separateApps::placePutOff()) return;
    for (Bundled& b : gBundled) {
        if (installed(b.package)) continue;
        const auto entry = entryOf(b.package);
        if (!entry) {
            restore(shell, b);
            return;
        }
        if (!entry->analysed || !entry->report.ready()) return;
        const separateApps::Status s = separateApps::status(b.package);
        if (s.queued || s.installed != separateApps::Installed::no) return;
        // Refused for the certificate Megler signs apps' packages with, which Windows trusts only once the user has installed
        // it for the machine (desktop Windows; a phone in Developer mode installs developer packages without it): not made
        // and refused again every minute, but once the user installs it from the Library (pending() says how), which tries again.
        // Likewise refused for access: Megler has not got packageManagement until the phone's interop unlock is complete and
        // Megler is started again, and each try would copy Google Play services' APK to the shared folder anew to have its
        // package refused at once.
        if (untrusted(s) || s.accessDenied) return;
        const ULONGLONG now = GetTickCount64();
        if (b.installAsked && now - b.installAsked < retryMs) return;
        b.installAsked = now;
        shellLog::write("google play: installing " + entry->title() + ", Google Play being wanted");
        separateApps::install(shell, entry->id);
        return;
    }
}

} // namespace

Choice choice() {
    const std::string answered = settings::megler(settings::googlePlay).value_or("");
    return answered == "yes" ? Choice::wanted : answered == "no" ? Choice::notWanted : Choice::unasked;
}

bool bundled() {
    static const bool has = files::exists(bundleFile(gBundled[0].file)) && files::exists(bundleFile(gBundled[1].file));
    return has;
}

void tick(AppShell& shell) {
    // (Not while Megler installs its own update: it closes in a moment, and the next one asks.)
    if (appPackage::isSingleApp() || !bundled() || appPackage::selfUpdating()) return;
    switch (choice()) {
    case Choice::unasked:
        if (!gAsking && !shell.dialogShown()) ask(shell);
        break;
    case Choice::wanted:
        ensureInstalled(shell);
        break;
    case Choice::notWanted:
        break;
    }
}

std::string pending() {
    if (appPackage::isSingleApp() || !bundled() || choice() != Choice::wanted) return {};
    if (installed(gmsPackage) && installed(storePackage)) return {};
    for (const Bundled& b : gBundled)
        if (!installed(b.package) && untrusted(separateApps::status(b.package)))
            return i18n::t("googlePlay.pending.untrusted");
    // (Why and what to do is the Library's card above this, said once for all the apps: separateApps::installsRefused.)
    for (const Bundled& b : gBundled)
        if (!installed(b.package) && separateApps::status(b.package).accessDenied)
            return i18n::t("googlePlay.pending.accessDenied");
    if (separateApps::placePutOff())
        return i18n::t("googlePlay.pending.place");
    return i18n::t("googlePlay.pending");
}

bool googleServicesChoosable() { return appPackage::hasGoogleServices(); }

} // namespace megler::app::ui::googlePlay
