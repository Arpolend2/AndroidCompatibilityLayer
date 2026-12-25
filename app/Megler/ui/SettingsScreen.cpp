// Settings: the language of Megler's own screens (shell/Text.h), the size of the surface apps draw to, which OpenGL ES they draw with (Windows 10 Mobile), the language and region and
// where apps are told the phone is, the phone's folders that are in Android's
// storage, the default apps (the browser web links open in, the answers
// "Always" of "Open with", and an app's own links), Megler's theme and its
// screen saver, and what this build and this phone are.
//
// Whose (shell/Settings.h): Megler's, on Megler's Settings tab, which every app
// goes by unless it has its own; or one app's own, on its page in Megler (App
// Settings) and, in the app's own package, from the player's menu -- there
// with the package's folders and what it is too. An app's own has "As in
// Megler" at the top of each choice.
#include "pch.h"

#include "library/DefaultApps.h"
#include "library/Library.h"
#include "player/PermissionHost.h"
#include "player/PhoneState.h"
#include "player/Session.h"
#include "player/StorageHost.h"
#include "shell/AppPackage.h"
#include "shell/Files.h"
#include "shell/Graphics.h"
#include "shell/PicturesDiag.h"
#include "shell/Platform.h"
#include "shell/ScreenSaver.h"
#include "shell/Settings.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "shell/Text.h"
#include "ui/AfterUpdate.h"
#include "ui/AppShell.h"
#include "ui/GooglePlay.h"
#include "ui/Ota.h"
#include "ui/ReportScreen.h"
#include "ui/SeparateApps.h"
#include "ui/SharedFolders.h"
#include "ui/Theme.h"

#include "megler.h"

namespace megler::app::ui {

using i18n::plural;
using i18n::t;
using namespace winrt;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;

namespace {

struct RenderChoice {
    int cap;
    const char* detail; // its key (shell/Text.h)
};

// The longer side of the surface, in pixels (shell/Settings.h).
const RenderChoice renderChoices[] = {
    {960, "settings.render.960"},
    {1280, "settings.render.1280"},
    {1600, "settings.render.1600"},
    {0, "settings.render.native.detail"},
};


int capOf(const std::string& value) {
    char* end = nullptr;
    const long parsed = strtol(value.c_str(), &end, 10);
    return !value.empty() && end && *end == 0 ? int(parsed) : settings::renderCapDefault;
}

std::string capTitle(int cap) {
    return cap ? std::to_string(cap) : t("settings.render.native");
}

class SettingsBody final : public SettingsView, public std::enable_shared_from_this<SettingsBody> {
public:
    SettingsBody(AppShell& shell, SettingsScope scope) : shell_(shell), scope_(std::move(scope)) {}

    UIElement view() override {
        if (!host_) {
            host_ = ContentControl();
            host_.HorizontalContentAlignment(HorizontalAlignment::Stretch);
            rebuild();
        }
        return host_;
    }

    void refresh() override {
        if (sub_) {
            sub_->refresh();
            return;
        }
        if (!host_ || !showsPhone()) return;
        // The phone's folders are looked for while Megler starts: shown once they are known.
        if (!linksShown_ && StorageHost::shared().searched()) rebuild();
        // Updates: Check Now's line is where a newer Megler stands, built again when that changed (GitHub answered, the
        // download began, failed or was stopped). It stayed "Asking GitHub..." until the page was left and opened again.
        if (otaShown_ && ota::summary() != *otaShown_) rebuild();
        // Apps' Storage: built again when what it shows changed (a list came, an app was moved), and what is being moved now.
        if (showsAppsStorage()) {
            if (storageSignature(separateApps::storage()) != storageShown_) {
                rebuild();
            } else if (storageNow_) {
                const std::string now = separateApps::working();
                storageNow_.Text(hs(now));
                setVisible(storageNow_, !now.empty());
            }
        }
        // Memory moves; once a second is plenty.
        if (++ticks_ % 4 != 0 || !memory_) return;
        if (auto value = memory_.Children().GetAt(1).try_as<TextBlock>()) value.Text(hs(platform::memorySummary()));
    }

    /// Shown again (Megler's page of the app's settings, back from its App Permissions): what they come to may have changed.
    void appeared() override {
        if (host_ && forApp() && !sub_) rebuild();
        // (Megler's: the package volumes looked at again, a memory card put in since.)
        if (showsAppsStorage()) separateApps::refresh(shell_);
    }

private:
    bool forApp() const { return !scope_.package.empty(); }
    /// The folders, what this is, its files: Megler's, or an app's own package's.
    bool showsPhone() const { return !forApp() || scope_.own; }

    /// The value of this scope's own file: Megler's, or the app's own (nothing: as in Megler).
    std::optional<std::string> own(const char* key) const { return forApp() ? settings::app(scope_.package, key) : settings::megler(key); }
    std::string meglerOr(const char* key, const std::string& fallback) const { return settings::megler(key).value_or(fallback); }
    void put(const char* key, const std::optional<std::string>& value) {
        if (forApp())
            settings::setApp(scope_.package, key, value);
        else
            settings::setMegler(key, value.value_or(std::string()));
        shellLog::write("settings: " + (forApp() ? scope_.package + "'s " : std::string("Megler's ")) + key +
                        (value ? " = " + *value : std::string(": as in Megler")));
    }
    std::string applies() const {
        return " " + t(forApp() ? "settings.applies.app" : "settings.applies.megler");
    }

    /// A row of a list of choices, as Material's: a radio button at its start (filled in the primary colour when it is the
    /// one chosen), its title, and a line under it.
    Grid choiceRow(const std::string& title, const std::string& detail, bool chosen) {
        const auto& p = palette();
        Grid row;
        ColumnDefinition c0, c1;
        c0.Width(GridLengthHelper::Auto());
        c1.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
        row.ColumnDefinitions().Append(c0);
        row.ColumnDefinitions().Append(c1);
        Grid radio;
        radio.Width(20);
        radio.Height(20);
        radio.VerticalAlignment(VerticalAlignment::Center);
        radio.Margin(ThicknessHelper::FromLengths(2, 0, 18, 0));
        winrt::Windows::UI::Xaml::Shapes::Ellipse ring;
        ring.Stroke(brush(chosen ? p.primary : p.onSurfaceVariant));
        ring.StrokeThickness(2);
        radio.Children().Append(ring);
        if (chosen) {
            winrt::Windows::UI::Xaml::Shapes::Ellipse dot;
            dot.Width(10);
            dot.Height(10);
            dot.Fill(brush(p.primary));
            radio.Children().Append(dot);
        }
        row.Children().Append(radio);
        auto titles = vstack(0);
        titles.VerticalAlignment(VerticalAlignment::Center);
        add(titles, text(title, font::bodyLarge, weightNormal(), p.onSurface));
        auto second = text(detail, font::bodyMedium, weightNormal(), p.onSurfaceVariant);
        second.TextWrapping(TextWrapping::Wrap);
        add(titles, second);
        Grid::SetColumn(titles, 1);
        row.Children().Append(titles);
        row.MinHeight(56);
        row.Padding(ThicknessHelper::FromLengths(16, 8, 24, 8));
        return row;
    }

    /// A choice: chosen when it is, and `choose` then a rebuild when tapped.
    UIElement choice(const std::string& title, const std::string& detail, bool chosen, std::function<void()> choose) {
        return button(choiceRow(title, detail, chosen), [this, choose] {
            choose();
            rebuild();
        }, ButtonKind::plain, title);
    }

