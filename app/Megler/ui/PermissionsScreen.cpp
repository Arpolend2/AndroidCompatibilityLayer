// An app's permissions, as Android 11 and later's App info > Permissions has them (player/PermissionHost.h): each dangerous
// group its manifest asks for, in the list of what the app may have -- Allowed, Ask every time (where there is any), Not
// allowed -- and a tap on one gives its choices: Allow, Ask every time, Don't allow. Every group may be refused, those Megler
// has nothing behind too, and the location, the camera and the microphone by Megler's own no over Windows' consent; a yes
// of Megler's leaves them to Windows, whose answer is said where it is known (in the app's own package: Megler's process is
// another package, whose consent is not the app's) with the way to Windows' privacy settings. Then Google Play services' own
// use of the location (one answer for every app), and the other permissions the manifest asks for, read only, as Android's
// "All permissions" lists what it grants with the install.
//
// Reached from the app's page in Megler (Permissions), from its App Settings, and in the app's own package from its
// Settings (the player's menu), where it opens in place of them and Back goes back to them.
#include "pch.h"

#include "library/Library.h"
#include "player/PermissionHost.h"
#include "shell/AppPackage.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "shell/Text.h"
#include "ui/AppShell.h"
#include "ui/Theme.h"

#include "megler.h"

#include <cstring>

