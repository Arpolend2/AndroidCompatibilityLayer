// One app: what megler_apk_report says about its APK -- what it is, which
// engine drives it, its native libraries and what they need -- and what to do
// with it: install it as an app of the phone's own, update or uninstall it
// (ui/SeparateApps.h), its own settings, its permissions (ui/PermissionsScreen.cpp),
// clear its cache or its data, and Remove. Megler runs an app itself only in an
// auto run (auto/AutoRun.h).
#include "pch.h"

#include "megler.h"

#include "library/Library.h"
#include "player/PermissionHost.h"
#include "player/Session.h"
#include "shell/AppPackage.h"
#include "shell/Arm64Runtime.h"
#include "shell/Files.h"
#include "shell/PickedFile.h"
#include "shell/Platform.h"
#include "shell/Report.h"
#include "shell/ReportText.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "shell/Text.h"
#include "ui/AppShell.h"
#include "ui/Components.h"
#include "ui/ReportScreen.h"
#include "ui/SeparateApps.h"

#include <atomic>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Storage.Pickers.h>

namespace megler::app::ui {

using i18n::plural;
using i18n::t;
using namespace winrt;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;

namespace {

std::string joined(const std::vector<std::string>& items, const char* separator) {
    std::string out;
    for (const auto& item : items) out += (out.empty() ? "" : separator) + item;
    return out;
}

/// A library's row: its name, then its size, how its code is encoded, what
/// it imports that the layer lacks, and what it needs.
UIElement libraryRow(const ApkLibrary& library) {
    const auto& p = palette();
    auto column = vstack(2);
    column.Padding(ThicknessHelper::FromLengths(16, 12, 24, 12));
    add(column, monospace(library.name, font::bodyMedium, p.onSurface));
    std::string facts = formattedByteCount(library.size);
    if (library.thumbFunctions || library.armFunctions)
        facts += " · " + t("app.library.functions", {{"thumb", std::to_string(library.thumbFunctions)}, {"arm", std::to_string(library.armFunctions)}});
    add(column, text(facts, font::caption, weightNormal(), p.secondaryLabel));
    if (library.missingImports > 0)
        add(column, text(plural("app.library.missing", library.missingImports), font::caption, weightMedium(), p.orange));
    if (!library.needs.empty())
        add(column, text(t("app.library.needs", {{"libraries", joined(library.needs, ", ")}}), font::caption, weightNormal(), p.tertiaryLabel));
    return column;
}

/// How far Install Data from ZIP is: the bytes written of all the files it writes (megler_data_zip_install's progress).
struct DataZipProgress {
    std::atomic<uint64_t> done{0}, total{0};
    std::atomic<bool> finished{false};
    static void MEGLER_CB moved(void* user, uint64_t done, uint64_t total) {
        auto* p = static_cast<DataZipProgress*>(user);
        p->total = total;
        p->done = done;
    }
};

/*
 * Install Data from ZIP: a ZIP of the app's data the user picks (a game's OBB and its files in Android/data, as sites hand
 * them out apart from the APK) written into the app's own part of Android's storage (megler_data_zip_install says what goes
 * where). That is the shared folder's when the app is installed as an app of the phone's own and Megler's storage is not
 * the shared folder already, else Megler's own. The ZIP is read where it is (shell/PickedFile.h), off the UI thread.
 */
/// toSdcard: Install ZIP to SD Card -- the ZIP as it is into /sdcard, the shared storage (megler_sdcard_zip_install).
/// Where an app's data goes (its own part of the storage, or the shared /sdcard): the shared folder's when the app is installed
/// apart or Megler's storage is there already, else Megler's LocalState.
std::wstring dataRoot(const std::string& package) {
    const bool separate = separateApps::status(package).installed == separateApps::Installed::yes;
    const std::wstring shared = appPackage::sharedFolder();
    return !shared.empty() && (separate || appPackage::meglersStorageShared()) ? shared : platform::localStateDirectory();
}

/// A Gameloft game's data folder on the SD card, where it looks for its files (com.gameloft.android.ANMP.Gloft<code>:
/// gameloft/games/<code>/main); empty for any other app.
std::string suggestedSdcardFolder(const std::string& package) {
    static const std::string gameloft = "com.gameloft.android.ANMP.Gloft";
    if (package.compare(0, gameloft.size(), gameloft) || package.size() == gameloft.size()) return {};
    return "gameloft/games/" + package.substr(gameloft.size()) + "/main";
}

winrt::fire_and_forget installDataZip(AppShell* shell, std::string package, std::string title, bool toSdcard = false,
                                      std::string subdir = {}) {
    using namespace winrt::Windows::Storage;
    using namespace winrt::Windows::Storage::Pickers;
    StorageFile file{nullptr};
    try {
        FileOpenPicker picker;
        picker.ViewMode(PickerViewMode::List);
        picker.SuggestedStartLocation(PickerLocationId::Downloads);
        picker.FileTypeFilter().Append(L".zip");
        file = co_await picker.PickSingleFileAsync();
    } catch (const hresult_error& e) {
        shellLog::write("app page: data zip: the picker failed: " + narrow(e.message()));
    }
    if (!file) co_return;
    // The separate app's storage is the shared folder's; so is Megler's own once it was moved there (shell/Platform.cpp gives the
    // core that folder then). Only a Megler whose storage is still its LocalState, for an app not installed apart, writes there.
    const bool separate = separateApps::status(package).installed == separateApps::Installed::yes;
    const std::wstring root = dataRoot(package);
    const std::string name = narrow(file.Name());
    shellLog::write("app page: data zip " + name + " for " + package + ", into " + narrow(root) + (separate ? " (the separate app's)" : ""));
    // A dialog with a bar of how far it is, which closes itself when the files are written; the answer follows it
    // (dialogWhenFree waits for it to go). Hide leaves the work going on.
    auto state = std::make_shared<DataZipProgress>();
    AppShell::DialogSpec spec;
    spec.title = t("app.data.installing");
    spec.message = toSdcard ? t("app.data.writingSdcard", {{"name", name}, {"folder", "/sdcard/" + subdir}})
                            : t("app.data.writing", {{"name", name}, {"app", title}});
    spec.buttons = {t("common.hide")};
    spec.live = [state](AppShell::DialogSpec::Live& live) {
        if (state->finished) return false;
        const uint64_t done = state->done, total = state->total;
        if (!total) {
            live.text = t("app.data.reading");
            live.fraction = -1;
        } else {
            live.fraction = double(done) / double(total);
            live.text = format("%d%% · ", int(live.fraction * 100)) +
                        t("common.sizeOf", {{"done", formattedByteCount(done)}, {"total", formattedByteCount(total)}});
        }
        return true;
    };
    shell->dialog(std::move(spec), [](int, std::string) {});
    co_await winrt::resume_background();
    // (Megler's own words of the outcome are made by say(), in the language for the dialog and in English for the log.)
    std::string error, done;
    std::function<std::string()> say;
    bool ok = false;
    try {
        // (A name of its own for each: the core finds a picked file by that name, and another install started meanwhile
        // from the page, which Hide lets the user go back to, would have taken this one's and then let go of it.)
        static std::atomic<int> installs{0};
        PickedFile picked(file, platform::localStateDirectory() + L"\\data-zip-" + std::to_wstring(++installs) + L".picked");
        if (!picked.ok()) {
            say = [] { return t("app.data.notReadable"); };
        } else {
            std::string answer;
            char* json = toSdcard ? megler_sdcard_zip_install(narrow(picked.path()).c_str(), narrow(root).c_str(), package.c_str(),
                                                              subdir.c_str(), &DataZipProgress::moved, state.get())
                                  : megler_data_zip_install(narrow(picked.path()).c_str(), narrow(root).c_str(), package.c_str(),
                                                            &DataZipProgress::moved, state.get());
            if (json) {
                answer = json;
                megler_free(json);
            }
            winrt::Windows::Data::Json::JsonObject o{nullptr};
            if (!winrt::Windows::Data::Json::JsonObject::TryParse(hs(answer), o) || !o || !o.HasKey(L"ok")) {
                say = [] { return t("app.data.zipUnreadable"); };
            } else if (!o.GetNamedBoolean(L"ok", false)) {
                // (The core's reason, as the core says it.)
                error = narrow(o.GetNamedString(L"error", L""));
                if (error.empty()) say = [] { return t("app.data.zipUnreadable"); };
            } else {
                ok = true;
                const long long files = (long long)o.GetNamedNumber(L"files", 0), obbs = (long long)o.GetNamedNumber(L"obbs", 0);
                const std::string bytes = formattedByteCount(uint64_t(o.GetNamedNumber(L"bytes", 0)));
                if (toSdcard)
                    say = [files, bytes, subdir] { return plural("app.data.doneSdcard", files, {{"size", bytes}, {"folder", "/sdcard/" + subdir}}); };
                else
                    say = [files, obbs, bytes, title] { return plural("app.data.done", files, {{"size", bytes}, {"obbs", std::to_string(obbs)}, {"app", title}}); };
            }
        }
    } catch (const hresult_error& e) {
        error = narrow(e.message());
    }
    if (say) (ok ? done : error) = say();
    const std::string logged = say ? i18n::english(say) : error;
    shellLog::write("app page: data zip " + name + ": " + (ok ? logged : "failed: " + logged));
    state->finished = true;
    shell->runOnUiThread([shell, error, done] {
        AppShell::DialogSpec answer;
        answer.title = error.empty() ? t("app.data.installed") : t("app.data.failed");
        answer.message = error.empty() ? done : error;
        answer.buttons = {t("common.ok")};
        shell->dialogWhenFree(std::move(answer), [](int, std::string) {});
    });
}

/// Remove from SD Card: the folders Install ZIP to SD Card wrote into for the app (megler_sdcard_installed), shown with what
/// they hold, and taken away once the user says so. Off the UI thread both times: they are walked.
void removeSdcardFolders(AppShell* shell, std::string package, std::string title) {
    const std::string root = narrow(dataRoot(package));
    shell->runInBackground([shell, root, package, title] {
        std::string answer;
        if (char* json = megler_sdcard_installed(root.c_str(), package.c_str(), false)) {
            answer = json;
            megler_free(json);
        }
        shell->runOnUiThread([shell, root, package, title, answer] {
            winrt::Windows::Data::Json::JsonObject o{nullptr};
            if (!winrt::Windows::Data::Json::JsonObject::TryParse(hs(answer), o) || !o || !o.HasKey(L"folders") ||
                o.GetNamedArray(L"folders").Size() == 0) {
                shell->alert(t("app.sdcard.nothing.title"), t("app.sdcard.nothing", {{"app", title}}));
                return;
            }
            std::string list;
            for (auto const& v : o.GetNamedArray(L"folders")) {
                const auto f = v.GetObject();
                list += "\n/sdcard/" + narrow(f.GetNamedString(L"path", L"")) + ": " +
                        plural("app.sdcard.files", (long long)f.GetNamedNumber(L"files", 0),
                               {{"size", formattedByteCount(uint64_t(f.GetNamedNumber(L"bytes", 0)))}});
            }
            shell->confirm(t("app.sdcard.remove.title", {{"app", title}}), t("app.sdcard.remove", {{"list", list}, {"app", title}}),
                           t("common.remove"), true, [shell, root, package, title] {
                               shell->runInBackground([shell, root, package, title] {
                                   std::string done;
                                   if (char* json = megler_sdcard_installed(root.c_str(), package.c_str(), true)) {
                                       done = json;
                                       megler_free(json);
                                   }
                                   winrt::Windows::Data::Json::JsonObject r{nullptr};
                                   const bool parsed = winrt::Windows::Data::Json::JsonObject::TryParse(hs(done), r) && r;
                                   const int files = parsed ? int(r.GetNamedNumber(L"files", 0)) : 0, failed = parsed ? int(r.GetNamedNumber(L"failed", 0)) : 1;
                                   const uint64_t bytes = parsed ? uint64_t(r.GetNamedNumber(L"bytes", 0)) : 0;
                                   shellLog::write(format("app page: %s's files on the SD card removed: %d files, %d not", package.c_str(), files, failed));
                                   shell->runOnUiThread([shell, files, failed, bytes] {
                                       if (!failed)
                                           shell->alert(t("app.sdcard.removed.title"), plural("app.sdcard.removed", files, {{"size", formattedByteCount(bytes)}}));
                                       else
                                           shell->alert(t("app.sdcard.partly.title"), plural("app.sdcard.partly", failed));
                                   });
                               });
                           });
        });
    });
}

class AppDetailScreen final : public Page {
public:
    AppDetailScreen(AppShell& shell, std::string apkId) : Page(shell), id_(std::move(apkId)) {}