    UIElement renderSection() {
        const auto mine = own(settings::renderCap);
        std::vector<UIElement> rows;
        if (forApp()) {
            rows.push_back(choice(t("settings.asInMegler"), capTitle(capOf(meglerOr(settings::renderCap, ""))), !mine,
                                  [this] { put(settings::renderCap, std::nullopt); }));
        }
        const bool set = !forApp() || mine.has_value();
        const int current = capOf(mine.value_or(""));
        for (const RenderChoice& c : renderChoices) {
            const int cap = c.cap;
            rows.push_back(choice(capTitle(c.cap), t(c.detail), set && c.cap == current, [this, cap] { put(settings::renderCap, std::to_string(cap)); }));
        }
        return listSection(t("settings.render"), rows, t("settings.render.footer") + applies());
    }

    /// Which Google Play services an app starts with (Session.cpp): Google's own, or microG's, which takes far less memory.
    UIElement servicesSection() {
        const auto mine = own(settings::googleServices);
        const std::string chosen = mine.value_or(meglerOr(settings::googleServices, ""));
        const bool set = !forApp() || mine.has_value(), microg = appPackage::hasMicroG();
        // Google's own only once it is installed as an app of its own: until then every app runs with microG (Session.cpp),
        // and Google Play not wanted at the first start leaves it so until it is installed by hand (ui/GooglePlay.h).
        const bool google = googlePlay::googleServicesChoosable();
        std::vector<UIElement> rows;
        if (forApp()) {
            rows.push_back(choice(t("settings.asInMegler"), meglerOr(settings::googleServices, "") == "microg" || !google ? "microG" : t("settings.services.google.short"),
                                  !mine, [this] { put(settings::googleServices, std::nullopt); }));
        }
        rows.push_back(choice(t("settings.services.google"),
                              google ? t("settings.services.google.detail") : t("settings.services.google.missing"),
                              set && chosen != "microg" && google, [this, google] {
                                  if (google) put(settings::googleServices, std::string("google"));
                              }));
        rows.push_back(choice("microG", microg ? t("settings.services.microg.detail") : t("settings.services.microg.missing"),
                              set && (chosen == "microg" || !google), [this] { put(settings::googleServices, std::string("microg")); }));
        return listSection(t("settings.services"), rows, t("settings.services.footer") + applies());
    }

    /// What is said of Mesa when it is chosen: it has been tried on one phone's processor only (its row says so too).

    /// Graphics (shell/Graphics.h): ANGLE, or Mesa's freedreno, where Megler's package carries it (Windows 10 Mobile's). Mesa's
    /// DLLs are in an app's own package only while the app goes by it: a change has the package made again, which the
    /// Library marks (Update, Update All) and this says.
    static const char* mesaDriverName() {
        return platform::isXbox() ? "Mesa D3D12" : "Mesa freedreno";
    }

    static std::string mesaTested() {
        return platform::isXbox()
            ? "Mesa D3D12 is experimental on Xbox Series X|S. Frames are copied through the CPU. "
              "If an app fails to draw, select ANGLE and restart Megler."
            : t("settings.graphics.mesaTested");
    }

    UIElement graphicsSection() {
        const std::string fallback = graphics::packageDefault(platform::installDirectory());
        const auto mine = own(settings::gles);
        const bool set = !forApp() || (mine && !mine->empty());
        const std::string meglers = graphics::resolve(std::nullopt, settings::megler(settings::gles), fallback, true);
        const std::string chosen = forApp() ? (set ? graphics::resolve(mine, std::nullopt, fallback, true) : meglers) : meglers;
        auto name = [](const std::string& gles) { return gles == "mesa" ? std::string(mesaDriverName()) : std::string("ANGLE (Direct3D 11)"); };
        std::vector<UIElement> rows;
        if (forApp())
            rows.push_back(choice(t("settings.asInMegler"), name(meglers), !set, [this] { putGraphics(std::nullopt); }));
        rows.push_back(choice("ANGLE (Direct3D 11)", t("settings.graphics.angle.detail"), set && chosen != "mesa",
                              [this] { putGraphics(std::string("angle")); }));
        rows.push_back(choice(platform::isXbox() ? std::string("Mesa D3D12 (experimental)") : t("settings.graphics.mesa"), platform::isXbox() ? mesaTested() : t("settings.graphics.mesa.detail"), set && chosen == "mesa",
                              [this] { putGraphics(std::string("mesa")); }));
        std::string footer = t("settings.graphics.footer") + " ";
        if (!forApp()) {
            footer += t("settings.graphics.footer.megler");
        } else if (!scope_.own) {
            footer += t("settings.graphics.footer.app");
        } else {
            // (This package's own: whether it was made with Mesa's DLLs.)
            const bool here = graphics::hasMesaFiles(platform::installDirectory());
            footer += t(here ? "settings.graphics.footer.withMesa" : "settings.graphics.footer.withoutMesa");
            if (chosen == "mesa" && !here)
                footer += " " + t("settings.graphics.footer.untilMade");
            else if (chosen != "mesa" && here)
                footer += " " + t("settings.graphics.footer.madeSmaller");
            else
                footer += " " + t("settings.applies.app");
        }
        if (platform::isXbox())
            footer += " Restart Megler to change the driver if graphics have already been initialized.";
        return listSection(t("settings.graphics"), rows, footer);
    }

    /// Graphics changed: kept, the Library told (in Megler: it lists the packages again, and marks those to update), and,
    /// where this changes what a package must carry, said.
    void putGraphics(const std::optional<std::string>& value) {
        const std::string fallback = graphics::packageDefault(platform::installDirectory());
        const std::string before = forApp() ? appPackage::glesFor(scope_.package) : graphics::resolve(std::nullopt, settings::megler(settings::gles), fallback, true);
        put(settings::gles, value);
        const std::string after = forApp() ? appPackage::glesFor(scope_.package) : graphics::resolve(std::nullopt, settings::megler(settings::gles), fallback, true);
        if (before == after) return;
        const bool mesa = after == "mesa";
        // (Chosen: said again, under what it takes.)
        const std::string tested = mesa ? "\n\n" + mesaTested() : std::string();
        if (scope_.own) {
            // The app's own package: Megler makes it again (it lists the packages, and finds the app's Graphics changed).
            if (mesa != graphics::hasMesaFiles(platform::installDirectory()))
                shell_.alert(t("settings.graphics.remade.title"),
                             mesa ? t("settings.graphics.remade.addMesa") + tested : t("settings.graphics.remade.dropMesa"));
            else if (mesa)
                shell_.alert(t("settings.graphics.experimental"), mesaTested());
            return;
        }
        separateApps::refresh(shell_);
        if (forApp()) {
            const std::optional<bool> has = separateApps::packageHasMesa(scope_.package);
            const std::string app = scope_.label.empty() ? scope_.package : scope_.label;
            if (has && *has != mesa)
                shell_.alert(t("settings.graphics.updateApp.title"),
                             mesa ? t("settings.graphics.updateApp.addMesa", {{"app", app}}) + tested : t("settings.graphics.updateApp.dropMesa", {{"app", app}}));
            else if (mesa)
                shell_.alert(t("settings.graphics.experimental"), mesaTested());
        } else {
            shell_.alert(t("settings.graphics.updateApps.title"),
                         t(mesa ? "settings.graphics.updateApps.mesa" : "settings.graphics.updateApps.angle") + tested);
        }
    }

    /// What an app does while it is minimized, not closed (player/AudioHost.h): it runs on, its sound output kept, which is
    /// what an app goes by when nothing is chosen; or it rests, suspended by Windows once it has been unheard for ten seconds.
    UIElement backgroundSection() {
        const auto mine = own(settings::background);
        const bool set = !forApp() || mine.has_value(), rests = mine.value_or("") == "rest";
        std::vector<UIElement> rows;
        if (forApp()) {
            rows.push_back(choice(t("settings.asInMegler"), meglerOr(settings::background, "") == "rest" ? t("settings.background.rests.short") : t("settings.background.runs.short"), !mine,
                                  [this] { put(settings::background, std::nullopt); }));
        }
        rows.push_back(choice(t("settings.background.runs"), t("settings.background.runs.detail"), set && !rests,
                              [this] { put(settings::background, std::string("run")); }));
        rows.push_back(choice(t("settings.background.rests"), t("settings.background.rests.detail"), set && rests,
                              [this] { put(settings::background, std::string("rest")); }));
        // (An app's own, changed in its own package, is what its sound host asks about each time round: AudioHost.cpp.)
        return listSection(t("settings.background"), rows,
                           t("settings.background.footer") + (scope_.own ? " " + t("settings.applies.now") : applies()));
    }