namespace megler::app::ui {

using i18n::t;
using namespace winrt;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;

namespace {

/* Android's words for the permissions it grants with the install (the platform's permlab strings, and its Special app access
   for those it grants there), by the permission's name after "android.permission.". */
const struct {
    const char* name; // its label: the text permission.normal.<name>
    bool special;
} kNormal[] = {
    {"INTERNET", false},
    {"ACCESS_NETWORK_STATE", false},
    {"ACCESS_WIFI_STATE", false},
    {"CHANGE_WIFI_STATE", false},
    {"CHANGE_NETWORK_STATE", false},
    {"CHANGE_WIFI_MULTICAST_STATE", false},
    {"BLUETOOTH", false},
    {"BLUETOOTH_ADMIN", false},
    {"NFC", false},
    {"VIBRATE", false},
    {"WAKE_LOCK", false},
    {"RECEIVE_BOOT_COMPLETED", false},
    {"FOREGROUND_SERVICE", false},
    {"FOREGROUND_SERVICE_DATA_SYNC", false},
    {"FOREGROUND_SERVICE_MEDIA_PLAYBACK", false},
    {"FOREGROUND_SERVICE_LOCATION", false},
    {"FOREGROUND_SERVICE_MICROPHONE", false},
    {"FOREGROUND_SERVICE_CAMERA", false},
    {"FOREGROUND_SERVICE_PHONE_CALL", false},
    {"FOREGROUND_SERVICE_REMOTE_MESSAGING", false},
    {"FOREGROUND_SERVICE_SPECIAL_USE", false},
    {"USE_BIOMETRIC", false},
    {"USE_FINGERPRINT", false},
    {"MODIFY_AUDIO_SETTINGS", false},
    {"GET_PACKAGE_SIZE", false},
    {"EXPAND_STATUS_BAR", false},
    {"SET_WALLPAPER", false},
    {"SET_ALARM", false},
    {"KILL_BACKGROUND_PROCESSES", false},
    {"READ_SYNC_SETTINGS", false},
    {"WRITE_SYNC_SETTINGS", false},
    {"READ_SYNC_STATS", false},
    {"AUTHENTICATE_ACCOUNTS", false},
    {"MANAGE_ACCOUNTS", false},
    {"USE_CREDENTIALS", false},
    {"DISABLE_KEYGUARD", false},
    {"REORDER_TASKS", false},
    {"TRANSMIT_IR", false},
    {"FLASHLIGHT", false},
    {"QUERY_ALL_PACKAGES", false},
    {"REQUEST_DELETE_PACKAGES", false},
    {"REQUEST_IGNORE_BATTERY_OPTIMIZATIONS", false},
    {"USE_FULL_SCREEN_INTENT", false},
    {"ACCESS_NOTIFICATION_POLICY", false},
    {"READ_PROFILE", false},
    {"BROADCAST_STICKY", false},
    {"SYSTEM_ALERT_WINDOW", true},
    {"REQUEST_INSTALL_PACKAGES", true},
    {"MANAGE_EXTERNAL_STORAGE", true},
    {"WRITE_SETTINGS", true},
    {"SCHEDULE_EXACT_ALARM", true},
    {"USE_EXACT_ALARM", true},
    {"PACKAGE_USAGE_STATS", true},
    {"MANAGE_MEDIA", true},
    {"BIND_NOTIFICATION_LISTENER_SERVICE", true},
    {"BIND_ACCESSIBILITY_SERVICE", true},
    {"BIND_DEVICE_ADMIN", true},
};

/* Others' permissions that apps often ask for, by their whole name. */
const char* const kOthers[] = { // each one's label: the text permission.other.<name>
    "com.google.android.c2dm.permission.RECEIVE",
    "com.google.android.gms.permission.AD_ID",
    "com.google.android.finsky.permission.BIND_GET_INSTALL_REFERRER_SERVICE",
    "com.android.vending.BILLING",
    "com.android.vending.CHECK_LICENSE",
    "com.google.android.providers.gsf.permission.READ_GSERVICES",
    "com.android.launcher.permission.INSTALL_SHORTCUT",
    "com.android.launcher.permission.UNINSTALL_SHORTCUT",
};

/// The app's entry in the library, by its Android package.
std::optional<ApkEntry> entryOf(const std::string& package) {
    for (const auto& e : Library::instance().entries())
        if (e.report.package == package) return e;
    return std::nullopt;
}

/// Whether the app has its dangerous permissions with its install, as megler.Permissions decides it: an app for Android 5.1
/// or older (or of no target), and Google's own packages.
bool withInstall(const ApkReport& r) {
    return r.targetSdk < 23 || r.package == "com.google.android.gms" || r.package == "com.android.vending" ||
           r.package == "com.google.android.gsf";
}

enum class List { allowed, everyTime, notAllowed };

/// One group as things stand: which list it is in, the line under its title, and which choice is marked.
struct Standing {
    List list = List::allowed;
    std::string said;
    int chosen = -1; // 0 Allow, 1 Ask every time, 2 Don't allow (an app with its permissions with its install: 0 Allow, 1 Don't allow)
};

/// What Windows says of a group it decides, where it can be known: in the app's own package. `known` false in Megler's.
struct WindowsWord {
    bool known = false;
    int state = MEGLER_PERMISSION_UNDECIDED;
    std::string said;
};

Standing standing(const permissionHost::Group& g, const ApkReport& r, const std::string& package, bool own, const WindowsWord& w) {
    using namespace permissionHost;
    Standing s;
    const int kept = permissionHost::kept(package, g.name);
    const bool refused = kept == MEGLER_PERMISSION_DENIED || kept == MEGLER_PERMISSION_DENIED_FIXED;
    if (withInstall(r)) {
        s.list = refused ? List::notAllowed : List::allowed;
        s.chosen = refused ? 1 : 0;
        s.said = refused ? t("permissions.notAllowed") : t("permissions.withInstall");
        if (!refused && g.decider == Decider::windows) s.said += "; " + (w.known ? w.said : t("permissions.windowsDecides"));
        return s;
    }
    if (kept == EVERY_TIME) {
        s.list = List::everyTime;
        s.chosen = 1;
        s.said = t("permissions.everyTime.detail");
        if (own) {
            const int run = thisRun(package, g.name);
            if (run == MEGLER_PERMISSION_GRANTED) s.said += ": " + t("permissions.allowedThisTime");
            else if (run == MEGLER_PERMISSION_DENIED || run == MEGLER_PERMISSION_DENIED_FIXED) s.said += ": " + t("permissions.notAllowedThisTime");
        }
        return s;
    }
    if (refused) {
        s.list = List::notAllowed;
        s.chosen = 2;
        s.said = t(kept == MEGLER_PERMISSION_DENIED ? "permissions.notAllowed.mayAsk" : "permissions.notAllowed.notAsked");
        if (g.decider == Decider::windows) s.said += ", " + t("permissions.whateverWindows");
        return s;
    }
    s.chosen = 0;
    switch (g.decider) {
    case Decider::windows:
        if (!w.known) {
            s.said = t("permissions.windowsDecides.known");
        } else {
            s.list = w.state == MEGLER_PERMISSION_GRANTED ? List::allowed : List::notAllowed;
            s.said = w.said;
        }
        break;
    case Decider::none: s.said = t("permissions.allowed"); break;
    case Decider::megler:
        if (kept == MEGLER_PERMISSION_GRANTED) {
            s.said = t("permissions.allowed");
        } else if (const int elsewhere = g.name == "location_accuracy" ? locationAccuracyElsewhere() : MEGLER_PERMISSION_UNDECIDED;
                   elsewhere != MEGLER_PERMISSION_UNDECIDED) {
            // Google's setting, one for every app, as another app's answer left it: the app goes by it (megler.LocationAccuracy)
            // and is not asked.
            const bool on = elsewhere == MEGLER_PERMISSION_GRANTED;
            s.list = on ? List::allowed : List::notAllowed;
            s.chosen = on ? 0 : 2;
            s.said = t(on ? "permissions.elsewhere.allowed" : "permissions.elsewhere.notAllowed");
        } else {
            s.list = List::notAllowed;
            s.chosen = -1;
            s.said = t("permissions.notAskedYet");
        }
        break;
    }
    return s;
}

/// "Display over other apps (special app access)" for android.permission.SYSTEM_ALERT_WINDOW; the name for one not known.
std::string labelOf(const std::string& permission, const std::string& package) {
    const std::string android = "android.permission.";
    if (permission.compare(0, android.size(), android) == 0) {
        const std::string name = permission.substr(android.size());
        for (const auto& n : kNormal)
            if (name == n.name) return t(std::string("permission.normal.") + n.name) + (n.special ? " " + t("permissions.special") : "");
        return name;
    }
    for (const char* o : kOthers)
        if (permission == o) return t(std::string("permission.other.") + o);
    if (!package.empty() && permission.compare(0, package.size() + 1, package + ".") == 0)
        return t("permissions.appsOwn", {{"name", permission.substr(package.size() + 1)}});
    return permission;
}

class PermissionsBody final : public SettingsView, public std::enable_shared_from_this<PermissionsBody> {
public:
    PermissionsBody(AppShell& shell, SettingsScope scope) : shell_(shell), scope_(std::move(scope)) {}

