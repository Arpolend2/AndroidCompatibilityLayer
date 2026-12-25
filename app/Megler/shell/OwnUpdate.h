// Megler's own update, as its screens tell of it (ui/Ota.cpp, which downloads it from GitHub; tested by
// core/tests/mg_shell_windows.cpp): how fast its download comes, how long it has left, and the line that says both.
//
// A newer Megler taken in the dialog that offered it was downloaded with nothing said of it but in a card of the Library:
// what had come of how much, no speed, and nothing on another tab (the owner's word, 2026-11-14). The download's dialog
// and the Library's card say this line now.
//
// And the way round a download that is too slow, the file fetched with the browser by its direct link and put into
// Pictures\Megler (shell/AppPackage.h, installCopiedUpdate): which names there are Megler's packages for one Windows and
// processor, whether a file ends as a whole package does, how the folder is named to its owner, and the text that says
// what to do.
//
// In Megler's language (shell/Text.h): the keys time.*, download.*, ownUpdate.*.
#pragma once

#include "shell/Strings.h"
#include "shell/Text.h"

#include <cstdint>
#include <deque>
#include <string>
#include <utility>

namespace megler::app::ownUpdate {

/// How fast a download comes: the mean over its last five seconds, of what had come at moments of one clock (milliseconds).
class Speed {
public:
    /// What is older than this is not this moment's speed; nothing coming for as long is a download that stands.
    static constexpr uint64_t windowMs = 5000;
    /// Moments closer than this are one (a fast download's chunks come hundreds to the second).
    static constexpr uint64_t apartMs = 250;
    /// The speed is said once this much time is measured.
    static constexpr uint64_t enoughMs = 1000;

    void reset() { samples_.clear(); }

    /// `bytes` had come in all at `ms`.
    void add(uint64_t ms, uint64_t bytes) {
        if (!samples_.empty() && ms < samples_.back().first) ms = samples_.back().first;
        // After a pause the speed is measured anew: the pause is not how fast it comes now.
        if (!samples_.empty() && ms - samples_.back().first >= windowMs) samples_.clear();
        if (samples_.size() >= 2 && ms - samples_[samples_.size() - 2].first < apartMs) {
            samples_.back() = {ms, bytes};
        } else {
            samples_.emplace_back(ms, bytes);
        }
        while (samples_.size() > 2 && ms - samples_[1].first >= windowMs) samples_.pop_front();
    }

