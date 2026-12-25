// Personal data taken out of a log (and of a report's comment) before it leaves the device: the rules the project's
// worker applies again (docs/REPORTS.md), from the one JSON file both sides read (megler-reports/inbox's
// shared/scrub-rules.json), made into shell/ReportScrubRules.h by tools/report-scrub-rules.py. Each piece found is
// replaced by "[removed:<kind>]".
#pragma once

#include <string>
#include <string_view>

namespace megler::app::reports::scrub {

/// One line, without its end; `removed` counts each piece taken out.
std::string line(std::string_view text, unsigned& removed);
/// A whole text, line by line, its line ends kept.
std::string text(std::string_view text, unsigned& removed);
/// The same with every rule run on every line (`prefilter` false): the tests compare it with text(), which runs a rule only
/// on a line that has what a value it removes stands by.
std::string textWith(std::string_view text, unsigned& removed, bool prefilter);
/// The rules' version, as their file says it.
const char* rulesVersion();

} // namespace megler::app::reports::scrub