    UIElement view() override {
        if (!host_) {
            host_ = ContentControl();
            host_.HorizontalContentAlignment(HorizontalAlignment::Stretch);
            rebuild();
        }
        return host_;
    }

    void refresh() override {
        // In the app's own package what Windows says is read again every two seconds: the user may come back from its
        // privacy settings with another answer.
        if (!host_ || !scope_.own || ++ticks_ % 8 != 0) return;
        if (windowsWords() != windowsSeen_) rebuild();
    }

private:
    /// What Windows says of each of the groups it decides that the app asks for, in one line (to see a change).
    std::string windowsWords() {
        std::string all;
        if (!scope_.own) return all;
        const auto entry = entryOf(scope_.package);
        if (!entry) return all;
        for (const auto& g : permissionHost::groupsOf(entry->report))
            if (g.decider == permissionHost::Decider::windows) all += g.name + "=" + permissionHost::windowsSaid(g.name) + ";";
        return all;
    }

    WindowsWord windowsOf(const permissionHost::Group& g) {
        WindowsWord w;
        if (!scope_.own || g.decider != permissionHost::Decider::windows) return w;
        w.known = true;
        w.state = permissionHost::windows(g.name);
        w.said = permissionHost::windowsSaid(g.name);
        return w;
    }

    std::string label() const { return scope_.label.empty() ? scope_.package : scope_.label; }

    UIElement groupRow(const permissionHost::Group& g, const Standing& s) {
        return button(listItem(g.title, s.said, g.icon), [this, g] { change(g); }, ButtonKind::plain, g.title);
    }

