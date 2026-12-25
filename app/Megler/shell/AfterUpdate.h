// Update All by itself, once for each new Megler: whether and when (ui/AfterUpdate.h acts on it; tested by
// core/tests/mg_shell_windows.cpp).
//
// An app's package carries the Megler that made it, so an update of Megler -- from GitHub, from a package put in
// Pictures\Megler, through the Device Portal -- leaves every app's package as it was, outdated in the Library until Update
// All makes it again with the new Megler. The owner saw the apps not updated during the tests until they pressed it
// themselves (2026-11-22). Now Megler starts it at the first start of a new version that finds apps to update, as the
// Library's button does, its progress shown there: once for that version (written down as begun, then done), and again at
// the next start when Megler was closed in the middle of it.
//
// Not while the battery is under 20% and the phone is not charging, as Megler's own update waits then (shell/OwnUpdate.h:
// a phone that runs flat while Windows replaces packages can be left with packages that do not start): the Library says
// so, and it starts once the phone is charging or charged. Not while an app runs in Megler itself, nor while other
// installs go on, nor before Windows has listed the apps' packages and the library has read every APK -- until then which
// apps are outdated is not known.
//
// Which apps it updates (2026-12-14, the owner: "not all the dozens of packages, only the ones we test; the rest I'll update
// myself with the button"): Megler's Settings, After a Megler Update, say "all apps" -- Update All, as above -- or "only the
// listed ones": the apps named in the testers' list, Pictures\Megler\diag\update-after.txt (one Android package per line,
// put on the phone over USB: tools/phone-update-list.ps1; shell/PicturesDiag.h reads it), and no other. Every other
// outdated app stays as it is, outdated in the Library, until Update All or its own Update; it runs meanwhile with the
// Megler its package carries. Not chosen in Settings (megler.afterUpdate empty), it is "all" -- a release's way -- unless
// the list is there: a phone a tester put the list on goes by it. With "only the listed ones" and no list, nothing is
// updated by itself.
#pragma once

#include "shell/OwnUpdate.h"
#include "shell/Text.h"
#include "shell/Strings.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace megler::app::afterUpdate {

/// Which apps are updated by themselves after a Megler update.
enum class Scope { all, listed };

/// The setting's values (settings::afterUpdate).
constexpr const char* settingAll = "all";
constexpr const char* settingListed = "listed";

/// The testers' list, where a PC puts it over USB (Pictures\Megler\diag), and its name.
constexpr const char* listFile = "update-after.txt";
constexpr const char* listPlace = "Pictures\\Megler\\diag\\update-after.txt";

/// What the setting comes to: as chosen; not chosen, "listed" where the list is there, else "all".
inline Scope scopeOf(const std::string& setting, bool listThere) {
    if (setting == settingAll) return Scope::all;
    if (setting == settingListed) return Scope::listed;
    return listThere ? Scope::listed : Scope::all;
}

/// Whether `name` is an Android package's name: two or more parts joined by dots, each a letter then letters, digits and
/// '_'.
inline bool packageName(const std::string& name) {
    if (name.empty() || name.size() > 255) return false;
    bool start = true;
    int parts = 1;
    for (char c : name) {
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (c == '.') {
            if (start) return false;
            start = true;
            parts++;
        } else if (start) {
            if (!letter) return false;
            start = false;
        } else if (!letter && !(c >= '0' && c <= '9') && c != '_') {
            return false;
        }
    }
    return !start && parts >= 2;
}