    std::string title() override {
        const auto entry = Library::instance().find(id_);
        return entry ? entry->title() : t("app.title");
    }

    UIElement view() override {
        if (view_) return view_;
        host_ = ContentControl();
        host_.HorizontalContentAlignment(HorizontalAlignment::Stretch);
        view_ = scrollingPage(host_);
        return view_;
    }

    void appeared() override { separateApps::refresh(shell_); }

    void refresh() override {
        // Rebuilt when the library changes (the report arriving) or what is known of the app on the phone does.
        const unsigned generation = Library::instance().generation(), phone = separateApps::generation();
        if (generation == generation_ && phone == phoneGeneration_) return;
        generation_ = generation;
        phoneGeneration_ = phone;
        rebuild();
    }

private:
    void rebuild() {
        const auto& p = palette();
        const auto found = Library::instance().find(id_);
        if (!found) {
            auto gone = contentUnavailable(glyphs::box, t("app.gone.title"), t("app.gone"));
            gone.Margin(ThicknessHelper::FromLengths(16, 64, 16, 0));
            host_.Content(gone);
            return;
        }
        const ApkEntry& entry = *found;
        const ApkReport& r = entry.report;
        const bool translated = arm64Runtime::canRun(entry);
        auto column = vstack(0);
        column.Padding(ThicknessHelper::FromLengths(16, 8, 16, 24));

        // The app as a store's page has it: its icon, its name in headline small, its package and its state under it.
        Grid header;
        ColumnDefinition c0, c1;
        c0.Width(GridLengthHelper::Auto());
        c1.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
        header.ColumnDefinitions().Append(c0);
        header.ColumnDefinitions().Append(c1);
        header.Children().Append(apkIcon(entry, 72));
        auto names = vstack(4);
        names.VerticalAlignment(VerticalAlignment::Center);
        names.Margin(ThicknessHelper::FromLengths(16, 0, 0, 0));
        add(names, text(entry.title(), font::headlineSmall, weightNormal(), p.onSurface));
        if (!r.package.empty()) {
            auto package = text(r.package, font::bodyMedium, weightNormal(), p.onSurfaceVariant);
            package.TextWrapping(TextWrapping::NoWrap);
            package.TextTrimming(TextTrimming::CharacterEllipsis);
            add(names, package);
        }
        if (translated)
            add(names, text("ARM64 translation (experimental)", font::bodyMedium, weightNormal(), p.onSurfaceVariant));
        else
            add(names, apkStatus(entry, font::bodyMedium));
        Grid::SetColumn(names, 1);
        header.Children().Append(names);
        header.Margin(ThicknessHelper::FromLengths(0, 8, 0, 16));
        add(column, header);

        if (auto warnings = platformWarnings()) add(column, warnings);

        if (translated) {
            auto play = textButton("Play", [this] {
                shell_.push(makePlayerScreen(shell_, id_));
            });
            play.HorizontalAlignment(HorizontalAlignment::Left);
            add(column, play);
        }

        if (!appPackage::isSingleApp() && entry.analysed && r.valid && r.ok) add(column, phoneSection(entry));

        if (entry.analysed && r.valid && r.ok) {
            std::vector<UIElement> facts;
            std::string version = r.versionName.empty() ? std::string("—") : r.versionName;
            if (r.versionCode) version += format(" (%lld)", (long long)r.versionCode);
            facts.push_back(labeledContent(t("app.about.version"), version));
            facts.push_back(labeledContent(t("app.about.abi"), r.abi.empty() ? t("app.about.noAbi") : r.abi));
            if (r.abis.size() > 1 || (r.abis.size() == 1 && r.abis[0] != r.abi))
                facts.push_back(labeledContent(t("app.about.inApk"), joined(r.abis, ", ")));
            facts.push_back(labeledContent(t("app.about.engine"), r.supported ? r.engineName() : t("app.about.noDriver", {{"engine", r.engineName()}})));
            if (r.minSdk || r.targetSdk)
                facts.push_back(labeledContent(t("app.about.sdk"), t("app.about.sdkLevels", {{"min", std::to_string(r.minSdk)}, {"target", std::to_string(r.targetSdk)}})));
            if (!r.activity.empty()) facts.push_back(labeledContent(t("app.about.activity"), r.activity, true));
            if (!r.nativeLibrary.empty()) facts.push_back(labeledContent(t("app.about.nativeLibrary"), r.nativeLibrary, true));
            // An app that came as a bundle: the splits it is run with, and what of the bundle was not kept.
            if (!r.splits.empty()) facts.push_back(labeledContent(t("app.about.splits"), joined(r.splits, ", "), true));
            if (!r.splitsLeftOut.empty()) facts.push_back(labeledContent(t("app.about.leftOut"), joined(r.splitsLeftOut, ", "), true));
            facts.push_back(labeledContent(t("app.about.file"), (entry.splitsDir.empty() ? entry.id : plural("app.about.fileSplits", (long long)r.splits.size(), {{"file", entry.id}})) +
                                                                     " · " + formattedByteCount(entry.size)));
            add(column, listSection(t("app.about"), facts));

            if (!r.libraries.empty()) {
                std::vector<UIElement> rows;
                for (const auto& library : r.libraries) rows.push_back(libraryRow(library));
                add(column, listSection(t("app.libraries", {{"abi", r.abi.empty() ? t("app.about.noAbi") : r.abi}}), rows, t("app.libraries.footer")));
            }
            if (!r.notes.empty()) {
                std::vector<UIElement> rows;
                for (const auto& note : r.notes) rows.push_back(listItem(note, "", glyphs::info));
                add(column, listSection(t("app.notes"), rows));
            }
        } else if (entry.analysed) {
            add(column, listSection(t("app.unreadable"), {listItem(r.status(), "", glyphs::warning),
                                                          labeledContent(t("app.about.file"), entry.id + " · " + formattedByteCount(entry.size))}));
        }

        // Removing it: a destructive action, in the error colour.
        auto remove = outlinedButton(t("app.removeFromLibrary"), glyphs::trash, [this] { askRemove(); });
        remove.Foreground(brush(p.error));
        remove.BorderBrush(brush(p.error));
        remove.HorizontalAlignment(HorizontalAlignment::Left);
        remove.Margin(ThicknessHelper::FromLengths(0, 16, 0, 0));
        // The copy of a running app is open in the core.
        remove.IsEnabled(session::snapshot().apkId != id_ || !session::spent());
        add(column, remove);
        auto note = text(t(!entry.installedPackage.empty() ? "app.remove.note.list"
                           : entry.splitsDir.empty()         ? "app.remove.note.apk"
                                                             : "app.remove.note.apks") +
                             " " + t("app.remove.note.stays"),
                         font::bodySmall, weightNormal(), p.onSurfaceVariant);
        note.Margin(ThicknessHelper::FromLengths(0, 8, 0, 0));
        add(column, note);

        host_.Content(column);
    }