    /// The browser web links open in (library/DefaultApps.h, megler.Resolver): Windows' own, or a browser app of the library.
    /// A link goes to it unless an app is verified for its site, or allowed that site's links in its own settings.
    UIElement browserSection() {
        const auto values = defaultApps::read();
        const auto it = values.find("browser");
        const std::string chosen = it != values.end() ? it->second : std::string();
        std::vector<UIElement> rows;
        rows.push_back(choice(t("settings.browser.windows"), t("settings.browser.windows.detail"), chosen.empty() || chosen == "windows",
                              [] { defaultApps::set("browser", std::nullopt); }));
        for (const defaultApps::Browser& b : defaultApps::browsers()) {
            const std::string id = b.id;
            rows.push_back(choice(b.label, id.substr(0, id.find('/')), chosen == id, [id] { defaultApps::set("browser", id); }));
        }
        return listSection(t("settings.browser"), rows, t("settings.browser.footer"));
    }

    /// The answers "Always" of "Open with" (megler.Chooser), each forgotten with a tap, so that "Open with" asks again.
    UIElement alwaysSection() {
        std::vector<UIElement> rows;
        for (const auto& [key, value] : defaultApps::read()) {
            if (key.rfind("always.", 0) != 0) continue;
            const std::string k = key;
            rows.push_back(button(listItem(defaultApps::kindInWords(key.substr(7)), t("settings.always.forget", {{"app", defaultApps::labelOf(value)}})), [this, k] {
                defaultApps::set(k, std::nullopt);
                rebuild();
            }));
        }
        if (rows.empty()) rows.push_back(listItem(t("settings.always.none"), t("settings.always.none.detail")));
        return listSection(t("settings.always"), rows, t("settings.always.footer"));
    }

    /// Which web links the app opens (library/DefaultApps.h: links.<package>), as Android's "Open supported links": those its
    /// sites verify it for, every one of its sites, or none; its sites; and its "Always" answers cleared.
    UIElement linksSection() {
        const auto values = defaultApps::read();
        const std::string key = "links." + scope_.package;
        const auto it = values.find(key);
        const std::string mode = it != values.end() ? it->second : std::string();
        std::vector<UIElement> rows;
        rows.push_back(choice(t("settings.links.verified"), t("settings.links.verified.detail"), mode != "all" && mode != "off",
                              [key] { defaultApps::set(key, std::nullopt); }));
        rows.push_back(choice(t("settings.links.all"), t("settings.links.all.detail"), mode == "all",
                              [key] { defaultApps::set(key, std::string("all")); }));
        rows.push_back(choice(t("settings.links.off"), t("settings.links.off.detail"), mode == "off", [key] { defaultApps::set(key, std::string("off")); }));
        for (const auto& [host, verify] : defaultApps::linkDomains(scope_.package))
            rows.push_back(listItem(host, t(verify ? "settings.links.asksVerify" : "settings.links.notVerified")));
        int always = 0;
        for (const auto& [k, value] : values)
            if (k.rfind("always.", 0) == 0 && value.rfind(scope_.package + "/", 0) == 0) always++;
        if (always > 0) {
            const std::string package = scope_.package;
            rows.push_back(button(listItem(t("settings.links.clearDefaults"), plural("settings.links.clearDefaults.detail", always)), [this, package] {
                defaultApps::clearAlways(package);
                rebuild();
            }));
        }
        return listSection(t("settings.links"), rows, t("settings.links.footer"));
    }


    /// Megler's own updates from GitHub (ui/Ota.h): asked for at start or only when asked, and Check Now with where it stands.
    UIElement updatesSection() {
        std::vector<UIElement> rows;
        const bool atStart = ota::atStart();
        rows.push_back(choice(t("settings.updates.atStart"), t("settings.updates.atStart.detail"), atStart, [] { ota::setAtStart(true); }));
        rows.push_back(choice(t("settings.updates.whenAsked"), t("settings.updates.whenAsked.detail"), !atStart, [] { ota::setAtStart(false); }));
        const std::string summary = ota::summary();
        otaShown_ = summary;
        rows.push_back(button(listItem(t("settings.updates.checkNow"), ota::busy() ? t("settings.updates.howFar", {{"summary", summary}}) : summary, glyphs::refresh), [this] {
            // One being downloaded or installed: its dialog again (which Hide closed), as the Library's card brings it back.
            if (ota::busy()) {
                ota::showProgress(shell_);
                return;
            }
            ota::checkNow();
            rebuild();
        }, ButtonKind::plain, t("settings.updates.checkNow")));
        const std::string suffix = ota::packageSuffix();
        return listSection(t("settings.updates"), rows,
                           (suffix.empty() ? t("settings.updates.footer.none") : t("settings.updates.footer", {{"file", "Megler_<version>_" + suffix + ".appx"}})) +
                               " " + t("settings.updates.footer.checked") +
                               (platform::isXbox() ? std::string() : " " + t("settings.updates.footer.browser")));
    }

    /// After a Megler Update (ui/AfterUpdate.h, shell/AfterUpdate.h): every app made by another Megler updated by itself at the
    /// first start of a new Megler, or only those the testers' list names; and what the list names.
    UIElement afterUpdateSection() {
        using megler::app::afterUpdate::Scope;
        const bool listed = ui::afterUpdate::scope() == Scope::listed;
        std::vector<UIElement> rows;
        rows.push_back(choice(t("settings.afterUpdate.all"), t("settings.afterUpdate.all.detail"), !listed,
                              [this] { put(settings::afterUpdate, std::string(megler::app::afterUpdate::settingAll)); }));
        rows.push_back(choice(t("settings.afterUpdate.listed"), t("settings.afterUpdate.listed.detail", {{"file", megler::app::afterUpdate::listPlace}}), listed,
                              [this] { put(settings::afterUpdate, std::string(megler::app::afterUpdate::settingListed)); }));
        const std::vector<std::string> names = ui::afterUpdate::listed();
        std::string list;
        for (const auto& n : names) list += (list.empty() ? "" : ", ") + n;
        const bool there = picturesDiag::updateList() == picturesDiag::List::read;
        return listSection(t("settings.afterUpdate"), rows,
                           t("settings.afterUpdate.footer") + " " +
                               (!there ? t("settings.afterUpdate.noList", {{"file", megler::app::afterUpdate::listPlace}})
                                       : names.empty() ? t("settings.afterUpdate.emptyList", {{"file", megler::app::afterUpdate::listPlace}})
                                                       : plural("settings.afterUpdate.list", (long long)names.size(), {{"file", megler::app::afterUpdate::listPlace}, {"apps", list}})));
    }

    /// Apps' Storage is Megler's own alone: not an app's settings, nor in an app's own package, nor on an Xbox, where the
    /// console puts the apps.
    bool showsAppsStorage() const {
#if defined(MEGLER_XBOX)
        return false;
#else
        return !forApp() && !appPackage::isSingleApp();
#endif
    }

    /// What the section Apps' Storage shows, to see when it has changed.
    static std::string storageSignature(const separateApps::Storage& st) {
        std::string s = std::string(st.known ? "k" : "u") + (st.storage.ask ? "a" : "-") + (st.storage.chosen ? "c" : "-");
        for (size_t i = 0; i < st.storage.volumes.size(); i++) {
            const appPackage::AppsVolume& v = st.storage.volumes[i];
            s += format("|%d%d%d:%d:%llu", int(v.kept), int(v.megler), int(v.place.offline), i < st.apps.size() ? st.apps[i] : 0,
                        (unsigned long long)(v.freeBytes >> 24));
        }
        return s + format("|%d", st.elsewhere);
    }

