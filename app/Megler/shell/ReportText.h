// The compatibility reports' words on Megler's screens (docs/REPORTS.md): Megler's texts (shell/Text.h) under "report.", in
// every language Megler has. The first of Megler's screens to be translated, through a table of their own; that table is
// now app/Megler/strings/<language>.json's "report." keys, and this is the name its callers know it by.
#pragma once

#include "shell/Text.h"

#include <string>
#include <string_view>

namespace megler::app::reportText {

/// The language the texts are in (shell/Text.h, i18n::language).
inline const std::string& language() { return i18n::language(); }

/// The text of "report.<key>" in the language; `{name}` in it replaced by each value given for that name.
inline std::string t(std::string_view key) { return i18n::t("report." + std::string(key)); }
inline std::string t(std::string_view key, const i18n::Values& values) { return i18n::t("report." + std::string(key), values); }

} // namespace megler::app::reportText