    /// Bytes a second at `ms`: 0 where nothing has come for five seconds, less than 0 while it is not known yet.
    double at(uint64_t ms) const {
        if (samples_.empty()) return -1;
        if (ms >= samples_.back().first && ms - samples_.back().first >= windowMs) return 0;
        const uint64_t span = samples_.back().first - samples_.front().first;
        if (samples_.size() < 2 || span < enoughMs) return -1;
        return double(samples_.back().second - samples_.front().second) * 1000.0 / double(span);
    }

private:
    std::deque<std::pair<uint64_t, uint64_t>> samples_; // (milliseconds, bytes come by then), oldest first
};

/// The time `seconds` are, as what a download has left is told: "less than a minute", "about 4 minutes", "about 2 hours
/// 5 minutes".
inline std::string timeLeft(double seconds) {
    if (seconds < 60) return i18n::t("time.lessThanMinute");
    if (seconds >= 24 * 3600.0) return i18n::t("time.moreThanDay");
    const unsigned minutes = unsigned((seconds + 30) / 60), hours = minutes / 60, rest = minutes % 60;
    if (!hours) return i18n::plural("time.aboutMinutes", minutes);
    if (!rest) return i18n::plural("time.aboutHours", hours);
    return i18n::t("time.hoursAndMinutes", {{"hours", i18n::plural("time.aboutHours", hours)}, {"minutes", i18n::plural("time.andMinutes", rest)}});
}

/// A download in a line: "12.3 MB of 371 MB (3%), 1.25 MB/s, about 5 minutes left". `total` 0: not known; `bytesPerSecond`
/// as Speed::at gives it.
inline std::string progressLine(uint64_t got, uint64_t total, double bytesPerSecond) {
    std::string line = formattedByteCount(got);
    if (total)
        line = i18n::t("download.ofTotal", {{"got", line},
                                            {"total", formattedByteCount(total)},
                                            {"percent", std::to_string(unsigned(got >= total ? 100 : got * 100 / total))}});
    if (bytesPerSecond >= 1) {
        line += ", " + i18n::t("download.speed", {{"size", formattedByteCount(uint64_t(bytesPerSecond))}});
        if (total > got) line += ", " + i18n::t("download.left", {{"time", timeLeft(double(total - got) / bytesPerSecond)}});
    } else if (bytesPerSecond >= 0) {
        line += ", " + i18n::t("download.nothingComing");
    }
    return line;
}

/// What a Megler's packages are named after (docs/RELEASES.md: Megler_<version>_<suffix>.appx), the asset of a release it
/// takes and the files of Pictures\Megler it installs: `family` the device's (AnalyticsInfo's DeviceFamily: "Windows.Mobile",
/// "Windows.Desktop", "Windows.Xbox"), `arch` its own package's processor ("arm", "arm64", "x64", "x86"), `onArm64` a 32-bit
/// ARM Megler on Windows on 64-bit ARM, `edgeIdentity` an Xbox build with Microsoft Edge's identity (MEGLER_XBOX_EDGE_IDENTITY,
/// docs/XBOX.md). An Xbox takes the Xbox's package whichever x64 Megler it runs (the desktop's too: its update makes it the
/// Xbox's, of the same identity), and only it: never the computers' _x64; a build with Edge's identity only its own
/// Xbox-Edge_x64, whose identity no other package has. Empty: none (the update is not looked for).
inline std::string packageSuffix(const std::string& family, const std::string& arch, bool onArm64, bool edgeIdentity) {
    if (family == "Windows.Xbox") return arch != "x64" ? std::string() : edgeIdentity ? "Xbox-Edge_x64" : "Xbox_x64";
    if (arch == "arm") {
        // The phone's own; a 32-bit ARM Megler on desktop Windows takes that Windows's: an ARM64 computer's, which runs it,
        // or Windows RT's tablets', build 15035 on 32-bit ARM (tools/build-appx.sh --rt).
        if (family == "Windows.Mobile") return "ARM";
        return family != "Windows.Desktop" ? std::string() : onArm64 ? "ARM64" : "RT_ARM";
    }
    if (arch == "arm64") return "ARM64";
    if (arch == "x64") return "x64";
    if (arch == "x86") return "x86";
    return {};
}

/// The version in the name of a package of Megler for the Windows and processor `suffix` says ("ARM", "x64", "RT_ARM"):
/// "0.1.0.700" of "Megler_0.1.0.700_ARM.appx" (or .msix), and of what a browser names a second download of it,
/// "Megler_0.1.0.700_ARM (1).appx". Empty for any other name: another suffix's ("Megler_0.1.0.700_RT_ARM.appx" is not
/// ARM's, nor "..._ARM64.appx"), a download that is not over (".appx.part", ".crdownload"), a version that is not four
/// numbers; and for no suffix.
inline std::string versionInName(const std::string& name, const std::string& suffix) {
    const std::string head = "Megler_";
    if (suffix.empty() || name.compare(0, head.size(), head) != 0) return {};
    size_t at = head.size();
    for (int part = 0; part < 4; part++) {
        const size_t from = at;
        while (at < name.size() && name[at] >= '0' && name[at] <= '9') at++;
        if (at == from || at - from > 9) return {};
        if (part == 3) break;
        if (at >= name.size() || name[at] != '.') return {};
        at++;
    }
    const std::string version = name.substr(head.size(), at - head.size());
    if (name.compare(at, suffix.size() + 1, "_" + suffix) != 0) return {};
    at += suffix.size() + 1;
    // " (1)", "(2)": a browser's mark on a file saved beside one of the same name.
    size_t mark = at;
    if (mark < name.size() && name[mark] == ' ') mark++;
    if (mark < name.size() && name[mark] == '(') {
        size_t digit = mark + 1;
        while (digit < name.size() && name[digit] >= '0' && name[digit] <= '9') digit++;
        if (digit > mark + 1 && digit < name.size() && name[digit] == ')') at = digit + 1;
    }
    const std::string ending = name.substr(at);
    return ending == ".appx" || ending == ".msix" ? version : std::string();
}

/// Whether a file whose last `size` bytes are `tail` ends as a zip archive does, and so as a whole package: with the
/// archive's end record ("PK\5\6", 22 bytes and its comment, which reaches the file's end). A file still being copied --
/// its size set first, its end not written yet -- or cut short does not.
inline bool endsAsZip(const unsigned char* tail, size_t size) {
    if (!tail || size < 22) return false;
    for (size_t at = size - 22;; at--) {
        if (tail[at] == 'P' && tail[at + 1] == 'K' && tail[at + 2] == 5 && tail[at + 3] == 6 &&
            at + 22 + (size_t(tail[at + 20]) | size_t(tail[at + 21]) << 8) == size)
            return true;
        if (!at) return false;
    }
}

/// Pictures\Megler at `path`, as its owner finds it: on a phone as the phone's File Explorer shows the way to it ("This
/// device", or "SD card" for a folder that is not on C:), on a computer the path itself.
inline std::string folderPlace(const std::string& path, bool phone) {
    if (!phone) return path.empty() ? i18n::t("ownUpdate.folder") : path;
    const bool card = path.size() >= 2 && path[1] == ':' && path[0] != 'C' && path[0] != 'c';
    return i18n::t("ownUpdate.folderOnPhone", {{"root", i18n::t(card ? "ownUpdate.sdCard" : "ownUpdate.thisDevice")}});
}

/// What the dialog of a newer Megler fetched with the browser says (ui/Ota.cpp; its buttons are Download and Copy Link):
/// the package `file` of `size` bytes, its direct link `url` on a line of its own, and what to do with the file -- it goes
/// to `place` (folderPlace), where Megler finds it.
inline std::string browserText(const std::string& file, const std::string& url, uint64_t size, const std::string& place, bool phone) {
    const std::string sized = file + (size ? " (" + formattedByteCount(size) + ")" : std::string());
    std::string text = i18n::t("ownUpdate.browser.link", {{"file", sized}, {"url", url}}) + "\n\n";
    text += i18n::t("ownUpdate.browser.step1") + "\n";
    text += i18n::t(phone ? "ownUpdate.browser.step2.phone" : "ownUpdate.browser.step2.computer", {{"place", place}}) + "\n";
    text += i18n::t("ownUpdate.browser.step3") + "\n\n";
    if (phone) text += i18n::t("ownUpdate.browser.usb") + " ";
    text += i18n::t("ownUpdate.browser.looks");
    return text;
}

/// The battery under which Megler's own update is not installed while the phone is not charging, in percent. Windows
/// replaces a package in steps, and a phone that runs flat between them can be left with neither Megler: a user's phone
/// that ran flat around Megler's update from 0.1.0.699 to 734 closed Megler at every start after it, then kept 699
/// registered with no data and no way to remove it, and refused to install Megler again with 0x8103010D, "Adding a tile
/// failed" (issue #29). Windows 10 Mobile turns its battery saver on at 20%.
constexpr int minimumChargePercent = 20;

/// Whether Megler's own update waits for power: the battery under minimumChargePercent and discharging. Not when the
/// phone is plugged in, nor where Windows says no battery or no percent (a PC's, or under 0).
inline bool waitsForPower(int percent, bool discharging) { return discharging && percent >= 0 && percent < minimumChargePercent; }

/// What is said of Megler `version`'s update that waits for power, the battery at `percent`.
inline std::string powerWaitText(const std::string& version, int percent) {
    return i18n::t("ownUpdate.waitsForPower",
                   {{"version", version}, {"percent", std::to_string(percent)}, {"minimum", std::to_string(minimumChargePercent)}});
}

} // namespace megler::app::ownUpdate