    /// A group's choices: Allow, Ask every time, Don't allow (for an app with its permissions with its install: Allow, Don't
    /// allow), and for one Windows decides, what Windows says and its privacy settings.
    void change(const permissionHost::Group& g) {
        using namespace permissionHost;
        const auto entry = entryOf(scope_.package);
        if (!entry) return;
        const ApkReport& r = entry->report;
        const WindowsWord w = windowsOf(g);
        const Standing s = standing(g, r, scope_.package, scope_.own, w);
        const bool install = withInstall(r);
        AppShell::DialogSpec spec;
        spec.title = t("permissions.dialog.title", {{"group", g.title}});
        spec.message = explanationOf(g.name);
        if (g.decider == Decider::windows)
            spec.message += " " + t("permissions.dialog.windows", {{"said", w.known ? w.said : t("permissions.dialog.windowsUnknown")}});
        if (install) spec.message += " " + t("permissions.withInstall.note");
        spec.message += " " + t("permissions.appliesNext");
        const std::string allowLine = t(g.decider == Decider::windows ? "permissions.allow.windows" : g.decider == Decider::none ? "permissions.allow.none" : "permissions.allow.megler");
        spec.choices.push_back({t("permissions.allow"), allowLine});
        if (!install) spec.choices.push_back({t("permissions.everyTime"), t("permissions.everyTime.detail")});
        spec.choices.push_back({t("permissions.deny"), t("permissions.deny.detail")});
        spec.chosen = s.chosen;
        if (g.decider == Decider::windows) spec.buttons.push_back(t("permissions.windowsSettings"));
        spec.buttons.push_back(t("common.cancel"));
        const size_t buttons = spec.buttons.size();
        const std::wstring page = windowsSettingsPage(g.name);
        const std::weak_ptr<PermissionsBody> weak = weak_from_this();
        const std::string package = scope_.package, name = g.name;
        const Decider decider = g.decider;
        shell_.dialog(std::move(spec), [weak, package, name, decider, install, buttons, page](int button, std::string) {
            auto self = weak.lock();
            if (!self || button < 0) return;
            if (size_t(button) < buttons) {
                if (decider == Decider::windows && button == 0) winrt::Windows::System::Launcher::LaunchUriAsync(winrt::Windows::Foundation::Uri(page));
                return;
            }
            int choice = button - int(buttons);
            if (install && choice == 1) choice = 2;
            // Allow: Megler's yes where it asks itself; elsewhere nothing kept, the group decided as by default again.
            const int state = choice == 0 ? (decider == Decider::megler ? MEGLER_PERMISSION_GRANTED : MEGLER_PERMISSION_UNDECIDED)
                              : choice == 1 ? EVERY_TIME
                                            : MEGLER_PERMISSION_DENIED_FIXED;
            keep(package, name, state);
            shellLog::write("permissions: " + package + "'s " + name + " set in its App Permissions: " +
                            (choice == 0 ? "allowed" : choice == 1 ? "ask every time" : "not allowed"));
            self->rebuild();
        });
    }

    /// Google Play services' own use of the location, one answer for every app (permissionHost::gmsLocation).
    void changeGmsLocation() {
        const int state = permissionHost::gmsLocation();
        AppShell::DialogSpec spec;
        spec.title = t("settings.gmsLocation");
        spec.message = t("permissions.gms.message");
        spec.choices = {{t("permissions.allow"), t("settings.gmsLocation.allow.detail")},
                        {t("permissions.deny"), t("settings.gmsLocation.deny.detail")},
                        {t("settings.gmsLocation.ask"), t("permissions.gms.ask.detail")}};
        spec.chosen = state == MEGLER_PERMISSION_GRANTED ? 0 : state == MEGLER_PERMISSION_DENIED_FIXED ? 1 : 2;
        spec.buttons = {t("common.cancel")};
        const std::weak_ptr<PermissionsBody> weak = weak_from_this();
        shell_.dialog(std::move(spec), [weak](int button, std::string) {
            auto self = weak.lock();
            if (!self || button < 1) return;
            const int choice = button - 1;
            permissionHost::keepGmsLocation(choice == 0 ? MEGLER_PERMISSION_GRANTED : choice == 1 ? MEGLER_PERMISSION_DENIED_FIXED : MEGLER_PERMISSION_UNDECIDED);
            self->rebuild();
        });
    }

