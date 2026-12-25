// What the inbox's worker asks of a log before it believes it is Megler's (megler-reports/inbox's worker/logcheck.py,
// protocol-v1.md section 9), asked here first: the worker says nothing back, so a report it would refuse is not sent, and
// its form says why. Every log of a report must begin with a line that has a time, have a time on three lines in ten and
// on five at the least, times that go back only over midnight or a suspension, and Megler's header among its first 20
// lines; the main one's header and device line must be what report.json says, and an app's must open the app.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace megler::app::reports {

/// Megler's header line: "shell: Megler for Windows 10 Mobile 0.1.0.844 (ARM, Windows.Mobile 10.0.15254.603), its
/// package 0.1.844.1".
struct LogHeader {
    bool found = false;
    std::string version, arch, family, osVersion;
};
/// The header among the first 20 lines.
LogHeader logHeader(std::string_view text);

/// Whether a file of that name (its folder aside) is one of Megler's logs, which must pass mainLogProblem: megler.log,
/// megler.prev.log, megler.prev2.log.
bool isMeglerLog(const std::string& name);
/// Why the worker would refuse it, in English for the log ("the first line has no time"); empty when it would not.
std::string meglerLogProblem(std::string_view text);

/// Whether the first "phone:" line of the first 400 is this device's, its memory within 6 % (64 MB at the least).
bool logHasDevice(std::string_view text, const std::string& manufacturer, const std::string& model, int64_t ramMb);
/// Whether the log opens the Android app `package`.
bool logOpensApp(std::string_view text, const std::string& package);

} // namespace megler::app::reports