    /// Where Megler's apps' packages are kept (ui/SeparateApps.h, appPackage::AppsStorage): one package volume for them all
    /// -- Google Play services and Google Play Store too -- chosen here, or before the first install; choosing another moves
    /// every app there.
    UIElement appsStorageSection() {
        const auto& p = palette();
        const separateApps::Storage st = separateApps::storage();
        storageShown_ = storageSignature(st);
        const bool mobile = platform::isMobile();
        const std::string windowsWay = t(mobile ? "settings.storage.way.phone" : "settings.storage.way.pc");
        std::vector<UIElement> rows;
        if (!st.known) {
            rows.push_back(listItem(t("settings.storage.looking"), t("settings.storage.looking.detail")));
        } else if (st.storage.volumes.empty()) {
            rows.push_back(listItem(t("settings.storage.windows"),
                                    t("settings.storage.windows.detail",
                                      {{"why", st.storage.why.empty() ? std::string() : " (" + st.storage.why + ")"}, {"way", windowsWay}})));
        } else {
            int total = 0;
            for (int n : st.apps) total += n;
            for (size_t i = 0; i < st.storage.volumes.size(); i++) {
                const appPackage::AppsVolume& v = st.storage.volumes[i];
                const int here = i < st.apps.size() ? st.apps[i] : 0;
                std::string detail = !v.freeBytes ? std::string()
                                     : v.totalBytes ? t("settings.storage.freeOf", {{"free", formattedByteCount(v.freeBytes)}, {"total", formattedByteCount(v.totalBytes)}})
                                                    : t("settings.storage.free", {{"free", formattedByteCount(v.freeBytes)}});
                const auto more = [&detail](const std::string& what) { detail += (detail.empty() ? "" : " · ") + what; };
                if (v.place.offline) more(t("settings.storage.notThere"));
                if (v.megler) more(t("settings.storage.meglerHere"));
                if (here) more(plural("settings.storage.apps", here));
                // (None is shown chosen while the question is still to be answered: the next install asks.)
                const bool chosen = v.kept && !st.storage.ask;
                const bool usable = !v.place.offline && !v.place.name.empty();
                const std::string name = narrow(v.place.name), title = v.title;
                const int toMove = total - here;
                rows.push_back(button(choiceRow(title, detail, chosen), [this, usable, chosen, name, title, toMove] {
                    if (!usable) {
                        shell_.alert(t("settings.storage.notThere.title"), t("settings.storage.notThere.message", {{"place", title}}));
                        return;
                    }
                    if (chosen && !toMove) return;
                    chooseAppsVolume(name, title, toMove);
                }, ButtonKind::plain, title));
            }
            if (!st.storage.ask && st.elsewhere > 0)
                rows.push_back(button(listItem(plural("settings.storage.moveHere", st.elsewhere), t("settings.storage.moveHere.detail"), glyphs::folder),
                                      [this] {
                                          separateApps::moveAllToKept(shell_);
                                          rebuild();
                                      },
                                      ButtonKind::plain, t("settings.storage.moveHere.name")));
        }
        // The library made whole again with what is installed: apps moved from another phone with Megler's shared folder (WP
        // Migrate), or installed while Megler had another library, and the APKs put in Pictures\Megler\apks.
        rows.push_back(button(listItem(t("settings.storage.rescan"), t("settings.storage.rescan.detail"), glyphs::refresh),
                              [this] { separateApps::rescanLibrary(shell_); }, ButtonKind::plain, t("settings.storage.rescan")));
        // What is being moved or installed now (refresh keeps it).
        const std::string now = separateApps::working();
        storageNow_ = text(now, font::bodyMedium, weightNormal(), p.primary);
        storageNow_.TextWrapping(TextWrapping::Wrap);
        storageNow_.Margin(ThicknessHelper::FromLengths(16, 8, 24, 8));
        setVisible(storageNow_, !now.empty());
        rows.push_back(storageNow_);
        return listSection(t("settings.storage"), rows,
                           t(mobile ? "settings.storage.footer.phone" : "settings.storage.footer.pc", {{"way", windowsWay}}));
    }

    /// Another volume chosen for the apps (or the one chosen, with apps still elsewhere): asked once more, then kept and
    /// the apps moved (separateApps::keepAppsOn).
    void chooseAppsVolume(const std::string& name, const std::string& title, int toMove) {
        const std::weak_ptr<SettingsBody> weak = weak_from_this();
        const std::string message = toMove ? plural("settings.storage.keep.move", toMove, {{"place", title}}) : t("settings.storage.keep", {{"place", title}});
        shell_.confirm(t("settings.storage.keep.title"),
                       message + " " + t(platform::isMobile() ? "settings.storage.keep.files.phone" : "settings.storage.keep.files"),
                       toMove ? t("settings.storage.keep.moveButton") : t("settings.storage.keep.button"), false, [this, weak, name] {
                           if (!weak.lock()) return;
                           separateApps::keepAppsOn(shell_, name);
                           rebuild();
                       });
    }

    /// The language and region apps are told (player/PhoneState.h): the phone's, English (United States), or another tag.
    UIElement localeSection() {
        const auto mine = own(settings::localeTag);
        auto describe = [](const std::string& tag) { return tag.empty() ? t("settings.locale.phones", {{"locale", phoneState::locale()}}) : tag; };
        std::vector<UIElement> rows;
        if (forApp())
            rows.push_back(choice(t("settings.asInMegler"), describe(meglerOr(settings::localeTag, "")), !mine, [this] { put(settings::localeTag, std::nullopt); }));
        const bool set = !forApp() || mine.has_value();
        const std::string chosen = mine.value_or("");
        const bool other = !chosen.empty() && chosen != "en-US";
        rows.push_back(choice(t("settings.locale.phone"), t("settings.locale.phone.detail", {{"locale", phoneState::locale()}}), set && chosen.empty(),
                              [this] { put(settings::localeTag, std::string()); }));
        rows.push_back(choice("English (United States)", "en-US", set && chosen == "en-US", [this] { put(settings::localeTag, std::string("en-US")); }));
        rows.push_back(button(choiceRow(t("settings.locale.another"), t("settings.tapToChange", {{"value", set && other ? chosen : t("settings.locale.another.example")}}), set && other),
                              [this] { setLocale(); }, ButtonKind::plain, t("settings.locale.another")));
        return listSection(t("settings.locale"), rows, t("settings.locale.footer") + applies());
    }

    /// Another language and region: a BCP 47 tag typed in, checked as the core checks it, kept, and chosen.
    void setLocale() {
        const std::string chosen = own(settings::localeTag).value_or(meglerOr(settings::localeTag, ""));
        AppShell::DialogSpec spec;
        spec.title = t("settings.locale");
        spec.message = t("settings.locale.dialog");
        spec.field = true;
        spec.fieldText = chosen.empty() ? phoneState::locale() : chosen;
        spec.fieldPlaceholder = "de-DE";
        spec.buttons = {t("common.cancel"), t("settings.useThis")};
        const std::weak_ptr<SettingsBody> weak = weak_from_this();
        shell_.dialog(std::move(spec), [this, weak](int button, std::string tag) {
            if (!weak.lock() || button != 1) return;
            while (!tag.empty() && tag.back() == ' ') tag.pop_back();
            while (!tag.empty() && tag.front() == ' ') tag.erase(tag.begin());
            for (char& ch : tag)
                if (ch == '_') ch = '-';
            // As the core takes one (mg_locale_set): letters, digits and hyphens, beginning with a language of two or three letters.
            bool ok = !tag.empty() && tag.size() < 36;
            size_t first = tag.find('-');
            if (first == std::string::npos) first = tag.size();
            for (char ch : tag) ok = ok && (isalnum((unsigned char)ch) || ch == '-');
            ok = ok && first >= 2 && first <= 3;
            for (size_t i = 0; ok && i < first; i++) ok = isalpha((unsigned char)tag[i]) != 0;
            if (ok) put(settings::localeTag, tag);
            rebuild();
            if (!ok) shell_.runOnUiThread([this, weak, tag] {
                if (weak.lock()) shell_.alert(t("settings.locale.bad.title"), t("settings.locale.bad", {{"tag", tag}}));
            });
        });
    }

