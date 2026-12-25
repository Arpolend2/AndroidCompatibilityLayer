#include "pch.h"

#include "shell/ReportLogCheck.h"

#include "shell/Strings.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace megler::app::reports {

namespace {

// The worker's numbers (worker/config.py).
constexpr int headerWithin = 20, deviceWithin = 400, minLogLines = 5, maxDayWraps = 31;
constexpr int64_t backwardsMs = 5000, midnightFromMs = 22 * 3600 * 1000, midnightToMs = 2 * 3600 * 1000;
/// "HH:MM:SS.mmm X ": what every line of Megler's begins with.
constexpr size_t timeLength = 15;

bool digit(char c) { return c >= '0' && c <= '9'; }

/// Whether the line begins with a time; `ms` then its milliseconds of the day, -1 where it is no time of day.
bool timeOf(std::string_view line, int64_t& ms) {
    if (line.size() < timeLength || line[2] != ':' || line[5] != ':' || line[8] != '.' || line[12] != ' ' || line[14] != ' ' ||
        line[13] < 'A' || line[13] > 'Z')
        return false;
    for (size_t i : {0, 1, 3, 4, 6, 7, 9, 10, 11})
        if (!digit(line[i])) return false;
    const int h = (line[0] - '0') * 10 + line[1] - '0', m = (line[3] - '0') * 10 + line[4] - '0', s = (line[6] - '0') * 10 + line[7] - '0';
    ms = h > 23 || m > 59 || s > 59 ? -1
                                    : ((h * 60 + m) * 60 + s) * int64_t(1000) + (line[9] - '0') * 100 + (line[10] - '0') * 10 + line[11] - '0';
    return true;
}

/// Each line of `text` (its \n off, its \r left on) to `take`, until it says false.
template <typename Take> void eachLine(std::string_view text, Take take) {
    size_t at = 0;
    for (;;) {
        const size_t nl = text.find('\n', at);
        const bool last = nl == std::string_view::npos;
        if (!take(text.substr(at, (last ? text.size() : nl) - at)) || last) return;
        at = nl + 1;
    }
}

bool starts(std::string_view s, std::string_view with) { return s.substr(0, with.size()) == with; }

/// What `s` begins with of characters `is` takes, taken off it.
template <typename Is> std::string_view run(std::string_view& s, Is is) {
    size_t n = 0;
    while (n < s.size() && is(s[n])) n++;
    const std::string_view out = s.substr(0, n);
    s.remove_prefix(n);
    return out;
}

bool take(std::string_view& s, std::string_view what) {
    if (!starts(s, what)) return false;
    s.remove_prefix(what.size());
    return true;
}

bool digitOrDot(char c) { return digit(c) || c == '.'; }

/// A line of the shell's after its time: "shell: " and what follows, its \r off.
bool shellLine(std::string_view line, std::string_view& rest) {
    int64_t ms;
    if (!timeOf(line, ms)) return false;
    rest = line.substr(timeLength);
    if (!rest.empty() && rest.back() == '\r') rest.remove_suffix(1);
    return take(rest, "shell: ");
}

bool headerLine(std::string_view line, LogHeader& h) {
    std::string_view s;
    if (!shellLine(line, s) || !take(s, "Megler for Windows 10 Mobile ")) return false;
    const std::string_view version = run(s, digitOrDot);
    // Four numbers with dots between them.
    if (version.empty() || !digit(version.front()) || !digit(version.back()) || std::count(version.begin(), version.end(), '.') != 3 ||
        version.find("..") != std::string_view::npos || !take(s, " ("))
        return false;
    std::string_view arch;
    for (std::string_view a : {"ARM64", "ARM", "x64", "x86"})
        if (take(s, a)) {
            arch = a;
            break;
        }
    if (arch.empty() || !take(s, ", ")) return false;
    const std::string_view family = run(s, [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.'; });
    if (family.empty() || !take(s, " ")) return false;
    const std::string_view os = run(s, digitOrDot);
    if (os.empty() || !take(s, ")")) return false;
    if (take(s, ", its package ") && run(s, digitOrDot).empty()) return false;
    if (!s.empty()) return false;
    h = {true, std::string(version), std::string(arch), std::string(family), std::string(os)};
    return true;
}

/// A line that says Megler went to sleep or came back: the clock may have gone on a day beside it.
bool sleepLine(std::string_view line) {
    for (std::string_view word : {"shell: app: suspending", "shell: app: resuming", "shell: app: launched", "shell: app: leaving the background"})
        if (line.find(word) != std::string_view::npos) return true;
    static constexpr std::string_view gives = "shell: app: Windows gives ";
    for (size_t at = line.find(gives); at != std::string_view::npos; at = line.find(gives, at + 1)) {
        std::string_view s = line.substr(at + gives.size());
        if (!run(s, digit).empty() && starts(s, " ms to suspend")) return true;
    }
    return false;
}

bool blank(std::string_view line) { return line.find_first_not_of(" \t\r\v\f") == std::string_view::npos; }

} // namespace

LogHeader logHeader(std::string_view text) {
    LogHeader h;
    int lines = 0;
    eachLine(text, [&](std::string_view line) { return !headerLine(line, h) && ++lines < headerWithin; });
    return h;
}

bool isMeglerLog(const std::string& name) {
    std::string_view s = name;
    if (const size_t slash = s.rfind('/'); slash != std::string_view::npos) s.remove_prefix(slash + 1);
    if (!take(s, "megler")) return false;
    if (take(s, ".prev")) run(s, digit);
    return s == ".log";
}

std::string meglerLogProblem(std::string_view text) {
    int64_t all = 0, stamped = 0, previous = -1;
    int wraps = 0;
    std::string_view before;
    std::string problem;
    eachLine(text, [&](std::string_view line) {
        if (blank(line)) return true;
        int64_t ms = 0;
        const bool timed = timeOf(line, ms);
        if (!all++ && !timed) problem = "its first line has no time";
        if (timed) {
            stamped++;
            if (ms < 0) problem = "a time that is no time of day";
            if (problem.empty() && previous >= 0 && ms < previous - backwardsMs) {
                const bool overMidnight = previous >= midnightFromMs && ms <= midnightToMs;
                if (!(overMidnight || sleepLine(before) || sleepLine(line)) || ++wraps > maxDayWraps) problem = "its time goes back";
            }
            previous = ms;
            before = line;
        }
        return problem.empty();
    });
    if (!problem.empty()) return problem;
    if (!all) return "it is empty";
    if (stamped < minLogLines || stamped * 10 < all * 3)
        return format("%lld of its %lld lines have a time", (long long)stamped, (long long)all);
    if (!logHeader(text).found) return "Megler's header is not among its first lines";
    return std::string();
}

bool logHasDevice(std::string_view text, const std::string& manufacturer, const std::string& model, int64_t ramMb) {
    std::string want = manufacturer + " " + model;
    while (!want.empty() && want.back() == ' ') want.pop_back();
    while (!want.empty() && want.front() == ' ') want.erase(want.begin());
    bool is = false;
    int lines = 0;
    eachLine(text, [&](std::string_view line) {
        std::string_view s;
        static constexpr std::string_view memory = " of memory, ", free = " of it free";
        if (shellLine(line, s) && take(s, "phone: ") && s.size() > free.size() && s.substr(s.size() - free.size()) == free) {
            // "<device>, 1.88 GB of memory, 1.17 GB of it free"
            const size_t at = s.rfind(memory);
            const size_t comma = at == std::string_view::npos ? at : s.rfind(", ", at);
            if (comma != std::string_view::npos && comma > 0) {
                std::string_view amount = s.substr(comma + 2, at - comma - 2);
                const std::string number(run(amount, digitOrDot));
                double mb = -1;
                if (amount == " GB") mb = 1024;
                else if (amount == " MB") mb = 1;
                else if (amount == " KB") mb = 1.0 / 1024;
                else if (amount == " TB") mb = 1024.0 * 1024;
                else if (amount == " bytes") mb = 1.0 / (1024 * 1024);
                if (!number.empty() && mb > 0) {
                    mb *= atof(number.c_str());
                    const std::string_view said = s.substr(0, comma);
                    is = (said == want || starts(said, want + " (")) && std::fabs(mb - double(ramMb)) <= std::max(64.0, 0.06 * mb);
                    return false; // the first such line decides
                }
            }
        }
        return ++lines < deviceWithin;
    });
    return is;
}

bool logOpensApp(std::string_view text, const std::string& package) {
    bool opens = false;
    eachLine(text, [&](std::string_view line) {
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const size_t at = line.find("shell: ");
        if (at == std::string_view::npos) return true;
        std::string_view s = line.substr(at + 7);
        if (take(s, "app package: opening ")) {
            opens = s == package;
        } else if (take(s, "app package: this is ")) {
            opens = starts(s, package + "'s own package");
        } else if (take(s, "session: starting ")) {
            opens = !run(s, [](char c) { return c != ' '; }).empty() && take(s, " (") && take(s, package) && (starts(s, ",") || starts(s, ")"));
        }
        return !opens;
    });
    return opens;
}

} // namespace megler::app::reports