    /// The app as an app of the phone's own (ui/SeparateApps.h): whether it is installed and from which Megler; Install or
    /// Update (Material's filled button), its own settings (tonal), Uninstall (a text button in the error colour); and, when
    /// Windows's deployment engine did not install a package made, Windows's installer, and its certificate.
    UIElement phoneSection(const ApkEntry& entry) {
        const auto& p = palette();
        const ApkReport& r = entry.report;
        const separateApps::Status s = separateApps::status(r.package);
        auto column = vstack(12);

        std::string state;
        if (s.installed == separateApps::Installed::yes)
            state = !s.outdated ? t("app.state.installed", {{"version", s.version}})
                    // Its Graphics changed since its package was made (shell/Graphics.h): Mesa's DLLs go in, or out, with Update.
                    : s.graphics == separateApps::Graphics::addMesa
                        ? t("app.state.addMesa")
                    : s.graphics == separateApps::Graphics::dropMesa
                        ? t("app.state.dropMesa")
                        : t("app.state.otherMegler", {{"version", s.version}, {"megler", appPackage::meglerVersion()}});
        else if (s.installed == separateApps::Installed::no)
            state = t("app.state.notInstalled");
        else
            state = separateApps::listProblem().empty() ? t("app.state.asking") : t("app.state.unknown", {{"why", separateApps::listProblem()}});

        const std::string id = id_, package = r.package, title = entry.title();
        const bool installed = s.installed == separateApps::Installed::yes;
        // An APK that was the installed app's, which went (uninstalled elsewhere than here), is nowhere now.
        // (Gone from the library, deleted to make room, an installed app is still made again from its copy in the shared folder.)
        const bool apkThere = files::exists(entry.path) || (installed && appPackage::hasKeptCopy(package));
        auto buttons = flow(8);
        auto install = primaryButton(installed ? (s.outdated ? t("app.update") : t("app.installAgain")) : t("install.button"), installed ? glyphs::refresh : glyphs::download,
                                     [this, id] { separateApps::install(shell_, id); });
        install.IsEnabled(arm64Runtime::canPackage(entry) && apkThere && !s.queued);
        install.HorizontalAlignment(HorizontalAlignment::Left);
        add(buttons, install);
        auto settings = tonalButton(t("app.settings"), glyphs::settings, [this, package, title] { shell_.push(makeAppSettingsScreen(shell_, package, title)); });
        settings.HorizontalAlignment(HorizontalAlignment::Left);
        settings.IsEnabled(!s.queued);
        add(buttons, settings);
        add(column, buttons);

        add(column, text(state, font::bodyMedium, weightNormal(), s.outdated ? p.orange : p.onSurfaceVariant));
        // How it works here, told to the Megler project with its log (ui/ReportScreen.h): once it is installed, and has run.
        if (installed && report::available() && !package.empty()) {
            auto reportRow = flow(0);
            reportRow.Margin(ThicknessHelper::FromLengths(-12, -8, 0, 0));
            report::Subject subject;
            subject.package = package;
            subject.label = title;
            subject.versionName = r.versionName;
            subject.versionCode = r.versionCode;
            add(reportRow, textButton(reportText::t("app.report"), [this, subject] { shell_.push(makeReportScreen(shell_, subject)); }));
            add(column, reportRow);
        }
        const std::string step = opened_.empty() ? s.step : opened_;
        if (!step.empty()) {
            auto progress = vstack(8);
            add(progress, text(step, font::bodyMedium, weightNormal(), p.onSurface));
            if (s.queued) {
                ProgressBar bar;
                bar.IsIndeterminate(true);
                bar.Foreground(brush(p.primary));
                bar.Background(brush(p.secondaryContainer));
                add(progress, bar);
            }
            add(column, card(progress, 12, 16));
        }
        // Android's App info: its permissions (ui/PermissionsScreen.cpp), Clear cache and Clear storage -- the core clears the
        // app's cache or data when it next starts (megler_ask_clear_cache, megler_ask_clear_data). A row of their own: with
        // Uninstall they are wider than a phone.
        auto manage = flow(0);
        manage.Margin(ThicknessHelper::FromLengths(-12, -4, 0, 0));
        if (!package.empty()) {
            add(manage, textButton(t("app.permissions"), [this, package, title] { shell_.push(makePermissionsScreen(shell_, package, title)); }));
            add(manage, textButton(t("app.clearCache"), [this, package, title] {
                shell_.confirm(t("app.clearCache.title", {{"app", title}}), t("app.clearCache.message", {{"package", package}}), t("app.clearCache"), false,
                               [this, package, title] { askClearCache(package, title); });
            }));
            add(manage, textButton(t("app.clearData"), [this, package, title] {
                // (Google's own Play services keep the Google accounts' sign-in in their data, and the accounts go with it:
                // megler.Accounts. microG keeps it in the accounts themselves, which are not this data.)
                const std::string accounts = package != "com.google.android.gms" ? "" : " " + t("app.clearData.accounts");
                shell_.confirm(t("app.clearData.title", {{"app", title}}), t("app.clearData.message") + accounts, t("app.clearData"), true,
                               [this, package, title] { askClearData(package, title); });
            }, p.error));
        }
        if (manage.Children().Size()) add(column, manage);
        if (!package.empty()) {
            // The app's data from a ZIP file (installDataZip): a game's OBB, or its files in Android/data.
            auto data = flow(0);
            data.Margin(ThicknessHelper::FromLengths(-12, -12, 0, 0));
            add(data, textButton(t("app.dataZip"), [this, package, title] {
                shell_.confirm(t("app.dataZip.title", {{"app", title}}), t("app.dataZip.message", {{"package", package}}), t("app.pickZip"), false,
                               [this, package, title] { installDataZip(&shell_, package, title); });
            }));
            // A ZIP as it is into /sdcard: data a game looks for outside its own folders (gameloft/games/<code>/main/...).
            add(column, data);
            // A ZIP into a folder of /sdcard (data a game looks for outside its own folders), and that folder taken away again.
            auto sdcard = flow(0);
            sdcard.Margin(ThicknessHelper::FromLengths(-12, -12, 0, 0));
            add(sdcard, textButton(t("app.sdcardZip"), [this, package, title] {
                AppShell::DialogSpec spec;
                spec.title = t("app.sdcardZip.title");
                spec.message = t("app.sdcardZip.message", {{"app", title}});
                spec.field = true;
                spec.fieldText = suggestedSdcardFolder(package);
                spec.fieldPlaceholder = "gameloft/games/A9DM/main";
                spec.buttons = {t("common.cancel"), t("app.pickZip")};
                shell_.dialog(std::move(spec), [this, package, title](int button, std::string folder) {
                    if (button != 1) return;
                    while (!folder.empty() && (folder.back() == '/' || folder.back() == ' ')) folder.pop_back();
                    while (!folder.empty() && (folder.front() == '/' || folder.front() == ' ')) folder.erase(0, 1);
                    installDataZip(&shell_, package, title, true, folder);
                });
            }));
            add(sdcard, textButton(t("app.sdcardRemove"), [this, package, title] { removeSdcardFolders(&shell_, package, title); }, p.error));
            add(column, sdcard);
        }
        // What its files take, as its own package last measured them (Megler cannot read that package's files).
        if (!package.empty()) {
            const AppStorageSizes sizes = appStorageSizes(package);
            if (!sizes.at.empty()) {
                auto storage = text(t("app.storage", {{"data", formattedByteCount(sizes.data)}, {"cache", formattedByteCount(sizes.cache)}, {"at", sizes.at}}),
                                    font::bodySmall, weightNormal(), p.onSurfaceVariant);
                storage.TextWrapping(TextWrapping::Wrap);
                storage.Margin(ThicknessHelper::FromLengths(0, -8, 0, 0));
                add(column, storage);
            }
        }
        auto more = flow(0);
        more.Margin(ThicknessHelper::FromLengths(-12, -12, 0, 0));
        if (installed) {
            add(more, textButton(t("uninstall.button"), [this, package, title] {
                shell_.confirm(t("uninstall.confirm.title", {{"app", title}}), t("app.uninstall.message"), t("uninstall.button"), true,
                               [this, package] { separateApps::uninstall(shell_, package); });
            }, p.error));
        }
        auto trust = flow(0);
        trust.Margin(ThicknessHelper::FromLengths(-12, -12, 0, 0));
        // The package made, when the deployment engine did not install it: Windows's own installer, as a file manager opens a
        // package, and its certificate, which Windows has to trust (shell/AppPackage.h, untrustedCertificate). (Not on an Xbox,
        // which has no installer of packages for an app to hand one to: its Device Portal is all there is.) An installed app's
        // update that Windows refused is offered so too, as the Library's card of a refused install says: without it, the app
        // could be updated only after being uninstalled, with its private files.
#if !defined(MEGLER_XBOX)
        if (!s.made.appx.empty() && (!installed || s.outdated)) {
            const std::wstring appx = s.made.appx, certificate = s.made.certificate;
            add(more, textButton(t("app.openPackage"), [this, appx] { openFile(appx); }));
            if (platform::isMobile()) {
                add(more, textButton(t("app.openCertificate"), [this, certificate] { openFile(certificate); }));
            } else {
                // Desktop Windows opens no certificate an app hands it ("Windows didn't open it"), and only an administrator
                // can make the machine trust one: the command that does, for PowerShell run as administrator, and the
                // certificate in File Explorer, where it opens with Install Certificate. (A row of their own: four buttons
                // are wider than Megler's window.)
                add(trust, textButton(t("app.copyCommand"), [this] { copyTrustCommand(); }));
                add(trust, textButton(t("app.showCertificate"), [this] { showCertificate(); }));
            }
        }
#endif
        if (more.Children().Size()) add(column, more);
        if (trust.Children().Size()) add(column, trust);

#if defined(MEGLER_XBOX)
        const char* installedBy = "app.footer.byPortal";
#else
        const char* installedBy = "app.footer.byWindows";
#endif
        std::string footer = arm64Runtime::canPackage(entry) ? t("app.footer.ready", {{"what", t(entry.splitsDir.empty() ? "app.footer.apk" : "app.footer.apks")}, {"how", t(installedBy)}})
                                       : t("app.footer.cannotRun", {{"why", arm64Runtime::packagingProblem(entry)}});
        footer += " " + t("app.footer.settings");
        if (!entry.installedPackage.empty()) footer += " " + t(apkThere ? "app.footer.noCopy" : "app.footer.apkGone");
        add(column, text(footer, font::bodySmall, weightNormal(), p.onSurfaceVariant));
        column.Margin(ThicknessHelper::FromLengths(0, 0, 0, 8));
        return column;
    }

