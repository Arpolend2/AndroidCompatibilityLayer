#include "pch.h"

#include "shell/ReportScrub.h"

#include "shell/ReportScrubRules.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <regex>
#include <vector>

namespace megler::app::reports::scrub {

namespace {

// MARK: Lines a rule cannot change
//
// Each rule's regex is run over a line only where the line has what a value the rule removes must stand by: a key word, a
// '@', a run of digits and dots that is an address... A rule that would find nothing to remove leaves the line as it was
// whether it is run or not, so these change nothing but the time: a log of 8 MB has ten of its 35 rules' words on a line
// in a hundred, and every line has the dots and colons of its time. The tests run every case and a phone's log both ways
// and compare (prefilter=false). A rule not named here is run on every line.

bool isHex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

/// Four dotted numbers in a row: what ipv4's `only` needs.
bool dottedQuad(std::string_view s) {
    for (size_t i = 0; i < s.size(); i++) {
        if (!isDigit(s[i])) continue;
        size_t at = i;
        int numbers = 0;
        for (;;) {
            size_t digits = 0;
            while (at < s.size() && isDigit(s[at])) at++, digits++;
            if (!digits) break;
            numbers++;
            if (numbers >= 4) return true;
            if (at < s.size() && s[at] == '.') at++;
            else break;
        }
        i = at;
    }
    return false;
}

/// Six pairs of hex digits joined by ':' or '-': what mac's `only` needs.
bool macRun(std::string_view s) {
    for (size_t i = 0; i + 17 <= s.size(); i++) {
        bool ok = true;
        for (int pair = 0; pair < 6 && ok; pair++) {
            const size_t at = i + size_t(pair) * 3;
            ok = isHex(s[at]) && isHex(s[at + 1]) && (pair == 5 || s[at + 2] == ':' || s[at + 2] == '-');
        }
        if (ok) return true;
    }
    return false;
}

/// "2xxx:...:" or "3xxx:...:": what ipv6's `only` needs (a first group of four hex digits from 2 or 3, then two colons).
bool ipv6Start(std::string_view s) {
    for (size_t i = 0; i + 6 <= s.size(); i++) {
        if ((s[i] != '2' && s[i] != '3') || !isHex(s[i + 1]) || !isHex(s[i + 2]) || !isHex(s[i + 3]) || s[i + 4] != ':') continue;
        size_t at = i + 5, digits = 0;
        while (at < s.size() && digits < 4 && isHex(s[at])) at++, digits++;
        if (at < s.size() && s[at] == ':') return true;
    }
    return false;
}

struct Prefilter {
    const char* id;
    /// Every group's words: the line has one of each. A group of a rule that ignores case is looked for in the lower-cased line.
    std::vector<std::vector<const char*>> groups;
    bool (*special)(std::string_view) = nullptr;
};

const std::vector<Prefilter>& prefilters() {
    static const std::vector<const char*> secretWords = {"token", "secret", "password", "passwd", "auth", "session",
                                                         "cookie", "bearer", "apikey", "api_key", "signature", "credential"};
    static const std::vector<const char*> accountWords = {"user", "login", "nick", "account", "display", "full", "first",
                                                          "last", "real", "screen", "player", "owner", "mail"};
    static const std::vector<Prefilter> all = {
        {"json-secret", {{"\""}, secretWords}},
        {"kv-secret", {{"="}, secretWords}},
        {"colon-secret", {{":"}, {"token", "session", "password", "passwd", "secret", "api"}}},
        {"cookie-header", {{"cookie"}}},
        {"json-account", {{"\""}, {"user", "login", "nick", "account", "display", "full", "first", "last", "real", "screen", "player",
                                   "owner", "name", "mail"}}},
        {"kv-account", {{"="}, accountWords}},
        {"account-id", {{"=", ":"}, {"dbid", "user", "account", "player", "member", "customer", "profile", "gaia"}}},
        {"uid", {{"uid"}}},
        {"fcm-token", {{":APA91b"}}},
        {"google-token", {{"ya29.", "1//0", "aas_et/", "oauth2rt_1/", "AIza"}}},
        {"github-token", {{"ghp_", "gho_", "ghu_", "ghs_", "ghr_", "github_pat_"}}},
        {"jwt", {{"eyJ"}}},
        {"bearer", {{"bearer"}}},
        {"email", {{"@"}}},
        {"android-id", {{"android", "ssaid"}}},
        {"ad-id", {{"gaid", "oaid", "adid", "aaid", "idfa", "advertising", "google", "ad_id", "ad id", "ad-id"}}},
        {"device-id", {{"device", "udid", "distinct", "install", "uuid", "instance", "cuid", "hwid", "hardware", "unique"}}},
        {"imei", {{"imei", "meid", "esn"}}},
        {"sim-kv", {{"imsi", "icc", "sim", "subscriber"}}},
        {"megler-sim", {{"sim"}}},
        {"serial", {{"serial"}}},
        {"system-id", {{"system", "idhash", "id_hash", "id hash", "id-hash"}}},
        {"mac", {}, macRun},
        {"volume-guid", {{"volume{"}}},
        {"ipv4", {}, dottedQuad},
        {"ipv6", {}, ipv6Start},
        {"phone-kv", {{"phone", "msisdn", "tel", "mobile"}}},
        {"phone-intl", {{"+"}}},
        {"ssid", {{"ssid", "wifi", "network"}}},
        {"megler-wifi", {{"wifi: "}}},
        {"windows-user", {{"users"}}},
        {"device-name", {{" named \""}}},
        {"location", {{"lat", "lng", "lon"}}},
    };
    return all;
}

struct Compiled {
    const rules::Rule* rule;
    std::regex pattern;
    bool hasOnly = false, hasKeep = false;
    std::regex only, keep;
    const Prefilter* prefilter = nullptr;
    std::string replacement;
};

std::regex::flag_type flagsOf(bool icase) { return std::regex::ECMAScript | std::regex::optimize | (icase ? std::regex::icase : std::regex::flag_type(0)); }

struct Engine {
    std::vector<Compiled> rules;
    std::regex alwaysKeep;
    bool hasEchoBoundary = false;
    std::regex echoBoundary;
    bool hasProtect = false;
    std::regex protect;
    std::vector<std::string> echoKinds;