    /// An app's permissions (player/PermissionHost.h): what they come to, in a row that opens its App Permissions
    /// (ui/PermissionsScreen.cpp) -- a page of its own in Megler, in place of these settings in the app's own package (Back
    /// comes back to them). And what its own package declares to Windows (megler_appx_capabilities).
    UIElement permissionsSection() {
        std::optional<ApkEntry> entry;
        for (const auto& e : Library::instance().entries())
            if (e.report.package == scope_.package) {
                entry = e;
                break;
            }
        std::vector<UIElement> rows;
        if (!entry || !entry->report.permissionsKnown) {
            rows.push_back(listItem(t("settings.permissions.unknown"), t("settings.permissions.unknown.detail")));
            return listSection(t("app.permissions"), rows);
        }
        rows.push_back(button(listItem(t("permissions.title"), permissionsSummary(scope_.package, scope_.own), glyphs::contact), [this] { openPermissions(); },
                              ButtonKind::plain, t("permissions.title")));
        return listSection(t("app.permissions"), rows,
                           t("settings.permissions.footer", {{"capabilities", appPackage::describeCapabilities(entry->report.capabilities())}}));
    }

    /// The app's App Permissions: pushed in Megler; in the app's own package, whose settings are over the app and no page of
    /// the shell's, shown in their place.
    void openPermissions() {
        if (!scope_.own) {
            shell_.push(makePermissionsScreen(shell_, scope_.package, scope_.label));
            return;
        }
        sub_ = makePermissionsView(shell_, scope_);
        // (Made once: the view is in it, and may be the child of no other.)
        subPage_ = vstack(0);
        add(subPage_, button(listItem(t("permissions.title"), t("settings.backToSettings"), glyphs::back), [this] { back(); }, ButtonKind::plain,
                             t("settings.backToSettings")));
        add(subPage_, sub_->view());
        rebuild();
    }

    bool back() override {
        if (!sub_) return false;
        sub_ = nullptr;
        subPage_ = nullptr;
        rebuild();
        return true;
    }

    /// An app's own package: what its files take, as Android's Storage & cache page says it -- the app (its APK), its data and
    /// its cache, measured on a thread of their own the first time the settings are shown -- and Clear Cache, which its next
    /// start carries out (megler_ask_clear_cache). What was measured is kept in the shared folder for its page in Megler,
    /// which cannot read this package's files (appStorageSizes).
    UIElement storageSizesSection() {
        if (!measuring_ && !measured_) measureStorage();
        std::optional<ApkEntry> entry;
        for (const auto& e : Library::instance().entries())
            if (e.report.package == scope_.package) entry = e;
        const std::string measuring = t("settings.sizes.measuring");
        std::vector<UIElement> rows;
        rows.push_back(labeledContent(t("app.title"), entry ? formattedByteCount(entry->size) : std::string("—")));
        rows.push_back(labeledContent(t("settings.sizes.data"), measured_ ? formattedByteCount(sizes_.data) : measuring));
        rows.push_back(labeledContent(t("settings.sizes.cache"), measured_ ? formattedByteCount(sizes_.cache) : measuring));
        const std::string package = scope_.package;
        rows.push_back(button(listItem(t("app.clearCache"), t("settings.sizes.clearCache.detail"), glyphs::trash), [this, package] {
            shell_.confirm(t("settings.sizes.clearCache.title"), t("settings.sizes.clearCache.message"), t("app.clearCache"), false, [this, package] {
                const bool asked = megler_ask_clear_cache(package.c_str());
                shellLog::write("settings: clear the cache of " + package + (asked ? ", asked" : ", could not be asked"));
                shell_.alert(asked ? t("app.clearCache.asked.title") : t("app.clearCache.failed"),
                             asked ? t("settings.sizes.clearCache.asked") : t("app.clear.notWritten"));
            });
        }, ButtonKind::plain, t("app.clearCache")));
        return listSection(t("settings.sizes"), rows, t("settings.sizes.footer"));
    }

    /// The sizes, on a worker thread; then shown, and kept for Megler's page of the app.
    void measureStorage() {
        measuring_ = true;
        const std::string package = scope_.package;
        auto sizes = std::make_shared<AppStorageSizes>();
        const std::weak_ptr<SettingsBody> weak = shared_from_this();
        shell_.runInBackground(
            [package, sizes] {
                const std::wstring pkg = widen(package), shared = appPackage::sharedFolder();
                const std::wstring own = platform::localStateDirectory() + L"\\apps\\" + pkg + L"\\data";
                const std::wstring external = shared.empty() ? std::wstring() : shared + L"\\apps\\" + pkg + L"\\sdcard\\Android\\data\\" + pkg;
                const uint64_t cache = files::treeSize(own + L"\\cache") + files::treeSize(own + L"\\code_cache") +
                                       (external.empty() ? 0 : files::treeSize(external + L"\\cache"));
                const uint64_t all = files::treeSize(own) + (external.empty() ? 0 : files::treeSize(external));
                sizes->cache = cache;
                sizes->data = all > cache ? all - cache : 0;
                sizes->at = localDateTime();
                if (!shared.empty())
                    files::write(shared + L"\\apps\\" + pkg + L"\\storage.txt",
                                 format("data=%llu\r\ncache=%llu\r\nat=%s\r\n", (unsigned long long)sizes->data, (unsigned long long)sizes->cache,
                                        sizes->at.c_str()));
                shellLog::write(format("settings: %s's storage: data %llu bytes, cache %llu bytes", package.c_str(), (unsigned long long)sizes->data,
                                       (unsigned long long)sizes->cache));
            },
            [weak, sizes] {
                auto self = weak.lock();
                if (!self) return;
                self->sizes_ = *sizes;
                self->measured_ = true;
                self->measuring_ = false;
                self->rebuild();
            });
    }

    /// Whether Google Play services' own features may use the location, in every app (player/PermissionHost.h, gmsLocation): asked
    /// the first time they want it, and changed here.
    UIElement gmsLocationSection() {
        const int state = permissionHost::gmsLocation();
        std::vector<UIElement> rows;
        rows.push_back(choice(t("settings.gmsLocation.ask"), t("settings.gmsLocation.ask.detail"), state == MEGLER_PERMISSION_UNDECIDED,
                              [] { permissionHost::keepGmsLocation(MEGLER_PERMISSION_UNDECIDED); }));
        rows.push_back(choice(t("settings.gmsLocation.allow"), t("settings.gmsLocation.allow.detail"),
                              state == MEGLER_PERMISSION_GRANTED, [] { permissionHost::keepGmsLocation(MEGLER_PERMISSION_GRANTED); }));
        rows.push_back(choice(t("settings.gmsLocation.deny"), t("settings.gmsLocation.deny.detail"),
                              state == MEGLER_PERMISSION_DENIED_FIXED, [] { permissionHost::keepGmsLocation(MEGLER_PERMISSION_DENIED_FIXED); }));
        return listSection(t("settings.gmsLocation"), rows, t("settings.gmsLocation.footer"));
    }

