#include "pch.h"

#include "ui/AfterUpdate.h"

#include "library/Library.h"
#include "player/Session.h"
#include "shell/AfterUpdate.h"
#include "shell/AppPackage.h"
#include "shell/Files.h"
#include "shell/PicturesDiag.h"
#include "shell/Platform.h"
#include "shell/Settings.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "shell/Text.h"
#include "ui/AppShell.h"
#include "ui/SeparateApps.h"

#include <winrt/Windows.System.Power.h>

namespace megler::app::ui::afterUpdate {

namespace {

using megler::app::afterUpdate::Decision;
using megler::app::afterUpdate::Facts;
using megler::app::afterUpdate::Record;
using megler::app::afterUpdate::Scope;
using megler::app::afterUpdate::Step;

bool gRead = false, gFinished = false, gStarted = false, gSeenWorking = false, gListSaid = false;
Record gRecord = Record::none;
std::string gWaiting, gSaid;
ULONGLONG gLast = 0, gFirst = 0;

/// LocalState\update-all.txt: the last version's record, one line.
std::wstring recordFile() { return platform::localStateDirectory() + L"\\update-all.txt"; }

void record(const std::string& version, Record r) {
    gRecord = r;
    if (!files::write(recordFile(), megler::app::afterUpdate::write(version, r)))
        shellLog::write("update all: its record could not be written (LocalState\\update-all.txt)");
}

/// Every APK of the library read (an entry not analysed yet may be an app to update).
bool libraryRead() {
    for (const ApkEntry& e : Library::instance().entries())
        if (!e.analysed) return false;
    return true;
}

/// The library's outdated apps: library id and Android package.
std::vector<std::pair<std::string, std::string>> outdatedApps() {
    std::vector<std::pair<std::string, std::string>> apps;
    for (const std::string& id : separateApps::outdatedIds())
        if (const auto entry = Library::instance().find(id)) apps.emplace_back(id, entry->report.package);
    return apps;
}

std::string joined(const std::vector<std::string>& names) {
    std::string out;
    for (const auto& n : names) out += (out.empty() ? "" : ", ") + n;
    return out.empty() ? "none" : out;
}

} // namespace

std::string waiting() { return gWaiting; }

Scope scope() {
    return megler::app::afterUpdate::scopeOf(settings::get(settings::afterUpdate, ""), picturesDiag::updateList() == picturesDiag::List::read);
}

std::vector<std::string> listed() {
    std::string text;
    return picturesDiag::updateList(&text) == picturesDiag::List::read ? megler::app::afterUpdate::parseList(text) : std::vector<std::string>();
}

void tick(AppShell& shell) {
    if (gFinished) return;
    if (appPackage::isSingleApp()) {
        gFinished = true;
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (now - gLast < 1000) return;
    gLast = now;
    const std::string version = platform::packageVersion();
    if (!gRead) {
        gRead = true;
        std::string text;
        files::read(recordFile(), text);
        gRecord = megler::app::afterUpdate::read(text, version);
        if (gRecord == Record::done) {
            gFinished = true;
            return;
        }
        if (gRecord == Record::begun) shellLog::write("update all: Megler " + version + "'s Update All was begun and not ended: it goes on");
    }
    // The testers' list read first (shell/PicturesDiag.h, at most 30 s after the first look: a Pictures folder that does not
    // answer is no list).
    if (!gFirst) gFirst = now;
    picturesDiag::start();
    const picturesDiag::List listState = picturesDiag::updateList();
    if (listState == picturesDiag::List::unread && now - gFirst < 30000) return;
    const Scope sc = scope();
    const std::vector<std::string> list = listed();
    if (!gListSaid) {
        gListSaid = true;
        const std::string setting = settings::get(settings::afterUpdate, "");
        shellLog::write(std::string("update after: ") +
                        (listState == picturesDiag::List::read ? format("the list %s names %u apps (%s)", megler::app::afterUpdate::listPlace, unsigned(list.size()), joined(list).c_str())
                         : listState == picturesDiag::List::none ? format("no list %s", megler::app::afterUpdate::listPlace)
                                                                 : format("the list %s not read in 30 s: none", megler::app::afterUpdate::listPlace)) +
                        "; Settings say " + (setting.empty() ? "nothing" : setting) + ": " +
                        (sc == Scope::all ? "every app made by another Megler is updated by itself" : "only the listed apps are updated by themselves"));
    }
    Facts f;
    f.record = gRecord;
    f.scope = sc;
    // (separateApps::checking(): the first list not in place yet, though its lister may have answered: shell/AfterUpdate.h, known.)
    f.ready = megler::app::afterUpdate::known(separateApps::list() == separateApps::List::ready, !separateApps::checking(),
                                              !separateApps::listProblem().empty(), libraryRead());
    std::vector<std::string> ids;
    unsigned outdatedAll = 0;
    if (f.ready) {
        const auto apps = outdatedApps();
        outdatedAll = unsigned(apps.size());
        ids = megler::app::afterUpdate::pick(apps, sc, list);
        f.outdated = unsigned(ids.size());
    }
    f.working = !separateApps::working().empty();
    if (gStarted && f.working) gSeenWorking = true;
    f.started = gStarted;
    f.seenWorking = gSeenWorking;
    const session::State state = session::snapshot().state;
    f.appRunning = state == session::State::starting || state == session::State::running;
    f.placePutOff = separateApps::placePutOff();
    // (The flag test-low-battery says 10% on battery, as for Megler's own update: shell/AppPackage.cpp.)
    if (files::exists(platform::localStateDirectory() + L"\\flags\\test-low-battery")) {
        f.batteryPercent = 10;
        f.discharging = true;
    } else {
        try {
            using namespace winrt::Windows::System::Power;
            f.batteryPercent = PowerManager::RemainingChargePercent();
            f.discharging = PowerManager::BatteryStatus() == BatteryStatus::Discharging;
        } catch (const winrt::hresult_error&) {
        }
    }
    const Decision d = megler::app::afterUpdate::decide(f);
    gWaiting = d.step == Step::wait ? d.why : std::string();
    if (d.step == Step::wait && d.why != gSaid) {
        gSaid = d.why;
        shellLog::write("update all: waits: " + i18n::english([&] { return megler::app::afterUpdate::decide(f).why; }));
    }
    if (d.step == Step::start) {
        record(version, Record::begun);
        gStarted = true;
        if (sc == Scope::all) {
            shellLog::write(format("update all: Megler %s finds %u apps made by another Megler: Update All, by itself", version.c_str(), f.outdated));
            separateApps::updateAll(shell);
        } else {
            std::vector<std::string> packages;
            for (const auto& id : ids)
                if (const auto entry = Library::instance().find(id)) packages.push_back(entry->report.package);
            shellLog::write(format("update all: Megler %s finds %u apps made by another Megler, %u of them listed: those updated by themselves (%s), "
                                   "the others wait for Update All",
                                   version.c_str(), outdatedAll, f.outdated, joined(packages).c_str()));
            for (const auto& id : ids) separateApps::install(shell, id);
        }
    } else if (d.step == Step::done) {
        record(version, Record::done);
        gFinished = true;
        gWaiting.clear();
        shellLog::write(gStarted ? "update all: Megler " + version + "'s Update All has ended"
                        : sc == Scope::listed && outdatedAll
                            ? format("update all: none of the %u apps made by another Megler is listed: they wait for Update All (Megler %s)", outdatedAll, version.c_str())
                            : "update all: no app to update with Megler " + version);
    }
}

} // namespace megler::app::ui::afterUpdate