    /// Whether `line` is one the rules leave whole (Megler's header and device lines).
    bool isProtected(const std::string& line) const { return hasProtect && std::regex_search(line, protect); }

    Engine() {
        alwaysKeep = std::regex(rules::alwaysKeep, flagsOf(false));
        if (rules::protect) {
            hasProtect = true;
            protect = std::regex(rules::protect, flagsOf(false));
        }
        if (rules::echoBoundary) {
            hasEchoBoundary = true;
            echoBoundary = std::regex(rules::echoBoundary, flagsOf(false));
        }
        for (const char* const* k = rules::echoKinds; *k; k++) echoKinds.push_back(*k);
        for (const rules::Rule& r : rules::all) {
            Compiled c;
            c.rule = &r;
            c.pattern = std::regex(r.pattern, flagsOf(r.icase));
            if (r.only) c.hasOnly = true, c.only = std::regex(r.only, flagsOf(r.icase));
            if (r.keep) c.hasKeep = true, c.keep = std::regex(r.keep, flagsOf(r.icase));
            for (const Prefilter& p : prefilters())
                if (!strcmp(p.id, r.id)) c.prefilter = &p;
            c.replacement = std::string("[removed:") + r.kind + "]";
            rules.push_back(std::move(c));
        }
    }
};

const Engine& engine() {
    static const Engine e;
    return e;
}

std::string lowered(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return out;
}

bool mayChange(const Compiled& c, std::string_view line, const std::string& lower) {
    const Prefilter* p = c.prefilter;
    if (!p) return true;
    if (p->special && !p->special(line)) return false;
    const std::string_view in = c.rule->icase ? std::string_view(lower) : line;
    for (const auto& group : p->groups) {
        bool found = false;
        for (const char* word : group) {
            // (The words are written in lower case: a rule that ignores case looks for them in the lower-cased line.)
            if (in.find(word) != std::string_view::npos) {
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}

/// One rule over one line: every match from the left, none overlapping, each value removed unless only, keep or
/// always_keep says otherwise (a match left alone is passed over whole). Removed values of an echo kind kept in `learned`.
bool applyRule(const Engine& e, const Compiled& c, std::string& line, unsigned& removed, std::map<std::string, std::string>* learned) {
    std::string out;
    bool changed = false;
    size_t pos = 0;
    const char* const begin = line.data();
    const char* const end = begin + line.size();
    std::cmatch m;
    while (pos <= line.size()) {
        const auto flags = pos ? std::regex_constants::match_prev_avail : std::regex_constants::match_default;
        if (!std::regex_search(begin + pos, end, m, c.pattern, flags)) break;
        const size_t at = pos + size_t(m.position(0)), length = size_t(m.length(0));
        const std::string value = m[2].str();
        const bool keepIt = (c.hasOnly && !std::regex_match(value, c.only)) || (c.hasKeep && std::regex_match(value, c.keep)) ||
                            std::regex_match(value, e.alwaysKeep);
        out.append(line, pos, at - pos);
        if (keepIt) {
            out += m[0].str();
        } else {
            out += m[1].str();
            out += c.replacement;
            out += m[3].str();
            removed++;
            changed = true;
            if (learned && std::find(e.echoKinds.begin(), e.echoKinds.end(), c.rule->kind) != e.echoKinds.end()) {
                std::string v = value;
                if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
                if (v.size() >= rules::echoMinBytes && !std::regex_match(v, e.alwaysKeep)) learned->emplace(v, c.rule->kind);
            }
        }
        if (length == 0) {
            // (No rule's value is empty; were one, the search would go on a character further.)
            if (at < line.size()) out += line[at];
            pos = at + 1;
        } else {
            pos = at + length;
        }
    }
    if (!changed) return false;
    if (pos < line.size()) out.append(line, pos, std::string::npos);
    line.swap(out);
    return true;
}

/// The character at `s[at]` whole: its UTF-8 bytes (the boundary is a character's, as Python reads it).
std::string characterAt(std::string_view s, size_t at, bool backwards) {
    if (backwards) {
        size_t start = at;
        while (start > 0 && ((unsigned char)s[start] & 0xC0) == 0x80 && at - start < 3) start--;
        return std::string(s.substr(start, at - start + 1));
    }
    size_t end = at + 1;
    while (end < s.size() && ((unsigned char)s[end] & 0xC0) == 0x80 && end - at < 4) end++;
    return std::string(s.substr(at, end - at));
}

/// The values learned taken out wherever else they stand, the longest first, as the worker does (echo).
void applyEcho(const Engine& e, std::string& line, const std::vector<std::pair<std::string, std::string>>& values, unsigned& removed) {
    if (e.isProtected(line)) return;
    for (const auto& [value, kind] : values) {
        if (line.find(value) == std::string::npos) continue;
        std::string out;
        size_t pos = 0;
        for (;;) {
            const size_t at = line.find(value, pos);
            if (at == std::string::npos) break;
            const size_t end = at + value.size();
            const bool bounded = e.hasEchoBoundary && ((at > 0 && std::regex_match(characterAt(line, at - 1, true), e.echoBoundary)) ||
                                                      (end < line.size() && std::regex_match(characterAt(line, end, false), e.echoBoundary)));
            if (bounded) {
                // (One character further on, as the worker goes.)
                const std::string first = characterAt(line, at, false);
                out.append(line, pos, at - pos + first.size());
                pos = at + first.size();
                continue;
            }
            out.append(line, pos, at - pos);
            out += "[removed:" + kind + "]";
            removed++;
            pos = end;
        }
        out.append(line, pos, std::string::npos);
        line.swap(out);
    }
}

std::string lineWith(const Engine& e, std::string_view text, unsigned& removed, std::map<std::string, std::string>* learned, bool prefilter) {
    std::string line(text);
    try {
        if (e.isProtected(line)) return line;
        std::string lower = lowered(line);
        for (const Compiled& c : e.rules) {
            if (prefilter && !mayChange(c, line, lower)) continue;
            if (applyRule(e, c, line, removed, learned)) lower = lowered(line);
        }
        return line;
    } catch (const std::exception&) {
        // A line std::regex gave up on (its stack or its complexity limit: none of the tests' lines of a megabyte reached
        // either) goes whole, but for its time: nothing of it is sent unscrubbed.
        removed++;
        const size_t keep = text.size() >= 15 && text[2] == ':' && text[5] == ':' && text[8] == '.' ? 15 : 0;
        return std::string(text.substr(0, keep)) + "[removed:line]";
    }
}

} // namespace

const char* rulesVersion() { return rules::version; }

std::string line(std::string_view text, unsigned& removed) { return lineWith(engine(), text, removed, nullptr, true); }

std::string textWith(std::string_view text, unsigned& removed, bool prefilter) {
    const Engine& e = engine();
    std::map<std::string, std::string> learned;
    std::vector<std::pair<std::string, bool>> lines; // each line scrubbed, and whether its '\r' was set aside
    size_t at = 0;
    for (;;) {
        size_t end = text.find('\n', at);
        const bool last = end == std::string_view::npos;
        if (last) end = text.size();
        std::string_view body = text.substr(at, end - at);
        const bool cr = !body.empty() && body.back() == '\r';
        if (cr) body.remove_suffix(1);
        lines.emplace_back(lineWith(e, body, removed, &learned, prefilter), cr);
        if (last) break;
        at = end + 1;
    }
    if (!learned.empty()) {
        // The longest first (then by their bytes), so that a value inside a longer one does not cut it up first.
        std::vector<std::pair<std::string, std::string>> values(learned.begin(), learned.end());
        std::sort(values.begin(), values.end(), [](const auto& a, const auto& b) { return a.first.size() != b.first.size() ? a.first.size() > b.first.size() : a.first < b.first; });
        for (auto& [body, cr] : lines) applyEcho(e, body, values, removed);
    }
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < lines.size(); i++) {
        if (i) out += '\n';
        out += lines[i].first;
        if (lines[i].second) out += '\r';
    }
    return out;
}

std::string text(std::string_view text, unsigned& removed) { return textWith(text, removed, true); }

} // namespace megler::app::reports::scrub