    /// Where apps are told the phone is (player/LocationHost.h): the phone's location, or a place set here.
    UIElement locationSection() {
        const auto source = own(settings::locationSource);
        const bool set = !forApp() || source.has_value();
        const bool atPlace = set && source.value_or("phone") == "set";
        auto shown = [](const std::string& place) {
            double latitude = 0, longitude = 0;
            return settings::location::parsePlace(place, latitude, longitude) ? format("%.6f, %.6f", latitude, longitude) : place;
        };
        const std::string meglerPlace = meglerOr(settings::locationPlace, settings::locationPlaceDefault);
        const std::string place = own(settings::locationPlace).value_or(meglerPlace);
        std::vector<UIElement> rows;
        if (forApp()) {
            const bool meglerAtPlace = meglerOr(settings::locationSource, "phone") == "set";
            rows.push_back(choice(t("settings.asInMegler"), meglerAtPlace ? t("settings.location.aPlace", {{"place", shown(meglerPlace)}}) : t("settings.location.phone.short"), !source, [this] {
                put(settings::locationSource, std::nullopt);
                put(settings::locationPlace, std::nullopt);
            }));
        }
        rows.push_back(choice(t("settings.location.phone"), t("settings.location.phone.detail"), set && !atPlace,
                              [this] { put(settings::locationSource, std::string("phone")); }));
        rows.push_back(button(choiceRow(t("settings.location.set"), t("settings.tapToChange", {{"value", shown(place)}}), atPlace), [this] { setPlace(); },
                              ButtonKind::plain, t("settings.location.set")));
        return listSection(t("settings.location"), rows, t("settings.location.footer") + applies());
    }

    /// The place set here: latitude and longitude typed in, checked, kept, and chosen.
    void setPlace() {
        AppShell::DialogSpec spec;
        spec.title = t("settings.location.dialog.title");
        spec.message = t("settings.location.dialog");
        spec.field = true;
        spec.fieldText = own(settings::locationPlace).value_or(meglerOr(settings::locationPlace, settings::locationPlaceDefault));
        spec.fieldPlaceholder = "55.751244, 37.618423";
        spec.buttons = {t("common.cancel"), t("settings.location.use")};
        const std::weak_ptr<SettingsBody> weak = weak_from_this();
        shell_.dialog(std::move(spec), [this, weak](int button, std::string typed) {
            if (!weak.lock() || button != 1) return;
            double latitude = 0, longitude = 0;
            const bool ok = settings::location::parsePlace(typed, latitude, longitude);
            if (ok) {
                put(settings::locationPlace, format("%.6f,%.6f", latitude, longitude));
                put(settings::locationSource, std::string("set"));
            }
            rebuild();
            if (!ok) shell_.runOnUiThread([this, weak, typed] {
                if (weak.lock())
                    shell_.alert(t("settings.location.bad.title"), t("settings.location.bad", {{"typed", typed}}));
            });
        });
    }

    /// Whether apps and Megler are dark (player/PhoneState.h): as Windows' theme is, light, or dark. Megler's own look takes
    /// it at its next start, an app at its next start.
    UIElement themeSection() {
        const std::string chosen = settings::get(settings::appTheme, "");
        std::vector<UIElement> rows;
        const bool darkNow = (phoneState::dark() == true && chosen.empty()) || chosen == "dark";
        rows.push_back(choice(t("settings.theme.windows"), t(darkNow ? "settings.theme.windows.dark" : "settings.theme.windows.light"),
                              chosen.empty(), [this] { settings::set(settings::appTheme, ""); }));
        rows.push_back(choice(t("settings.theme.light"), t("settings.theme.light.detail"), chosen == "light", [this] { settings::set(settings::appTheme, "light"); }));
        rows.push_back(choice(t("settings.theme.dark"), t("settings.theme.dark.detail"), chosen == "dark", [this] { settings::set(settings::appTheme, "dark"); }));
        return listSection(t("settings.theme"), rows, t("settings.theme.footer"));
    }

    /// The language of Megler's own screens (shell/Text.h, settings::uiLanguage): Windows', or one of Megler's languages, each by
    /// its own name. Read once a process: it counts from Megler's next start. Not the apps' (Language and Region).
    UIElement languageSection() {
        const std::string chosen = settings::megler(settings::uiLanguage).value_or("");
        const std::string picked = chosen.empty() || chosen == "system" ? std::string() : i18n::match(chosen);
        const std::string windows = i18n::pick("", i18n::windowsLanguages());
        std::vector<UIElement> rows;
        rows.push_back(choice(t("settings.language.system"), t("settings.language.system.detail", {{"language", i18n::nativeName(windows)}}),
                              picked.empty(), [this] { chooseLanguage(""); }));
        for (const std::string& tag : i18n::languages())
            rows.push_back(choice(i18n::nativeName(tag), tag, picked == tag, [this, tag] { chooseLanguage(tag); }));
        // (In another language than English the header says "Language" in English too: the way back for one who chose a language
        // they cannot read.)
        const std::string header = i18n::language() == "en" ? t("settings.language") : t("settings.language") + " · Language";
        return listSection(header, rows, t("settings.language.footer"));
    }

    void chooseLanguage(const std::string& tag) {
        const std::string before = settings::megler(settings::uiLanguage).value_or("");
        if (before == tag) return;
        put(settings::uiLanguage, tag.empty() ? std::nullopt : std::optional<std::string>(tag));
        const std::string next = i18n::pick(tag, i18n::windowsLanguages());
        shell_.alert(t("settings.language.next.title"), t("settings.language.next", {{"language", i18n::nativeName(next)}}));
    }

    /// Megler's screen saver (ui/ScreenSaver.h): after how long without a touch on its own screens it comes while Megler keeps
    /// the screen on, or never. Megler's alone, which its apps' own packages go by too.
    UIElement screenSaverSection() {
        const int chosen = screenSaver::minutesOf(settings::get(settings::screenSaver, ""));
        std::vector<UIElement> rows;
        for (const int minutes : screenSaver::choices) {
            const std::string title = minutes == 0 ? t("settings.saver.off") : plural("settings.saver.minutes", minutes);
            const std::string detail = minutes == 0 ? t("settings.saver.off.detail")
                                                    : plural(minutes == screenSaver::defaultMinutes ? "settings.saver.after.default" : "settings.saver.after", minutes);
            rows.push_back(choice(title, detail, chosen == minutes, [this, minutes] { put(settings::screenSaver, screenSaver::valueOf(minutes)); }));
        }
        return listSection(t("settings.saver"), rows, t("settings.saver.footer"));
    }

    /// The section "Developer": who makes Megler, the profile, the channel and the donation link (as in gecko-w10m's Settings).
    StackPanel developerSection() {
        const auto& p = palette();
        std::vector<UIElement> rows;
        auto lines = [&](std::string_view title, std::string_view description, wchar_t icon) {
            rows.push_back(listItem(std::string(title), std::string(description), icon));
        };
        auto link = [&](std::string_view title, wchar_t icon, const wchar_t* uri) {
            const std::wstring to = uri;
            rows.push_back(button(listItem(std::string(title), narrow(to), icon),
                                  [to] { winrt::Windows::System::Launcher::LaunchUriAsync(winrt::Windows::Foundation::Uri(to)); },
                                  ButtonKind::plain, title));
        };
        lines(t("settings.developer.by"), t("settings.developer.by.detail"), glyphs::contact);
        link(t("settings.developer.profile"), glyphs::contact, L"https://4pda.to/forum/index.php?showuser=4458524");
        link(t("settings.developer.channel"), glyphs::send, L"https://t.me/cmplog");
        link(t("settings.developer.donate"), glyphs::heart, L"https://pay.cloudtips.ru/p/83821e32");
        lines(t("settings.developer.outside"), t("settings.developer.outside.detail"), glyphs::language);
        return listSection(t("settings.developer"), rows);
    }

