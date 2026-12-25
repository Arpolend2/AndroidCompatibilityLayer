#include "pch.h"

#include "shell/ReportFacts.h"

#include "shell/Text.h"

#include <algorithm>
#include <cstring>

namespace megler::app::reports {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(tolower((unsigned char)c));
    return s;
}

/// The phones of the table by their maker's model number (Microsoft's and Nokia's "RM-1045"), and by name for the others.
struct KnownPhone {
    const char* match; // lower case; an "rm-" number matches only whole
    const char* tier;
};
const KnownPhone knownPhones[] = {
    // T1: 1 GB, Snapdragon 200/210/212/400
    {"rm-1068", "T1"}, {"rm-1069", "T1"}, {"rm-1070", "T1"}, {"rm-1071", "T1"}, {"rm-1114", "T1"},       // Lumia 435
    {"rm-1031", "T1"}, {"rm-1032", "T1"}, {"rm-1034", "T1"}, {"rm-1115", "T1"},                          // Lumia 532
    {"rm-1089", "T1"}, {"rm-1090", "T1"}, {"rm-1091", "T1"}, {"rm-1092", "T1"},                          // Lumia 535
    {"rm-1127", "T1"}, {"rm-1128", "T1"},                                                                // Lumia 550
    {"rm-1072", "T1"}, {"rm-1073", "T1"}, {"rm-1074", "T1"}, {"rm-1075", "T1"}, {"rm-1077", "T1"},       // Lumia 640
    {"rm-1109", "T1"}, {"rm-1113", "T1"},
    {"rm-1062", "T1"}, {"rm-1063", "T1"}, {"rm-1064", "T1"}, {"rm-1065", "T1"}, {"rm-1066", "T1"},       // Lumia 640 XL
    {"rm-1067", "T1"}, {"rm-1096", "T1"},
    {"rm-1150", "T1"}, {"rm-1152", "T1"}, {"rm-1154", "T1"},                                             // Lumia 650
    {"rm-1038", "T1"}, {"rm-1039", "T1"}, {"rm-1040", "T1"}, {"rm-1041", "T1"},                          // Lumia 730, 735
    {"rm-983", "T1"}, {"rm-984", "T1"}, {"rm-985", "T1"}, {"rm-1049", "T1"},                             // Lumia 830
    // T2: 2 GB, Snapdragon 800/801, 617 and 210 with 2 GB
    {"rm-1045", "T2"},                                                                                   // Lumia 930
    {"rm-927", "T2"},                                                                                    // Lumia Icon
    {"rm-937", "T2"}, {"rm-938", "T2"}, {"rm-939", "T2"}, {"rm-940", "T2"},                              // Lumia 1520
    {"nuans", "T2"}, {"wileyfox", "T2"},
    // T3: 3 GB, Snapdragon 808/810/617
    {"rm-1104", "T3"}, {"rm-1105", "T3"}, {"rm-1118", "T3"},                                             // Lumia 950
    {"rm-1085", "T3"}, {"rm-1116", "T3"},                                                                // Lumia 950 XL
    {"lumia 950", "T3"}, {"jade primo", "T3"}, {"vaio", "T3"}, {"vpb051", "T3"},
    // T4: 4 GB, Snapdragon 820
    {"elite x3", "T4"}, {"idol 4s", "T4"}, {"6071", "T4"},
};

/// Whether `text` has `match` in it -- an "rm-" number only where no digit follows it.
bool hasMatch(const std::string& text, const char* match) {
    const size_t n = strlen(match);
    for (size_t at = text.find(match); at != std::string::npos; at = text.find(match, at + 1)) {
        if (strncmp(match, "rm-", 3) != 0) return true;
        if (at + n >= text.size() || !isdigit((unsigned char)text[at + n])) return true;
    }
    return false;
}

} // namespace

std::string osName(const Facts& f) {
    if (f.family == "Windows.Mobile") return "Windows 10 Mobile";
    if (f.family == "Windows.Xbox") return "Xbox";
    unsigned major = 0, minor = 0, build = 0;
    if (sscanf(f.osVersion.c_str(), "%u.%u.%u", &major, &minor, &build) == 3 && major == 10 && build >= 22000) return "Windows 11";
    return "Windows 10";
}