    void rebuild() {
        if (!host_) return;
        const auto& p = palette();
        auto column = vstack(0);
        column.Padding(ThicknessHelper::FromLengths(16, 0, 16, 24));
        const auto entry = entryOf(scope_.package);
        if (!entry || !entry->report.permissionsKnown) {
            add(column, listSection(t("app.permissions"), {listItem(t("settings.permissions.unknown"), t("settings.permissions.unknown.detail"))}));
            host_.Content(column);
            return;
        }
        const ApkReport& r = entry->report;
        windowsSeen_ = windowsWords();

        std::string about = t("permissions.intro", {{"app", label()}});
        if (withInstall(r)) about += " " + t("permissions.withInstall.note");
        auto intro = text(about, font::bodyMedium, weightNormal(), p.onSurfaceVariant);
        intro.TextWrapping(TextWrapping::Wrap);
        intro.Margin(ThicknessHelper::FromLengths(0, 8, 0, 0));
        add(column, intro);

        std::vector<UIElement> allowed, everyTime, notAllowed;
        for (const auto& g : permissionHost::groupsOf(r)) {
            const Standing s = standing(g, r, scope_.package, scope_.own, windowsOf(g));
            (s.list == List::allowed ? allowed : s.list == List::everyTime ? everyTime : notAllowed).push_back(groupRow(g, s));
        }
        if (allowed.empty() && everyTime.empty() && notAllowed.empty()) {
            add(column, listSection(t("app.permissions"), {listItem(t("settings.always.none"), t("permissions.none.detail"))}));
        } else {
            if (allowed.empty()) allowed.push_back(listItem(t("permissions.noneAllowed"), ""));
            add(column, listSection(t("permissions.list.allowed"), allowed));
            if (!everyTime.empty()) add(column, listSection(t("permissions.everyTime"), everyTime));
            if (notAllowed.empty()) notAllowed.push_back(listItem(t("permissions.noneDenied"), ""));
            add(column, listSection(t("permissions.list.notAllowed"), notAllowed));
        }

        // Google Play services in the app's process: a Java app's.
        if (r.engine == "java") {
            const int gms = permissionHost::gmsLocation();
            const std::string said = t(gms == MEGLER_PERMISSION_GRANTED        ? "permissions.gms.allowed"
                                       : gms == MEGLER_PERMISSION_DENIED_FIXED ? "permissions.gms.notAllowed"
                                                                               : "permissions.gms.notAsked");
            add(column, listSection(t("settings.services.google"), {button(listItem(t("permissions.gms.row"), said, glyphs::place), [this] { changeGmsLocation(); },
                                                                           ButtonKind::plain, t("permissions.gms.row"))},
                                    t("permissions.gms.footer")));
        }

        // Every other permission the manifest asks for: granted with the install, as Android grants them.
        std::vector<UIElement> others;
        for (const auto& permission : r.permissions) {
            if (!r.asks(permission) || !permissionHost::groupOfPermission(permission).empty()) continue;
            others.push_back(listItem(labelOf(permission, r.package), permission));
        }
        if (!others.empty())
            add(column, listSection(t("permissions.all"), others, t("permissions.all.footer")));

        auto footer = text(t("permissions.footer", {{"capabilities", appPackage::describeCapabilities(r.capabilities())}}),
                           font::bodySmall, weightNormal(), p.onSurfaceVariant);
        footer.TextWrapping(TextWrapping::Wrap);
        footer.Margin(ThicknessHelper::FromLengths(0, 16, 0, 0));
        add(column, footer);
        host_.Content(column);
    }

    AppShell& shell_;
    SettingsScope scope_;
    ContentControl host_{nullptr};
    std::string windowsSeen_;
    int ticks_ = 0;
};

class PermissionsScreen final : public Page {
public:
    PermissionsScreen(AppShell& shell, SettingsScope scope) : Page(shell), body_(makePermissionsView(shell, std::move(scope))) {}

    std::string title() override { return t("permissions.title"); }

    UIElement view() override {
        if (!view_) view_ = scrollingPage(body_->view());
        return view_;
    }

    void refresh() override { body_->refresh(); }

private:
    std::shared_ptr<SettingsView> body_;
    UIElement view_{nullptr};
};

} // namespace

std::shared_ptr<SettingsView> makePermissionsView(AppShell& shell, SettingsScope scope) {
    return std::make_shared<PermissionsBody>(shell, std::move(scope));
}

std::shared_ptr<Page> makePermissionsScreen(AppShell& shell, std::string package, std::string label) {
    return std::make_shared<PermissionsScreen>(shell, SettingsScope{std::move(package), std::move(label), false});
}

std::string permissionsSummary(const std::string& package, bool own) {
    const auto entry = entryOf(package);
    if (!entry || !entry->report.permissionsKnown) return t("permissions.summary.unknown");
    std::string allowed, refused;
    for (const auto& g : permissionHost::groupsOf(entry->report)) {
        WindowsWord w;
        if (own && g.decider == permissionHost::Decider::windows) {
            w.known = true;
            w.state = permissionHost::windows(g.name);
            w.said = permissionHost::windowsSaid(g.name);
        }
        const Standing s = standing(g, entry->report, package, own, w);
        std::string& to = s.list == List::allowed ? allowed : refused;
        to += (to.empty() ? "" : ", ") + g.title;
    }
    if (allowed.empty() && refused.empty()) return t("permissions.summary.none");
    return (allowed.empty() ? t("permissions.summary.noneAllowed") : t("permissions.summary.allowed", {{"groups", allowed}})) +
           (refused.empty() ? std::string() : "; " + t("permissions.summary.refused", {{"groups", refused}}));
}

} // namespace megler::app::ui