    /// The section "Android Storage": every link with where it is, the
    /// added ones with a button to take them out again, and "Add a Folder";
    /// in an app's own package, Megler's folders it has not got.
    StackPanel storageSection() {
        const auto& p = palette();
        StorageHost& storage = StorageHost::shared();
        std::vector<UIElement> rows;
        linksShown_ = storage.searched();
        if (!linksShown_) {
            auto looking = text(t("settings.folders.looking"), font::body, weightNormal(), p.secondaryLabel);
            looking.Margin(ThicknessHelper::FromLengths(16, 11, 16, 11));
            rows.push_back(looking);
        }
        for (const StorageHost::Link& link : storage.links()) {
            Grid row;
            ColumnDefinition c0, c1;
            c0.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
            c1.Width(GridLengthHelper::Auto());
            row.ColumnDefinitions().Append(c0);
            row.ColumnDefinitions().Append(c1);
            auto titles = vstack(2);
            add(titles, monospace("/sdcard/" + link.name, font::subheadline, p.label));
            auto where = text(link.path.empty() ? link.what : link.path, font::caption, weightNormal(), p.secondaryLabel);
            where.TextWrapping(TextWrapping::Wrap);
            add(titles, where);
            // What it is, where the line above is its path; and why an app will not see it, when it will not.
            const std::string state = link.answers ? (link.path.empty() ? link.note : link.what + ", " + link.note) : t("settings.folders.leftOut", {{"why", link.note}});
            auto note = text(state, font::caption, weightNormal(), link.answers ? p.tertiaryLabel : p.orange);
            note.TextWrapping(TextWrapping::Wrap);
            add(titles, note);
            row.Children().Append(titles);
            if (!link.token.empty()) {
                const std::string token = link.token, name = link.name;
                auto forget = iconButton(glyphs::trash, [this, token, name] {
                    shell_.confirm(t("settings.folders.takeOut.title", {{"folder", "/sdcard/" + name}}), t("settings.folders.takeOut.message"),
                                   t("settings.folders.takeOut"), true, [this, token] {
                                       StorageHost::shared().remove(token);
                                       sharedFolders::publish();
                                       rebuild();
                                   });
                }, t("settings.folders.takeOut.name", {{"folder", name}}), p.error);
                forget.HorizontalAlignment(HorizontalAlignment::Right);
                forget.VerticalAlignment(VerticalAlignment::Center);
                Grid::SetColumn(forget, 1);
                row.Children().Append(forget);
            }
            row.Padding(ThicknessHelper::FromLengths(16, 10, 8, 10));
            rows.push_back(row);
        }
        rows.push_back(button(listItem(t("settings.folders.add"), "", glyphs::add), [this] { addFolder(); }, ButtonKind::plain, t("settings.folders.add")));
        if (scope_.own) {
            rows.push_back(button(listItem(t("settings.folders.meglers"), "", glyphs::folder), [this] { offerMeglersFolders(); }, ButtonKind::plain,
                                  t("settings.folders.meglers")));
            return listSection(t("settings.folders"), rows, t("settings.folders.footer.app"));
        }
        auto check = button(listItem(checking_ ? t("settings.folders.checking") : t("settings.folders.check"), "", glyphs::wrench), [this] { checkFolders(); },
                            ButtonKind::plain, t("settings.folders.check"));
        check.IsEnabled(!checking_);
        rows.push_back(check);
        return listSection(t("settings.folders"), rows, t("settings.folders.footer"));
    }

    /// An app's own package: Megler's folders it has not got, those said "Not Now" to as well (ui/SharedFolders.h).
    void offerMeglersFolders() {
        const std::weak_ptr<SettingsBody> weak = shared_from_this();
        AppShell& shell = shell_;
        sharedFolders::offer(true, [weak, &shell](int offered, int added) {
            if (offered < 0)
                shell.alert(t("settings.folders.none.title"), t("settings.folders.none"));
            else if (offered == 0)
                shell.alert(t("settings.folders.all.title"), t("settings.folders.all"));
            else if (added > 0)
                shell.alert(t("settings.folders.added.title"), t("settings.folders.added"));
            if (auto self = weak.lock()) self->rebuild();
        });
    }

    /// StorageHost::check on a worker thread, its steps into the log, its
    /// last line shown. Not while an app runs or once one has: the layer's
    /// storage is that app's then.
    void checkFolders() {
        if (checking_) return;
        if (session::spent()) {
            shell_.alert(t("settings.folders.notNow.title"), t("settings.folders.notNow"));
            return;
        }
        checking_ = true;
        rebuild();
        auto done = std::make_shared<std::string>();
        const std::weak_ptr<SettingsBody> weak = shared_from_this();
        shell_.runInBackground(
            [done] {
                shellLog::write("storage check: started from Settings");
                *done = StorageHost::shared().check([](const std::string& line) { shellLog::write("storage check: " + line); });
            },
            [weak, done] {
                auto self = weak.lock();
                if (!self) return;
                self->checking_ = false;
                self->rebuild();
                self->shell_.alert(t("settings.folders.checked.title"), (done->empty() ? t("settings.folders.checked.unfinished") : *done) + "\n" + t("settings.folders.checked.log"));
            });
    }

    /// The folder picker, then a name for the folder in Android's storage,
    /// then StorageHost::add, which has Windows remember the folder.
    winrt::fire_and_forget addFolder() {
        using namespace winrt::Windows::Storage;
        using namespace winrt::Windows::Storage::Pickers;
        // (A second picker while one is up throws.)
        if (adding_) co_return;
        adding_ = true;
        const auto keep = shared_from_this();
        std::string error;
        try {
            FolderPicker picker;
            picker.ViewMode(PickerViewMode::List);
            picker.SuggestedStartLocation(PickerLocationId::DocumentsLibrary);
            // (A folder picker with no file type named throws; any type will do.)
            picker.FileTypeFilter().Append(L"*");
            const StorageFolder folder = co_await picker.PickSingleFolderAsync();
            if (folder) {
                const std::string own = narrow(std::wstring(folder.Name()));
                const std::vector<std::string> names = StorageHost::shared().namesFor(own);
                // The name to start from: Android's own for the phone's Documents and Downloads while it is free, else the folder's.
                std::string first = names.empty() ? own : names.back();
                for (const std::string& name : names) {
                    const bool documents = name == "Documents" && _stricmp(own.c_str(), "Documents") == 0;
                    const bool downloads = name == "Download" && (_stricmp(own.c_str(), "Downloads") == 0 || _stricmp(own.c_str(), "Download") == 0);
                    if (documents || downloads) first = name;
                }
                AppShell::DialogSpec spec;
                spec.title = t("settings.folders.name.title");
                spec.message = t("settings.folders.name", {{"folder", folder.Path().empty() ? own : narrow(std::wstring(folder.Path()))}});
                spec.field = true;
                spec.fieldText = first;
                spec.fieldPlaceholder = "Documents";
                if (names.size() > 1) spec.fieldSuggestions = names;
                spec.buttons = {t("common.cancel"), t("settings.folders.name.add")};
                const std::weak_ptr<SettingsBody> weak = weak_from_this();
                shell_.dialog(std::move(spec), [this, weak, folder](int button, std::string name) {
                    if (!weak.lock()) return;
                    std::string error;
                    if (button == 1) {
                        while (!name.empty() && name.back() == ' ') name.pop_back();
                        while (!name.empty() && name.front() == ' ') name.erase(name.begin());
                        error = StorageHost::shared().add(folder, name);
                        if (error.empty()) sharedFolders::publish();
                    }
                    if (!error.empty()) {
                        shellLog::write("settings: a folder was not added: " + error);
                        shell_.runOnUiThread([this, weak, error] {
                            if (weak.lock()) shell_.alert(t("settings.folders.notAdded"), error);
                        });
                    }
                    rebuild();
                });
            }
        } catch (const hresult_error& e) {
            error = format("0x%08X %s", unsigned(e.code()), narrow(e.message()).c_str());
        }
        adding_ = false;
        if (!error.empty()) {
            shellLog::write("settings: a folder was not added: " + error);
            shell_.alert(t("settings.folders.notAdded"), error);
        }
        rebuild();
    }