std::string socFromGpu(const std::string& gpu) {
    const std::string g = lower(gpu);
    const size_t at = g.find("adreno");
    if (at == std::string::npos) return std::string();
    unsigned number = 0;
    for (size_t i = at + 6; i < g.size(); i++) {
        if (isdigit((unsigned char)g[i])) {
            number = number * 10 + unsigned(g[i] - '0');
        } else if (number) {
            break;
        }
    }
    switch (number) {
    case 302: return "Snapdragon 200";
    case 304: return "Snapdragon 210/212";
    case 305: return "Snapdragon 400";
    case 306: return "Snapdragon 410";
    case 330: return "Snapdragon 800/801";
    case 405: return "Snapdragon 617";
    case 418: return "Snapdragon 808";
    case 430: return "Snapdragon 810";
    case 530: return "Snapdragon 820/821";
    case 540: return "Snapdragon 835";
    case 630: return "Snapdragon 845";
    default: return number ? "Snapdragon with an Adreno " + std::to_string(number) : std::string();
    }
}

uint64_t nominalRamMb(uint64_t ramBytes) {
    const uint64_t mb = (ramBytes + (1u << 20) - 1) >> 20;
    if (!mb) return 0;
    if (mb <= 1024) return (mb + 511) / 512 * 512;
    return (mb + 1023) / 1024 * 1024;
}

/// The class a phone's Snapdragon can be in at most, from its Adreno's number: the Snapdragon 820's (Adreno 530) T4,
/// the 808's, 810's and 617's (418, 430, 405) T3, any older one's T2 (the table has a 2 GB 210 in T2); 0: no Adreno named.
static int tierCapOfGpu(const std::string& gpu) {
    const std::string g = lower(gpu);
    const size_t at = g.find("adreno");
    if (at == std::string::npos) return 0;
    unsigned number = 0;
    for (size_t i = at + 6; i < g.size(); i++) {
        if (isdigit((unsigned char)g[i])) {
            number = number * 10 + unsigned(g[i] - '0');
        } else if (number) {
            break;
        }
    }
    if (!number) return 0;
    return number >= 500 ? 4 : number >= 405 ? 3 : 2;
}

// The class of a phone of Windows 10 Mobile by what it is, not by what it says it is: its memory, as it is sold with it,
// held to what its Snapdragon can be in. Its model is a registry value, and many phones say another's: the upgrade to
// Windows 10 Mobile's later builds was offered only to some, and a Lumia 920, 930 or 1520 made to say a Lumia 950 XL's
// RM-1085_11302 or RM-1116_11258, or a 640 XL's RM-1096, got it -- the reports of 0.1.0.850 had a 920 of 0.9 GB with an
// Adreno 225 and three 930s of 1.9 GB with an Adreno 330 so, sorted into T3 and T1. The model is taken only where Windows
// said no memory. An Alcatel Idol 4S (6071W) is T4 whatever maker it says (its 4 GB, of which Windows sees 3.2 as on the
// Elite x3, and its Snapdragon 820).
std::string tierFor(const Facts& f) {
    if (f.family == "Windows.Xbox") return "xbox";
    if (f.family != "Windows.Mobile") return "pc";
    if (f.osArch == "ARM64") return "A64";
    const uint64_t mb = nominalRamMb(f.ramBytes);
    if (mb) {
        int tier = mb <= 1024 ? 1 : mb <= 2048 ? 2 : mb <= 3072 ? 3 : 4;
        const int cap = tierCapOfGpu(f.gpu);
        if (cap && tier > cap) tier = cap;
        return "T" + std::to_string(tier);
    }
    const std::string device = lower(f.manufacturer + " " + f.model);
    for (const KnownPhone& phone : knownPhones)
        if (hasMatch(device, phone.match)) return phone.tier;
    return "T1";
}

std::string tierDescription(const std::string& tier) {
    if (tier == "T1" || tier == "T2" || tier == "T3" || tier == "T4" || tier == "A64") return i18n::t("report.tier." + tier);
    if (tier == "xbox") return "Xbox";
    return i18n::t("report.tier.pc");
}

std::string cleanText(std::string_view text, size_t maxChars, bool lines) {
    std::string out;
    size_t chars = 0;
    for (size_t i = 0; i < text.size() && chars < maxChars;) {
        const unsigned char c = (unsigned char)text[i];
        size_t n = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        if (i + n > text.size()) n = text.size() - i;
        if (c < 0x20 || c == 0x7F) {
            if (lines && (c == '\n' || c == '\r' || c == '\t')) out += char(c), chars++;
            i++;
            continue;
        }
        out.append(text.substr(i, n));
        i += n;
        chars++;
    }
    return out;
}