/// The list's packages, sorted, each once: a package to a line; blank lines, spaces around a name, a UTF-8 BOM, CR LF, and
/// what follows '#' on a line are passed over, and so is a line that names no package.
inline std::vector<std::string> parseList(const std::string& text) {
    std::vector<std::string> out;
    size_t at = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        const size_t hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        const size_t first = line.find_first_not_of(" \t\r");
        if (first == std::string::npos) continue;
        line = line.substr(first, line.find_last_not_of(" \t\r") + 1 - first);
        if (packageName(line)) out.push_back(line);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

/// Of the outdated apps (library id, Android package), those to update by themselves: every one for "all", those the list
/// names for "listed".
inline std::vector<std::string> pick(const std::vector<std::pair<std::string, std::string>>& outdated, Scope scope,
                                     const std::vector<std::string>& list) {
    std::vector<std::string> ids;
    for (const auto& app : outdated)
        if (scope == Scope::all || std::binary_search(list.begin(), list.end(), app.second)) ids.push_back(app.first);
    return ids;
}

/// What is written down of a version's Update All: nothing, begun (and not seen to its end: Megler was closed in the middle
/// of it), or done.
enum class Record { none, begun, done };

/// The record's file as it reads for `version` ("0.1.0.769 begun", "0.1.0.769 done"): another version's is nothing.
inline Record read(const std::string& text, const std::string& version) {
    if (version.empty()) return Record::none;
    const std::string begun = version + " begun", done = version + " done";
    if (text.compare(0, done.size(), done) == 0) return Record::done;
    if (text.compare(0, begun.size(), begun) == 0) return Record::begun;
    return Record::none;
}

/// And what is written: one line, the last state of the last version's.
inline std::string write(const std::string& version, Record record) {
    return version + (record == Record::done ? " done" : " begun") + "\r\n";
}

/// Whether which apps are outdated is known: the list of the apps' packages has come (not merely its lister answered:
/// separateApps::list() is ready from that answer on, and the packages are put in place a second or two later, after their
/// volumes are looked at -- until then every app's state is unknown, and none is outdated), with no problem, and every APK of
/// the library read. On the HP with 0.1.0.890 (2026-12-14) the decision came 156 ms after the answer, found no app outdated,
/// and wrote the version done: none of the 77 apps was updated.
inline bool known(bool listAnswered, bool listCame, bool listProblem, bool libraryRead) {
    return listAnswered && listCame && !listProblem && libraryRead;
}

struct Facts {
    bool singleApp = false;      // an app's own package: it has no apps to update
    Record record = Record::none; // what is written down for this Megler's version
    bool ready = false;          // Windows has listed the apps' packages, and the library has read every APK
    unsigned outdated = 0;       // the library's apps to update by themselves (separateApps::outdatedIds; for Scope::listed,
                                 // those the testers' list names: pick)
    Scope scope = Scope::all;    // which are updated by themselves (scopeOf)
    bool working = false;        // installs going on, Update All's or any other's
    bool started = false;        // this run started it
    bool seenWorking = false;    // ... and its installs have been seen going on since
    bool appRunning = false;     // an Android app runs in Megler itself: starting or running
    bool placePutOff = false;    // where Megler's apps are kept was asked and put off: an install would ask it again
    int batteryPercent = -1;     // as Windows says it; less than 0 where it does not (a PC)
    bool discharging = false;    // the phone not charging
};

enum class Step {
    none,  // nothing to do now (or ever, for this version)
    wait,  // to do, and waiting for the battery or an app: `why` says so in the Library
    start, // Update All now, and begun written down
    done   // done for this version: written down, not started again
};

struct Decision {
    Step step = Step::none;
    std::string why;
};

inline Decision decide(const Facts& f) {
    if (f.singleApp || f.record == Record::done || !f.ready) return {};
    // Started by this run: done once its installs have been and gone, whatever each came to (an install refused is the
    // Library's to say, not a reason to start again).
    if (f.started) return f.working || !f.seenWorking ? Decision{} : Decision{Step::done, {}};
    // Nothing to update with this version -- none outdated, or all updated already by hand; for "listed", none the list names,
    // or no list -- is done for it too.
    if (f.outdated == 0) return {Step::done, {}};
    if (f.working || f.placePutOff) return {};
    // (In Megler's language: shell/Text.h. The log says it in English, ui/AfterUpdate.cpp.)
    const bool listed = f.scope == Scope::listed;
    if (ownUpdate::waitsForPower(f.batteryPercent, f.discharging))
        return {Step::wait, i18n::plural(listed ? "afterUpdate.listed.waitsForPower" : "afterUpdate.waitsForPower", f.outdated,
                                         {{"minimum", std::to_string(ownUpdate::minimumChargePercent)}, {"percent", std::to_string(f.batteryPercent)}})};
    if (f.appRunning) return {Step::wait, i18n::plural(listed ? "afterUpdate.listed.waitsForApp" : "afterUpdate.waitsForApp", f.outdated)};
    return {Step::start, {}};
}

} // namespace megler::app::afterUpdate