    void rebuild() {
        if (!host_) return;
        const auto& p = palette();
        otaShown_.reset();
        // The app's App Permissions open in place (an app's own package), a line back to these settings over them.
        if (sub_) {
            host_.Content(subPage_);
            return;
        }
        auto column = vstack(0);
        column.Padding(ThicknessHelper::FromLengths(16, 0, 16, 24));

        if (forApp()) {
            auto about = text(t("settings.appIntro", {{"app", scope_.label.empty() ? scope_.package : scope_.label}}),
                              font::bodyMedium, weightNormal(), p.onSurfaceVariant);
            about.TextWrapping(TextWrapping::Wrap);
            about.Margin(ThicknessHelper::FromLengths(0, 8, 0, 0));
            add(column, about);
        }

        // Megler's own language first: one who cannot read the one it is in finds it at the top.
        if (!forApp() && !appPackage::isSingleApp()) add(column, languageSection());
        if (forApp()) add(column, permissionsSection());
        if (scope_.own) add(column, storageSizesSection());
        add(column, renderSection());
        // (Where Megler's package carries Mesa's freedreno: Windows 10 Mobile's.)
        if (appPackage::mesaChoosable()) add(column, graphicsSection());
        add(column, servicesSection());
        add(column, backgroundSection());
        if (!forApp() && !appPackage::isSingleApp()) {
            add(column, browserSection());
            add(column, alwaysSection());
        }
        if (forApp()) add(column, linksSection());
        if (!forApp()) add(column, gmsLocationSection());
        add(column, localeSection());
        add(column, locationSection());
        if (!forApp()) add(column, themeSection());
        if (!forApp()) add(column, screenSaverSection());
        if (!forApp() && !appPackage::isSingleApp()) add(column, updatesSection());
        if (!forApp() && !appPackage::isSingleApp()) add(column, afterUpdateSection());
        // Compatibility reports (ui/ReportScreen.h): on or off, the Windows Hello key, the queue.
        if (!forApp() && !appPackage::isSingleApp()) add(column, reportsSettingsSection(shell_, [this] { rebuild(); }));
        storageNow_ = nullptr;
        if (showsAppsStorage()) add(column, appsStorageSection());

        if (showsPhone()) {
            add(column, storageSection());

            memory_ = labeledContent(t("settings.about.memory"), platform::memorySummary());
            const auto& angle = platform::angle();
            std::vector<UIElement> about = {labeledContent("Megler", platform::packageVersion()),
                                            labeledContent(t("settings.about.core"), megler_version()),
                                            labeledContent(t("settings.about.build"), platform::architecture()),
                                            labeledContent(t("settings.about.device"), platform::deviceFamily()),
                                            labeledContent("Windows", platform::osVersion()),
                                            memory_,
                                            labeledContent(t("settings.about.androidCode"), t(platform::canRunAndroidCode() ? "settings.about.canRun" : "settings.about.cannotRun")),
                                            labeledContent("ANGLE", t(angle.present ? "settings.about.inPackage" : "settings.about.missing"))};
            // (Mesa's freedreno where it can be chosen: in Megler's package; in an app's own while the app goes by it.)
            if (appPackage::mesaChoosable())
                about.push_back(labeledContent("Mesa", t(graphics::hasMesaFiles(platform::installDirectory()) ? "settings.about.inPackage" : "settings.about.notInPackage")));
            add(column, listSection(t("settings.about"), about, t("settings.about.footer")));
            // Who helped make Megler, as README.md's "Thanks" names them.
            add(column, listSection(t("settings.thanks"),
                                    {listItem("LV", t("settings.thanks.lv")),
                                     listItem("mayconus", t("settings.thanks.mayconus")),
                                     listItem("zemonkamin (WinArchive)", t("settings.thanks.zemonkamin")),
                                     listItem("a7ex-turcan", t("settings.thanks.a7ex")),
                                     listItem("airisu-dev", t("settings.thanks.airisu")),
                                     listItem("Starkka15", t("settings.thanks.starkka")),
                                     listItem(t("settings.thanks.testers"), t("settings.thanks.testers.names", {{"names", "wukenadela, DimaSWE, JOHN-decm, Jevil7452, Xaker-USSR, dascaluvlad01-ux, msydh, sur-f0x"}}))}));
            add(column, developerSection());

            auto paths = vstack(4);
            paths.Padding(ThicknessHelper::FromLengths(16, 8, 24, 8));
            add(paths, monospace(narrow(platform::localStateDirectory()), font::bodySmall, p.onSurface));
            add(paths, text(t(scope_.own ? "settings.files.app" : "settings.files"), font::bodySmall, weightNormal(), p.onSurfaceVariant));
            add(column, listSection(t("settings.files.title"), {paths}));
        }

        host_.Content(column);
    }

    AppShell& shell_;
    SettingsScope scope_;
    ContentControl host_{nullptr};
    std::shared_ptr<SettingsView> sub_; // the app's App Permissions, open in place of these (an app's own package)
    StackPanel subPage_{nullptr};       // ... with the line back over them
    AppStorageSizes sizes_;             // an app's own package: what its files take (storageSizesSection)
    bool measuring_ = false, measured_ = false;
    Grid memory_{nullptr};
    int ticks_ = 0;
    bool linksShown_ = false; // the Android Storage section was built after the search for the links was over
    std::optional<std::string> otaShown_; // what Check Now's line said when Updates was built (none: not on this page)
    std::string storageShown_;          // what Apps' Storage showed when it was built (storageSignature)
    TextBlock storageNow_{nullptr};     // ... and its line of what is being moved now
    bool adding_ = false;     // the folder picker or a dialog is up
    bool checking_ = false;   // StorageHost::check is going through the folders
};

class SettingsScreen final : public Page {
public:
    SettingsScreen(AppShell& shell, SettingsScope scope)
        : Page(shell), title_(scope.package.empty() ? t("tab.settings") : t("app.settings")), body_(makeSettingsView(shell, std::move(scope))) {}

    std::string title() override { return title_; }

    UIElement view() override {
        if (!view_) view_ = scrollingPage(body_->view());
        return view_;
    }

    void refresh() override { body_->refresh(); }
    void appeared() override { body_->appeared(); }

private:
    std::string title_;
    std::shared_ptr<SettingsView> body_;
    UIElement view_{nullptr};
};

} // namespace

std::shared_ptr<SettingsView> makeSettingsView(AppShell& shell, SettingsScope scope) {
    return std::make_shared<SettingsBody>(shell, std::move(scope));
}

std::shared_ptr<Page> makeSettingsScreen(AppShell& shell) { return std::make_shared<SettingsScreen>(shell, SettingsScope{}); }

std::shared_ptr<Page> makeAppSettingsScreen(AppShell& shell, std::string package, std::string label) {
    return std::make_shared<SettingsScreen>(shell, SettingsScope{std::move(package), std::move(label), false});
}

AppStorageSizes appStorageSizes(const std::string& package) {
    AppStorageSizes sizes;
    const std::wstring shared = appPackage::sharedFolder();
    std::string text;
    if (shared.empty() || package.empty() || !files::read(shared + L"\\apps\\" + widen(package) + L"\\storage.txt", text)) return sizes;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.compare(0, 5, "data=") == 0)
            sizes.data = strtoull(line.c_str() + 5, nullptr, 10);
        else if (line.compare(0, 6, "cache=") == 0)
            sizes.cache = strtoull(line.c_str() + 6, nullptr, 10);
        else if (line.compare(0, 3, "at=") == 0)
            sizes.at = line.substr(3);
    }
    return sizes;
}

} // namespace megler::app::ui