std::vector<std::string> cleanFlags(const std::vector<std::string>& flags) {
    std::vector<std::string> out;
    for (std::string f : flags) {
        f = lower(f);
        bool ok = !f.empty() && f.size() <= 80 && (isalnum((unsigned char)f[0]) != 0);
        for (char c : f) ok = ok && (isalnum((unsigned char)c) || strchr("._=:+-", c));
        if (ok && std::find(out.begin(), out.end(), f) == out.end() && out.size() < 32) out.push_back(f);
    }
    return out;
}

bool packageName(const std::string& name) {
    if (name.empty() || name.size() > 200 || !isalpha((unsigned char)name[0])) return false;
    bool dot = false, afterDot = false;
    for (size_t i = 0; i < name.size(); i++) {
        const char c = name[i];
        if (c == '.') {
            if (afterDot || i + 1 == name.size()) return false;
            dot = afterDot = true;
            continue;
        }
        if (!isalnum((unsigned char)c) && c != '_') return false;
        afterDot = false;
    }
    return dot;
}

Json makeHeader(const Json& report, const std::string& ctSha256, size_t parts) {
    Json h = Json::object();
    h["v"] = 1;
    h["report_id"] = report.get("report_id");
    h["kind"] = report.get("kind");
    h["created"] = report.get("created");
    Json& megler = h["megler"] = Json::object();
    megler["version"] = report.get("megler").get("version");
    megler["arch"] = report.get("megler").get("arch");
    Json& log = h["log"] = Json::object();
    log["enc"] = "rsa3072-oaep-sha256+aes256-gcm";
    log["parts"] = (unsigned long long)parts;
    log["ct_sha256"] = ctSha256;
    return h;
}

Json makeReport(const ReportInput& in) {
    const Facts& f = in.facts;
    Json s = Json::object();
    s["v"] = 1;
    s["report_id"] = in.reportId;
    s["kind"] = in.allLogs ? "all" : "app";
    s["created"] = in.created;
    Json& megler = s["megler"] = Json::object();
    megler["version"] = f.meglerVersion;
    megler["arch"] = f.meglerArch;
    if (!f.meglerBuild.empty()) megler["build"] = f.meglerBuild;
    // (os.name is the family as the log's first line says it, which the worker compares.)
    Json& os = s["os"] = Json::object();
    os["name"] = cleanText(f.family, 40, false);
    os["version"] = f.osVersion;
    os["arch"] = f.osArch;
    Json& device = s["device"] = Json::object();
    device["manufacturer"] = cleanText(f.manufacturer, 100, false);
    device["model"] = cleanText(f.model, 120, false);
    device["ram_mb"] = (long long)(f.ramBytes >> 20);
    const std::string soc = socFromGpu(f.gpu);
    if (!soc.empty()) device["soc"] = soc;
    if (!f.gpu.empty()) device["gpu"] = cleanText(f.gpu, 100, false);
    s["tier"] = tierFor(f);
    if (in.allLogs) {
        Json list = Json::array();
        for (const std::string& p : in.packages) list.push(p);
        s["app"] = list;
    } else {
        Json app = Json::object();
        app["package"] = in.package;
        if (!in.name.empty()) app["name"] = cleanText(in.name, 100, false);
        if (!in.versionName.empty()) app["version_name"] = cleanText(in.versionName, 100, false);
        if (in.versionCode >= 0) app["version_code"] = (long long)in.versionCode;
        s["app"] = app;
    }
    if (!in.graphics.empty()) s["graphics"] = in.graphics;
    Json flags = Json::array();
    for (const std::string& flag : cleanFlags(in.flags)) flags.push(flag);
    s["flags"] = flags;
    s["status"] = in.status;
    s["comment"] = cleanText(in.comment, 1000, true);
    s["files"] = in.files.isArray() ? in.files : Json::array();
    s["device_key"] = in.deviceKey.isObject() ? in.deviceKey : Json::object();
    if (!s.get("device_key").has("kind")) s["device_key"]["kind"] = "none";
    return s;
}

} // namespace megler::app::reports