    /// The ask is a file in the shared storage's folder clear-data, where the app's own package looks when it starts; when
    /// Megler's storage is not that folder (not yet copied there), it is written in both.
    void askClearData(const std::string& package, const std::string& title) {
        const bool asked = askAtStart(megler_ask_clear_data(package.c_str()), L"clear-data", package);
        shellLog::write("app page: clear the data of " + package + (asked ? ", asked" : ", could not be asked"));
        // And the user's answers to its permissions, as Android's Clear storage resets them (its next start does it as well).
        if (asked) permissionHost::forgetAll(package);
        shell_.alert(asked ? t("app.clearData.asked.title") : t("app.clearData.failed"),
                     asked ? t("app.clearData.asked", {{"app", title}}) : t("app.clear.notWritten"));
    }

    /// Clear Cache likewise, in the folder clear-cache: what is in the app's cache folders goes at its next start, and nothing
    /// else -- its permissions stay.
    void askClearCache(const std::string& package, const std::string& title) {
        const bool asked = askAtStart(megler_ask_clear_cache(package.c_str()), L"clear-cache", package);
        shellLog::write("app page: clear the cache of " + package + (asked ? ", asked" : ", could not be asked"));
        shell_.alert(asked ? t("app.clearCache.asked.title") : t("app.clearCache.failed"),
                     asked ? t("app.clearCache.asked", {{"app", title}}) : t("app.clear.notWritten"));
    }

