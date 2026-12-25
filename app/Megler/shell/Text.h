// Megler's own words on its screens, in the user's language (docs/I18N.md): a table of keys to texts, one file of them for
// each language in app/Megler/strings/<tag>.json, compiled in (tools/strings-gen.py). English is the source and the
// fallback of a key a language lacks; a key no language has shows as itself, a mistake that is seen.
//
// The language: Settings' choice (settings::uiLanguage, told by App.cpp through choose() once the settings are read) where it
// names one Megler has, else the first of Windows' preferred languages (GlobalizationPreferences.Languages) that Megler has,
// else English. Chosen once a process: a change in Settings counts from Megler's next start. Plain C++ and WinRT's
// GlobalizationPreferences, nothing else of the shell's: any of the shell's files a test program builds can say its texts
// through it.
//
// Not through here: the log, which stays English (it is read by the project and the report worker), Android apps' own
// texts, and the report texts the protocol fixes (report.json, the public header: docs/REPORTS.md).
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace megler::app::i18n {

/// `{name}` in a text, and the value it is replaced by.
using Values = std::vector<std::pair<std::string, std::string>>;

/// The languages Megler's texts are in, as BCP 47 tags (en, ru, de, es, pt-BR, fr, vi, zh-CN): English first.
const std::vector<std::string>& languages();
/// A language's name in itself ("Русский"), as its file has it (language.name).
std::string nativeName(const std::string& tag);

/// The language of this process's texts (one of languages()): Settings' choice as choose() was told it, else Windows'.
const std::string& language();
/// Settings' choice (settings::uiLanguage: a tag, "" or "system" for Windows'), told once the settings are read (App.cpp):
/// the language is chosen again with it. A text asked for before goes by Windows' languages alone.
void choose(const std::string& setting);
/// For the tests: the language set; "" chooses it again.
void setLanguage(const std::string& tag);

/// Which of Megler's languages a BCP 47 tag of Windows' is: ru for ru-RU, pt-BR for pt-BR or pt or pt-PT, zh-CN for zh-CN,
/// zh-Hans-CN, zh-SG (not for zh-TW, zh-HK, zh-Hant: Traditional); "" for one Megler has not.
std::string match(std::string_view bcp47);
/// The language for a Settings choice ("" or "system": Windows') and Windows' preferred languages in their order.
std::string pick(const std::string& setting, const std::vector<std::string>& preferred);
/// Windows' preferred languages, as Windows lists them (none where it cannot say).
std::vector<std::string> windowsLanguages();

/// The text of `key` in the language.
std::string t(std::string_view key);
/// ... with each `{name}` replaced by its value.
std::string t(std::string_view key, const Values& values);
/// The form of the plural `key` for the count `n` in the language (CLDR's integer rules), `{n}` and the values put in.
std::string plural(std::string_view key, long long n, const Values& values = {});

/// While one lives, this thread's texts are English, whatever the language: for a log line made of a screen's words (a
/// page's title), the log staying English.
class InEnglish {
public:
    InEnglish();
    ~InEnglish();
    InEnglish(const InEnglish&) = delete;
    InEnglish& operator=(const InEnglish&) = delete;
};
/// `make()` in English: InEnglish around it.
template <typename F> auto english(F make) {
    InEnglish e;
    return make();
}

/// The CLDR plural category of the integer `n` in a language: "one", "few", "many" or "other".
const char* pluralCategory(const std::string& tag, long long n);
/// The categories a language's plurals are written in: en "one other", ru "one few many", vi and zh-CN "other". Empty for a
/// language whose rules Megler has not (the tests then say so).
std::vector<std::string> pluralCategories(const std::string& tag);

/// For the tests: a language's entries as its file has them, a plural's forms as "key#category".
std::vector<std::pair<std::string, std::string>> entries(const std::string& tag);
/// For the tests: the `{name}`s in a text, sorted, once each.
std::vector<std::string> placeholders(std::string_view text);

} // namespace megler::app::i18n
