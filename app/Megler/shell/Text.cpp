#include "pch.h"

#include "shell/Text.h"

#include "shell/Strings.h"

#include <winrt/Windows.System.UserProfile.h>

#include <algorithm>
#include <cstring>
#include <mutex>

// The tables, written by tools/strings-gen.py into the build's own folder.
#include "TextData.h"

namespace megler::app::i18n {

namespace {

const data::Language* find(const std::string& tag) {
    for (const data::Language& l : data::languages)
        if (tag == l.tag) return &l;
    return nullptr;
}

/// The text of `key` in the language `l`, or null.
const char* lookup(const data::Language* l, std::string_view key) {
    if (!l) return nullptr;
    const data::Entry* begin = l->entries;
    const data::Entry* end = l->entries + l->count;
    const data::Entry* at = std::lower_bound(begin, end, key, [](const data::Entry& e, std::string_view k) {
        return std::string_view(e.key) < k;
    });
    return at != end && key == at->key ? at->value : nullptr;
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

/// A tag's subtags, lower case: "zh-Hans-CN" -> zh, hans, cn.
std::vector<std::string> subtags(std::string_view tag) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i <= tag.size(); i++)
        if (i == tag.size() || tag[i] == '-' || tag[i] == '_') {
            if (i > start) out.push_back(lower(tag.substr(start, i - start)));
            start = i + 1;
        }
    return out;
}

std::string gLanguage;
std::string gSetting; // Settings' choice, as choose() was told it
std::mutex gLanguageMutex;
thread_local int tEnglish = 0;

/// The language this thread's texts are in now.
const std::string& current() {
    static const std::string en = "en";
    return tEnglish > 0 ? en : language();
}

std::string replaced(std::string s, const Values& values) {
    for (const auto& [name, value] : values) {
        const std::string mark = "{" + name + "}";
        for (size_t at = s.find(mark); at != std::string::npos; at = s.find(mark, at + value.size())) s.replace(at, mark.size(), value);
    }
    return s;
}

} // namespace

const std::vector<std::string>& languages() {
    static const std::vector<std::string> tags = [] {
        std::vector<std::string> out;
        for (const data::Language& l : data::languages) out.emplace_back(l.tag);
        return out;
    }();
    return tags;
}

std::string nativeName(const std::string& tag) {
    const char* name = lookup(find(tag), "language.name");
    return name ? name : tag;
}

std::string match(std::string_view bcp47) {
    const std::vector<std::string> parts = subtags(bcp47);
    if (parts.empty()) return {};
    // The whole tag first (pt-BR, zh-CN), then by its language alone (ru-RU -> ru, pt-PT -> pt-BR).
    for (const std::string& tag : languages())
        if (lower(tag) == lower(bcp47)) return tag;
    if (parts[0] == "zh") {
        // Simplified: the script Hans, or no script and a region that writes it (China, Singapore) or none.
        bool hans = false, hant = false;
        for (size_t i = 1; i < parts.size(); i++) {
            if (parts[i] == "hans") hans = true;
            if (parts[i] == "hant" || parts[i] == "tw" || parts[i] == "hk" || parts[i] == "mo") hant = true;
        }
        if (hant && !hans) return {};
    }
    for (const std::string& tag : languages())
        if (subtags(tag)[0] == parts[0]) return tag;
    return {};
}

std::string pick(const std::string& setting, const std::vector<std::string>& preferred) {
    if (!setting.empty() && setting != "system") {
        const std::string chosen = match(setting);
        if (!chosen.empty()) return chosen;
    }
    for (const std::string& tag : preferred) {
        const std::string chosen = match(tag);
        if (!chosen.empty()) return chosen;
    }
    return "en";
}

std::vector<std::string> windowsLanguages() {
    std::vector<std::string> out;
    try {
        for (auto const& tag : winrt::Windows::System::UserProfile::GlobalizationPreferences::Languages()) out.push_back(narrow(std::wstring(tag)));
    } catch (...) {
    }
    return out;
}

const std::string& language() {
    std::lock_guard<std::mutex> lock(gLanguageMutex);
    if (gLanguage.empty()) gLanguage = pick(gSetting, windowsLanguages());
    return gLanguage;
}

void choose(const std::string& setting) {
    std::lock_guard<std::mutex> lock(gLanguageMutex);
    gSetting = setting;
    gLanguage.clear();
}

void setLanguage(const std::string& tag) {
    std::lock_guard<std::mutex> lock(gLanguageMutex);
    gLanguage = tag;
}

InEnglish::InEnglish() { tEnglish++; }
InEnglish::~InEnglish() { tEnglish--; }

std::string t(std::string_view key) {
    const char* s = lookup(find(current()), key);
    if (!s) s = lookup(&data::languages[0], key);
    return s ? std::string(s) : std::string(key);
}

std::string t(std::string_view key, const Values& values) { return replaced(t(key), values); }

std::string plural(std::string_view key, long long n, const Values& values) {
    const std::string& tag = current();
    std::string base(key);
    const char* s = lookup(find(tag), base + "#" + pluralCategory(tag, n));
    if (!s) s = lookup(find(tag), base + "#other");
    if (!s) s = lookup(&data::languages[0], base + "#" + pluralCategory("en", n));
    if (!s) s = lookup(&data::languages[0], base + "#other");
    Values all = values;
    all.emplace_back("n", std::to_string(n));
    return replaced(s ? std::string(s) : base, all);
}

const char* pluralCategory(const std::string& tag, long long n) {
    const std::string lang = subtags(tag).empty() ? std::string() : subtags(tag)[0];
    const long long a = n < 0 ? -n : n;
    if (lang == "ru" || lang == "uk") {
        if (a % 10 == 1 && a % 100 != 11) return "one";
        if (a % 10 >= 2 && a % 10 <= 4 && (a % 100 < 12 || a % 100 > 14)) return "few";
        return "many";
    }
    if (lang == "fr" || lang == "pt") return a <= 1 ? "one" : "other";
    if (lang == "vi" || lang == "zh" || lang == "ja" || lang == "ko") return "other";
    if (lang == "en" || lang == "de" || lang == "es" || lang == "it" || lang == "nl") return a == 1 ? "one" : "other";
    return "other";
}

std::vector<std::string> pluralCategories(const std::string& tag) {
    const std::string lang = subtags(tag).empty() ? std::string() : subtags(tag)[0];
    if (lang == "ru" || lang == "uk") return {"one", "few", "many"};
    if (lang == "vi" || lang == "zh" || lang == "ja" || lang == "ko") return {"other"};
    if (lang == "en" || lang == "de" || lang == "es" || lang == "it" || lang == "nl" || lang == "fr" || lang == "pt") return {"one", "other"};
    return {};
}

std::vector<std::pair<std::string, std::string>> entries(const std::string& tag) {
    std::vector<std::pair<std::string, std::string>> out;
    if (const data::Language* l = find(tag))
        for (unsigned i = 0; i < l->count; i++) out.emplace_back(l->entries[i].key, l->entries[i].value);
    return out;
}

std::vector<std::string> placeholders(std::string_view text) {
    std::vector<std::string> out;
    for (size_t open = text.find('{'); open != std::string_view::npos; open = text.find('{', open + 1)) {
        const size_t close = text.find('}', open + 1);
        if (close == std::string_view::npos) break;
        const std::string_view name = text.substr(open + 1, close - open - 1);
        const bool word = !name.empty() && std::all_of(name.begin(), name.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        });
        if (word) out.emplace_back(name);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

} // namespace megler::app::i18n