    /// An ask the core wrote (`asked`) in Megler's storage, written in the shared folder too while Megler's storage is not it.
    static bool askAtStart(bool asked, const wchar_t* folder, const std::string& package) {
        const std::wstring shared = appPackage::sharedFolder();
        if (!appPackage::meglersStorageShared() && !shared.empty()) {
            files::makeDirectories(shared + L"\\" + folder);
            asked = files::write(shared + L"\\" + folder + L"\\" + widen(package), "") || asked;
        }
        return asked;
    }

    void openFile(const std::wstring& path) {
        const std::weak_ptr<Page> weak = shared_from_this();
        appPackage::openWithSystem(path, [this, weak](bool ok) {
            if (!weak.lock()) return;
            opened_ = ok ? t("app.opened") : t("app.notOpened");
            rebuild();
        });
    }

    void copyTrustCommand() {
        using namespace winrt::Windows::ApplicationModel::DataTransfer;
        const std::string command = appPackage::trustCommand();
        try {
            DataPackage data;
            data.SetText(hs(command));
            Clipboard::SetContent(data);
            opened_ = t("app.trust.copied", {{"command", command}});
        } catch (const hresult_error& e) {
            shellLog::write("ui: the command could not be copied: " + narrow(e.message()));
            opened_ = t("app.trust.run", {{"command", command}});
        }
        rebuild();
    }

    void showCertificate() {
        const std::weak_ptr<Page> weak = shared_from_this();
        appPackage::showSigningCertificate([this, weak](bool ok) {
            if (!weak.lock()) return;
            opened_ = ok ? t("app.trust.shown") : t("app.trust.notShown", {{"path", narrow(appPackage::signingCertificate())}});
            rebuild();
        });
    }

    void askRemove() {
        const auto entry = Library::instance().find(id_);
        if (!entry) return;
        const std::string id = id_;
        AppShell& shell = shell_;
        shell.confirm(t("app.remove.title", {{"app", entry->title()}}), t("app.remove.message"), t("common.remove"), true, [&shell, id] {
                          Library::instance().remove(id);
                          shell.pop();
                      });
    }

    std::string id_;
    UIElement view_{nullptr};
    ContentControl host_{nullptr};
    unsigned generation_ = 0, phoneGeneration_ = 0;
    std::string opened_; // what Windows did with a file handed to it
};

} // namespace

std::shared_ptr<Page> makeAppDetailScreen(AppShell& shell, std::string apkId) {
    return std::make_shared<AppDetailScreen>(shell, std::move(apkId));
}

} // namespace megler::app::ui
