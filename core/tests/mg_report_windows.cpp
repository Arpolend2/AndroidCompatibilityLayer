// The compatibility reports' Megler side, tested on a PC (docs/REPORTS.md): tools/build-tests.sh win and tools/report-test.sh
// build this program (mg_report_tests.exe) from the very files the phone's package is built from -- shell/ReportJson.cpp,
// ReportCrypto.cpp, ReportScrub.cpp, ReportFacts.cpp, ReportPackage.cpp, ReportQueue.cpp, ReportKey.cpp, Text.cpp,
// ReportConfig.cpp, with Files.cpp, ShellLog.cpp, Settings.cpp, Strings.cpp, ZipWriter.cpp and the core's zlib -- and run it:
//
//   - JSON: what it reads and writes, the canonical form report.json is signed in (Python's json.dumps with sort_keys,
//     compact separators and ensure_ascii=False, which tools/report-check.py compares byte for byte);
//   - scrubbing: every case of megler-reports/inbox's scrub-cases.json (app/Megler/reports/), each case scrubbed again
//     unchanged, the rules run only on the lines that may change (the prefilters) giving what every rule on every line gives
//     -- on the cases and on real logs given with --log -- and the echo of a value found once wherever else it stands;
//   - CNG: SHA-256, base64, AES-256-GCM against NIST's vectors and a tag that does not match, RSA-OAEP-SHA256 and PKCS #1
//     signatures, the keys' DER read and written;
//   - the device class from the model and the memory, the Snapdragon from the Adreno;
//   - Megler's texts (shell/Text.cpp, app/Megler/strings): every language with every key, no other, English's
//     placeholders, its plural forms; the language Windows' list and Settings choose;
//   - a report sealed under the inbox's TEST key and opened again with its private half, its parts read back, the trimming
//     of logs too large, all logs refused when they cannot fit; the files tools/report-check.py checks with Python's
//     cryptography (--out); the fixture's own sample report read and opened;
//   - the queue against a GitHub of its own (tools/report-inbox-mock.py, --mock): a report sent whole, never again once
//     taken; one waiting with no network, sent later; an answer lost after the issue or a part was made, nothing made
//     twice; a server error, the rate limits (429 with Retry-After, 403 with nothing left of the hour), a token refused, an
//     issue the inbox deleted; the queue read again by a new process's Queue.
//
// Usage: mg_report_tests <scratch> <app/Megler/reports> [--fixtures DIR] [--out DIR] [--mock URL --token TOKEN] [--log FILE]...
#include "pch.h"

#include "shell/Files.h"
#include "shell/Platform.h"
#include "shell/ReportConfig.h"
#include "shell/ReportCrypto.h"
#include "shell/ReportFacts.h"
#include "shell/ReportJson.h"
#include "shell/ReportKey.h"
#include "shell/ReportLogCheck.h"
#include "shell/ReportPackage.h"
#include "shell/ReportQueue.h"
#include "shell/ReportScrub.h"
#include "shell/ReportText.h"
#include "shell/Settings.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <set>
#include <cstdio>
#include <regex>

namespace megler::app {

namespace {
std::wstring gLocal;
} // namespace

namespace platform {
const std::wstring& localStateDirectory() { return gLocal; }
} // namespace platform

} // namespace megler::app

using namespace megler::app;
using namespace megler::app::reports;

namespace {

int gChecks = 0, gFailed = 0;

void check(bool ok, const std::string& what) {
    gChecks++;
    if (!ok) gFailed++;
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    fflush(stdout);
}

std::string fromHex(const std::string& h) {
    std::string out;
    for (size_t i = 0; i + 1 < h.size(); i += 2) out += char(strtoul(h.substr(i, 2).c_str(), nullptr, 16));
    return out;
}

std::string readText(const std::wstring& path) {
    std::string s;
    files::read(path, s);
    return s;
}

// MARK: JSON

void testJson(const std::wstring& out) {
    printf("JSON\n");
    Json j;
    check(Json::parse("{\"b\": [1, -2, true, null, \"x\\u00e9\\ud83d\\ude00\\n\"], \"a\": {\"z\": \"\", \"y\": 0}}", j) && j.isObject(),
          "a JSON object read");
    check(j.dump() == "{\"a\":{\"y\":0,\"z\":\"\"},\"b\":[1,-2,true,null,\"x\xC3\xA9\xF0\x9F\x98\x80\\n\"]}",
          "written canonically (JCS): keys sorted, no spaces, UTF-8 as it is, \\n escaped: " + j.dump());
    check(jsonQuoted("x\xC3\xA9\xF0\x9F\x98\x80", true) == "\"x\\u00e9\\ud83d\\ude00\"", "... and as ensure_ascii writes it: a surrogate pair above the BMP");
    check(j.get("b").at(4).asString() == "x\xC3\xA9\xF0\x9F\x98\x80\n", "the escapes read into UTF-8");
    Json again;
    check(Json::parse(j.dump(), again) && again == j, "read back the same");
    check(!Json::parse("{\"a\": 1.5}", again) && !Json::parse("[1,]", again) && !Json::parse("{\"a\" 1}", again) && !Json::parse("\"\x01\"", again),
          "a float, a trailing comma, a missing colon and a raw control character refused");
    Json k = Json::object();
    k["\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87"] = "z";
    k["Z"] = "\x7F\t\x1F\"\\/";
    k["a"] = Json::array();
    check(k.dump() == "{\"Z\":\"\x7F\\t\\u001f\\\"\\\\/\",\"a\":[],\"\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\":\"z\"}",
          "keys in their UTF-8 bytes' order (their code points'), the control characters escaped, DEL and '/' as they are: " + k.dump());
    check(jsonQuoted("\xC3") == "\"\xEF\xBF\xBD\"" && jsonQuoted("a\xC3", true) == "\"a\\ufffd\"", "a byte that begins nothing valid written as U+FFFD");
    // For tools/report-check.py: Python's json.dumps(sort_keys, compact, ensure_ascii) of the same values must be these bytes.
    if (!out.empty()) {
        Json cases = Json::array();
        cases.push(j);
        cases.push(k);
        Json deep = Json::object();
        deep["v"] = 1;
        deep["n"] = (long long)-9007199254740993LL;
        deep["s"] = "Ёлка \xE2\x80\x94 \xF0\x9F\x8E\x84 tab\there";
        deep["e"] = Json::object();
        cases.push(deep);
        std::string lines;
        for (const Json& c : cases.items()) lines += c.dump() + "\n";
        files::write(out + L"\\json-canonical.txt", lines);
    }
}

// MARK: Scrubbing

void testScrub(const std::wstring& data, const std::vector<std::wstring>& logs, const std::wstring& out) {
    printf("scrubbing (rules %s)\n", scrub::rulesVersion());
    Json cases;
    std::string error;
    check(Json::parse(readText(data + L"\\scrub-cases.json"), cases, &error) && cases.get("cases").size() > 0,
          "scrub-cases.json read: " + std::to_string(cases.get("cases").size()) + " cases " + error);
    unsigned failed = 0, again = 0, filtered = 0;
    for (const Json& c : cases.get("cases").items()) {
        const std::string in = c.get("in").asString(), want = c.get("out").asString(), id = c.get("id").asString();
        unsigned removed = 0, removed2 = 0, removed3 = 0;
        const std::string got = scrub::text(in, removed);
        if (got != want) {
            failed++;
            printf("    case %s:\n      in   %s\n      want %s\n      got  %s\n", id.c_str(), in.c_str(), want.c_str(), got.c_str());
        }
        if (scrub::text(want, removed2) != want) {
            again++;
            printf("    case %s scrubbed again changes\n", id.c_str());
        }
        if (scrub::textWith(in, removed3, false) != got || removed3 != removed) {
            filtered++;
            printf("    case %s: every rule on every line gives another result\n", id.c_str());
        }
    }
    check(failed == 0, format("every case gives its 'out' (%u failed)", failed));
    check(again == 0, format("every 'out' scrubbed again is itself (%u not)", again));
    check(filtered == 0, format("the prefilters change no case's result (%u did)", filtered));

    // The echo: a value one line gave away taken out of another where no rule sees it.
    unsigned removed = 0;
    const std::string echoed = scrub::text("a: \"username\": \"walterwhite99\"\nb: hello walterwhite99 and xwalterwhite99\r\nc\r\n", removed);
    check(echoed == "a: \"username\": \"[removed:account]\"\nb: hello [removed:account] and xwalterwhite99\r\nc\r\n" && removed == 2,
          "an account name found once taken out of another line, not where a letter touches it, the \\r kept: " + echoed);
    check(scrub::text("", removed).empty() && scrub::text("\n", removed) == "\n", "an empty text, and a lone line end");

    // ^ is a line's start only, also when a search goes on after a match (match_prev_avail).
    std::cmatch m;
    const char* s = "ab";
    check(!std::regex_search(s + 1, s + 2, m, std::regex("^b"), std::regex_constants::match_prev_avail),
          "std::regex: ^ does not match in the middle of a line searched on with match_prev_avail");
    check(std::regex_search(s + 1, s + 2, m, std::regex("\\bb"), std::regex_constants::match_prev_avail) == false,
          "std::regex: \\b sees the character before the search's start");

    // Real logs: the prefilters change nothing, and how fast it goes.
    for (const std::wstring& path : logs) {
        std::string text;
        if (!files::read(path, text)) {
            check(false, "the log " + narrow(path) + " read");
            continue;
        }
        if (text.size() > (8u << 20)) text = text.substr(text.size() - (8u << 20));
        unsigned a = 0, b = 0;
        const auto t0 = std::chrono::steady_clock::now();
        const std::string fast = scrub::text(text, a);
        const auto t1 = std::chrono::steady_clock::now();
        const std::string slow = scrub::textWith(text, b, false);
        const auto t2 = std::chrono::steady_clock::now();
        const double ms1 = std::chrono::duration<double, std::milli>(t1 - t0).count(), ms2 = std::chrono::duration<double, std::milli>(t2 - t1).count();
        check(fast == slow && a == b, format("%s (%s): the same with the prefilters as without, %u pieces taken out; %.0f ms with them, %.0f without",
                                             narrow(path.substr(path.find_last_of(L"\\/") + 1)).c_str(), formattedByteCount(text.size()).c_str(), a,
                                             ms1, ms2));
        if (!out.empty()) {
            static unsigned n = 0;
            files::write(out + L"\\log-" + std::to_wstring(n) + L"-in.txt", text);
            files::write(out + L"\\log-" + std::to_wstring(n) + L"-out.txt", fast);
            n++;
        }
        if (fast != slow) {
            size_t at = 0;
            while (at < fast.size() && at < slow.size() && fast[at] == slow[at]) at++;
            const size_t from = fast.rfind('\n', at) == std::string::npos ? 0 : fast.rfind('\n', at) + 1;
            printf("      first difference: %s\n      without:          %s\n", fast.substr(from, 200).c_str(), slow.substr(from, 200).c_str());
        }
    }
}

// MARK: CNG

void testCrypto() {
    printf("cryptography (CNG)\n");
    check(crypto::hex(crypto::sha256("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 of \"abc\"");
    check(crypto::hex(crypto::sha256("")) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 of nothing");
    std::string back;
    check(crypto::base64("") == "" && crypto::base64("f") == "Zg==" && crypto::base64("fo") == "Zm8=" && crypto::base64("foobar") == "Zm9vYmFy",
          "base64 (RFC 4648's vectors)");
    check(crypto::unbase64("Zm9v\r\nYmE=", back) && back == "fooba" && !crypto::unbase64("Zm9v!", back) && !crypto::unbase64("Zg==Zg", back),
          "base64 read back, line ends ignored, a stray character and data after the padding refused");
    const std::string r1 = crypto::randomBytes(32), r2 = crypto::randomBytes(32);
    check(r1.size() == 32 && r2.size() == 32 && r1 != r2, "random bytes");
    // NIST's GCM test case 15 (AES-256, a 96-bit IV, no additional data).
    const std::string key = fromHex("feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308"),
                      iv = fromHex("cafebabefacedbaddecaf888"),
                      plain = fromHex("d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b391aafd255"),
                      cipher = fromHex("522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662898015ad"),
                      tag = fromHex("b094dac5d93471bdec1a502270e3cc6c");
    std::string out, error;
    check(crypto::aesGcmEncrypt(key, iv, plain, out, error) && out == cipher + tag, "AES-256-GCM: NIST's test case 15 " + error);
    std::string opened;
    check(crypto::aesGcmDecrypt(key, iv, cipher + tag, opened, error) && opened == plain, "... and decrypted " + error);
    std::string spoiled = cipher + tag;
    spoiled[5] ^= 1;
    check(!crypto::aesGcmDecrypt(key, iv, spoiled, opened, error) && error.find("tag") != std::string::npos, "a changed byte: the tag does not match");
    check(crypto::aesGcmEncrypt(key, iv, "", out, error) && out.size() == 16 && crypto::aesGcmDecrypt(key, iv, out, opened, error) && opened.empty(),
          "an empty plaintext: its tag alone");
    crypto::RsaPrivate rsa;
    check(crypto::rsaGenerate(3072, rsa, error) && rsa.pub.bits() == 3072, "an RSA 3072 key made " + error);
    std::string wrapped, unwrapped;
    check(crypto::rsaOaepEncrypt(rsa.pub, r1, wrapped, error) && wrapped.size() == 384 && crypto::rsaOaepDecrypt(rsa, wrapped, unwrapped, error) &&
              unwrapped == r1,
          "RSA-OAEP-SHA256: a key wrapped into 384 bytes and unwrapped " + error);
    crypto::RsaPublic pub;
    const std::string spki = crypto::subjectPublicKeyInfo(rsa.pub);
    check(crypto::parsePublicKey(spki, pub, error) && pub.modulus == rsa.pub.modulus && pub.exponent == rsa.pub.exponent,
          "a SubjectPublicKeyInfo written and read back " + error);
    std::string sig;
    check(crypto::rsaSign(rsa, "the summary", sig, error) && sig.size() == 384 && crypto::rsaVerify(pub, "the summary", sig) &&
              !crypto::rsaVerify(pub, "the summarY", sig),
          "PKCS #1 v1.5 with SHA-256: signed, verified, a changed text refused " + error);
}

// MARK: Facts and words

void testFacts() {
    printf("the device class and the words\n");
    Facts f;
    f.family = "Windows.Mobile";
    f.osArch = "ARM";
    f.manufacturer = "NOKIA";
    f.model = "RM-1045_1003";
    f.ramBytes = 1924ull << 20;
    f.gpu = "Qualcomm Adreno 330";
    check(tierFor(f) == "T2", "a Lumia 930 (RM-1045, 1.9 GB, Adreno 330) is T2");
    f.manufacturer = "MicrosoftMDG";
    f.model = "RM-1104_11210";
    f.ramBytes = 2609ull << 20;
    f.gpu = "Qualcomm Adreno 430";
    check(tierFor(f) == "T3", "a Lumia 950 (RM-1104, 2.5 GB, Adreno 430) is T3");
    f.manufacturer = "HP";
    f.model = "Elite x3";
    f.ramBytes = 3273ull << 20;
    f.gpu = "Qualcomm Adreno 530";
    check(tierFor(f) == "T4", "an HP Elite x3 (3.2 GB, Adreno 530) is T4");
    f.manufacturer = "NOKIA";
    f.model = "6071W";
    check(tierFor(f) == "T4", "an Alcatel Idol 4S (6071W) saying NOKIA is T4 too");
    f.manufacturer = "MicrosoftMDG";
    f.model = "RM-1154_15671";
    f.ramBytes = 927ull << 20;
    f.gpu = "Qualcomm Adreno 304";
    check(tierFor(f) == "T1", "a Lumia 650 (RM-1154, 0.9 GB) is T1");
    // Phones that say another's model, as the Windows 10 Mobile upgrade had them say (the reports of 0.1.0.850).
    f.model = "RM-1085_11302";
    f.ramBytes = 898ull << 20;
    f.gpu = "Qualcomm Adreno 225 (WDDM v1.2)";
    check(tierFor(f) == "T1", "a Lumia 920 saying a 950 XL's RM-1085 (0.9 GB, Adreno 225) is T1, not T3");
    f.manufacturer = "NOKIA";
    f.model = "RM-1096_1002";
    f.ramBytes = 1924ull << 20;
    f.gpu = "Qualcomm Adreno 330";
    check(tierFor(f) == "T2", "a Lumia 930 saying a 640 XL's RM-1096 (1.9 GB, Adreno 330) is T2, not T1");
    f.model = "RM-1116_11258";
    check(tierFor(f) == "T2", "... saying a 950 XL's RM-1116 is T2, not T3");
    f.model = "RM-1045_1003";
    f.ramBytes = 3900ull << 20;
    check(tierFor(f) == "T2", "4 GB with an Adreno 330 is held to the Snapdragon 800's T2");
    f.model = "Some Phone";
    f.gpu.clear();
    f.ramBytes = 2900ull << 20;
    check(tierFor(f) == "T3", "an unknown phone of 2.83 GB is T3");
    f.ramBytes = 3900ull << 20;
    check(tierFor(f) == "T4", "... of 3.8 GB T4");
    f.ramBytes = 0;
    f.model = "RM-1104_1001";
    check(tierFor(f) == "T3", "where Windows says no memory, the model: a Lumia 950 (RM-1104) is T3");
    f.model = "RM-10450_1003";
    check(tierFor(f) == "T1", "an RM- number that only begins like a known one is not it: T1");
    f.osArch = "ARM64";
    check(tierFor(f) == "A64", "Windows 10 Mobile's ARM64 build is A64, whatever the phone");
    f.family = "Windows.Desktop";
    f.osArch = "x64";
    f.osVersion = "10.0.26300.1";
    check(tierFor(f) == "pc" && osName(f) == "Windows 11", "a PC is \"pc\", on Windows 11");
    check(nominalRamMb(2018000000ull) == 2048 && nominalRamMb(966000000ull) == 1024 && nominalRamMb(450ull << 20) == 512 &&
              nominalRamMb(3435973836ull) == 4096,
          "the memory as phones are sold with it");
    check(socFromGpu("Qualcomm Adreno 330") == "Snapdragon 800/801" && socFromGpu("Qualcomm Adreno (TM) 530") == "Snapdragon 820/821" &&
              socFromGpu("Qualcomm(R) Adreno(TM) 418 GPU") == "Snapdragon 808" && socFromGpu("NVIDIA GeForce RTX 4070").empty(),
          "the Snapdragon from the Adreno, none for another adapter");
}

// MARK: Texts

/// Megler's texts (shell/Text.h, app/Megler/strings/*.json; docs/I18N.md): every language has every key English has and
/// no other, each text the placeholders of English's, each plural the forms its language needs; the language chosen from
/// Windows' list and Settings' choice; a text and a plural in each language, the report screens' keys as they were.
void testText() {
    using namespace megler::app::i18n;
    const std::vector<std::string>& tags = languages();
    check(!tags.empty() && tags[0] == "en" && std::find(tags.begin(), tags.end(), "ru") != tags.end(),
          "Megler's languages begin with English, and Russian is among them: " + [&] {
              std::string all;
              for (const std::string& t : tags) all += " " + t;
              return all;
          }());
    // A key as the files have it, a plural's "key#category" as "key".
    auto base = [](const std::string& key) { return key.substr(0, key.find('#')); };
    const auto english = entries("en");
    std::map<std::string, std::vector<std::string>> englishPlaceholders; // key -> its placeholders (a plural's: its "other"'s)
    std::map<std::string, bool> englishPlural;
    for (const auto& [key, value] : english) {
        const bool isPlural = key.find('#') != std::string::npos;
        englishPlural[base(key)] = isPlural;
        if (!isPlural || key.substr(key.find('#') + 1) == "other") englishPlaceholders[base(key)] = placeholders(value);
    }
    for (const std::string& tag : tags) {
        const std::vector<std::string> categories = pluralCategories(tag);
        std::string missing, stray, placeholdersOff, formsOff;
        std::map<std::string, std::vector<std::string>> forms; // a plural key -> the categories it has
        std::set<std::string> keys;
        for (const auto& [key, value] : entries(tag)) {
            const std::string b = base(key);
            keys.insert(b);
            if (!englishPlaceholders.count(b)) {
                stray += " " + key;
                continue;
            }
            const bool isPlural = key.find('#') != std::string::npos;
            if (isPlural != englishPlural[b]) formsOff += " " + b;
            if (isPlural) forms[b].push_back(key.substr(key.find('#') + 1));
            // A plural's form may leave the count out where its category is one number alone (English's "one": "Add the
            // App"); every other form says it.
            std::vector<std::string> have = placeholders(value), want = englishPlaceholders[b];
            if (isPlural && key.substr(key.find('#') + 1) == "one" && std::string(pluralCategory(tag, 0)) != "one" &&
                std::string(pluralCategory(tag, 21)) != "one") {
                have.erase(std::remove(have.begin(), have.end(), "n"), have.end());
                want.erase(std::remove(want.begin(), want.end(), "n"), want.end());
            }
            if (have != want) placeholdersOff += " " + key;
        }
        for (const auto& [b, unused] : englishPlaceholders)
            if (!keys.count(b)) missing += " " + b;
        for (auto& [b, have] : forms) {
            std::sort(have.begin(), have.end());
            std::vector<std::string> need = categories;
            std::sort(need.begin(), need.end());
            if (have != need) formsOff += " " + b;
        }
        check(!categories.empty(), tag + ": Megler knows its plural rules");
        check(missing.empty(), tag + ": every key English has" + missing);
        check(stray.empty(), tag + ": no key English has not" + stray);
        check(placeholdersOff.empty(), tag + ": the placeholders of English in every text" + placeholdersOff);
        check(formsOff.empty(), tag + ": each plural in the forms the language has, and only the plurals English has" + formsOff);
        check(nativeName(tag) != tag && !nativeName(tag).empty(), tag + ": its own name, " + nativeName(tag));
    }

    // The language chosen.
    check(match("ru-RU") == "ru" && match("RU") == "ru" && match("en-GB") == "en" && match("it-IT").empty() && match("").empty(),
          "a tag of Windows' to Megler's language: ru-RU ru, en-GB en, it-IT none");
    check(pick("", {"ru-RU", "en-US"}) == "ru" && pick("", {"it-IT", "ru-RU"}) == "ru" && pick("", {"it-IT"}) == "en" &&
              pick("", {}) == "en" && pick("system", {"ru-RU"}) == "ru",
          "Windows' first language Megler has, else English");
    check(pick("en", {"ru-RU"}) == "en" && pick("ru", {"en-US"}) == "ru" && pick("xx", {"ru-RU"}) == "ru",
          "Settings' choice over Windows', where Megler has it");
    if (match("pt-BR") == "pt-BR")
        check(match("pt") == "pt-BR" && match("pt-PT") == "pt-BR" && pick("", {"pt-BR"}) == "pt-BR", "pt-BR for pt-BR, pt and pt-PT");
    if (match("zh-CN") == "zh-CN")
        check(match("zh-Hans-CN") == "zh-CN" && match("zh-Hans") == "zh-CN" && match("zh-SG") == "zh-CN" && match("zh-TW").empty() &&
                  match("zh-Hant-HK").empty() && pick("", {"zh-Hant-TW", "en-US"}) == "en",
              "zh-CN for zh-Hans-CN, zh-Hans and zh-SG; none for Traditional");

    // Plural rules.
    check(std::string(pluralCategory("en", 1)) == "one" && std::string(pluralCategory("en", 0)) == "other" &&
              std::string(pluralCategory("en", 21)) == "other",
          "English: one for 1 alone");
    const long long ruCounts[] = {1, 2, 5, 11, 12, 14, 21, 22, 25, 101, 111, 0};
    const char* ruWant[] = {"one", "few", "many", "many", "many", "many", "one", "few", "many", "one", "many", "many"};
    bool ruOk = true;
    for (int i = 0; i < 12; i++) ruOk = ruOk && std::string(pluralCategory("ru", ruCounts[i])) == ruWant[i];
    check(ruOk, "Russian: one for 1, 21, 101; few for 2, 22; many for 0, 5, 11-14, 25, 111");
    check(std::string(pluralCategory("fr", 0)) == "one" && std::string(pluralCategory("pt-BR", 1)) == "one" &&
              std::string(pluralCategory("pt-BR", 2)) == "other" && std::string(pluralCategory("zh-CN", 1)) == "other",
          "French and Portuguese: one for 0 and 1; Chinese: other alone");

    // Texts in a language.
    setLanguage("ru");
    const std::string ru = reportText::t("log.noApp", {{"app", "Telegram"}});
    setLanguage("en");
    const std::string en = reportText::t("log.noApp", {{"app", "Telegram"}});
    check(ru.find("Telegram") != std::string::npos && ru.find("\xD0\x96\xD1\x83\xD1\x80\xD0\xBD\xD0\xB0\xD0\xBB") != std::string::npos &&
              en.rfind("No log of Telegram", 0) == 0,
          "a report text in each language, its name put in: " + en);
    check(t("no.such.key") == "no.such.key", "a key no language has shows as itself");
    // In each language a text of its own and a plural's form with its count; English for a page's title in the log.
    std::string each;
    for (const std::string& tag : tags) {
        setLanguage(tag);
        const std::string tab = t("tab.library"), five = plural("settings.saver.minutes", 5), one = plural("settings.saver.minutes", 1);
        setLanguage("en");
        const std::string english = t("tab.library");
        setLanguage(tag);
        if (tab.empty() || (tag != "en" && tab == english) || five.find('5') == std::string::npos || one.empty() ||
            five.find("settings.") != std::string::npos)
            each += " " + tag;
        InEnglish inEnglish;
        if (t("tab.library") != english) each += " " + tag + "(InEnglish)";
    }
    check(each.empty(), "every language says its own Library and its 5 minutes, and InEnglish says English" + each);
    setLanguage("ru");
    check(t("language.name") == "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9", "the language's own name: " + t("language.name"));
    setLanguage("");
}

// MARK: Sealing

/// A ZIP's entries, from its central directory (the names and the stored sizes): enough to see what went in.
std::vector<std::pair<std::string, uint32_t>> zipEntries(const std::string& zip) {
    std::vector<std::pair<std::string, uint32_t>> out;
    if (zip.size() < 22) return out;
    size_t eocd = zip.size() - 22;
    while (eocd > 0 && zip.compare(eocd, 4, "PK\x05\x06") != 0) eocd--;
    if (zip.compare(eocd, 4, "PK\x05\x06") != 0) return out;
    const auto u16 = [&zip](size_t at) { return uint32_t((unsigned char)zip[at]) | (uint32_t((unsigned char)zip[at + 1]) << 8); };
    const auto u32 = [&](size_t at) { return u16(at) | (u16(at + 2) << 16); };
    const uint32_t count = u16(eocd + 10);
    size_t at = u32(eocd + 16);
    for (uint32_t i = 0; i < count && at + 46 <= zip.size() && zip.compare(at, 4, "PK\x01\x02") == 0; i++) {
        const uint32_t nameLength = u16(at + 28), extra = u16(at + 30), comment = u16(at + 32);
        out.emplace_back(zip.substr(at + 46, nameLength), u32(at + 24));
        at += 46 + nameLength + extra + comment;
    }
    return out;
}

bool privateKeyOf(const std::wstring& path, crypto::RsaPrivate& key, std::string& error) {
    std::string der;
    const std::string pem = readText(path);
    return (crypto::pemToDer(pem, "PRIVATE KEY", der) || crypto::pemToDer(pem, "RSA PRIVATE KEY", der)) && crypto::parsePrivateKey(der, key, error);
}

/// The facts of a Lumia 930 on 0.1.0.825, for a report made here.
Facts lumia930() {
    Facts f;
    f.meglerVersion = "0.1.0.825";
    f.meglerArch = "ARM";
    f.meglerBuild = "825";
    f.family = "Windows.Mobile";
    f.osVersion = "10.0.15254.603";
    f.osArch = "ARM";
    f.manufacturer = "NOKIA";
    f.model = "RM-1045_1003";
    f.ramBytes = 2018000000ull;
    f.gpu = "Qualcomm Adreno 330";
    return f;
}

void testSeal(const std::wstring& root, const std::wstring& fixtures, const std::wstring& out) {
    printf("sealing a report\n");
    std::string error, der;
    crypto::RsaPublic testPublic;
    crypto::RsaPrivate testPrivate;
    const bool havePublic = crypto::pemToDer(readText(fixtures + L"\\keys\\TEST-ONLY-project-key.public.pem"), "PUBLIC KEY", der) &&
                            crypto::parsePublicKey(der, testPublic, error);
    check(havePublic && testPublic.bits() == 3072, "the inbox's TEST project key read: RSA " + std::to_string(testPublic.bits()) + " " + error);
    const bool havePrivate = privateKeyOf(fixtures + L"\\keys\\TEST-ONLY-project-key.private.pem", testPrivate, error) &&
                             testPrivate.pub.modulus == testPublic.modulus;
    check(havePrivate, "... and its private half, the same key " + error);
    if (!havePublic || !havePrivate) return;

    // Two logs and a package's text, one with personal data in it.
    const std::wstring dir = root + L"\\seal";
    files::makeDirectories(dir);
    const std::wstring log = dir + L"\\megler.log";
    std::string text;
    for (int i = 0; i < 2000; i++) text += format("10:01:%02d.%03d I shell: line %d of the run, user=walterwhite99 the account\r\n", i % 60, i % 1000, i);
    files::write(log, text);
    std::vector<LogInput> inputs = {{"package.txt", {}, "MeglerApp.x_0.1.825.1_arm__7p434m16tbgc6\nthe app: com.example.chat, Chat\n", true},
                                    {"megler.log", log, {}, false}};
    std::vector<ScrubbedFile> scrubbed;
    const bool scrubbedTwo = scrubLogs(inputs, dir + L"\\files", scrubbed, error);
    check(scrubbedTwo && scrubbed.size() == 2 && scrubbed[1].removed == 2000,
          format("two logs scrubbed: %u pieces taken out of the log ", scrubbed.size() > 1 ? scrubbed[1].removed : 0) + error);
    const std::string scrubbedLog = readText(scrubbed.size() > 1 ? scrubbed[1].path : std::wstring());
    check(scrubbedLog.find("walterwhite99") == std::string::npos && scrubbedLog.find("user=[removed:account] the account\r\n") != std::string::npos,
          "the scrubbed log has the account name nowhere, its lines' ends as they were");
    const std::string id = newReportId();
    check(id.size() == 32 && id.find_first_not_of("0123456789abcdef") == std::string::npos && id != newReportId(), "a report_id: 32 hex characters, new each time");
    Fitted fitted;
    check(fit(scrubbed, testPublic, dir + L"\\fit.zip", true, fitted, error) && !fitted.trimmed && fitted.parts == 1 && !files::exists(dir + L"\\fit.zip"),
          format("the logs fit one part as they are (%u bytes of ZIP) ", unsigned(fitted.zipBytes)) + error);

    // report.json of a Lumia 930's report, signed by a software key standing in for the device's.
    crypto::RsaPrivate device;
    check(crypto::rsaGenerate(2048, device, error), "a software device key " + error);
    DeviceKey key;
    key.kind = "hello-attested";
    key.pub = crypto::base64(crypto::subjectPublicKeyInfo(device.pub));
    key.attestation = crypto::base64(attestationBlob("not a real attestation", "nor a chain"));
    ReportInput in;
    in.reportId = id;
    in.created = utcIso(1764597753);
    in.facts = lumia930();
    in.package = "com.example.chat";
    in.name = "Chat\x01 \xD0\xA7\xD0\xB0\xD1\x82";
    in.versionName = "1.2.3";
    in.versionCode = 123;
    in.graphics = "ANGLE";
    in.flags = {"trace-calls", "mesa-env-FDKMT_DUMP_HANG=1", "no flag!", "trace-calls"};
    in.status = "works";
    in.comment = "\xD0\x81\xD0\xBB\xD0\xBA\xD0\xB0 works\r\n\x7F\x1B" "fine\t" + std::string(1200, 'x');
    in.files = filesList(scrubbed);
    in.deviceKey = describe(key);
    Json report = makeReport(in);
    check(report.get("os").get("name").asString() == "Windows.Mobile" && report.get("device").get("ram_mb").asInt() == 1924 &&
              report.get("device").get("soc").asString() == "Snapdragon 800/801" && report.get("tier").asString() == "T2" && !report.has("log"),
          "report.json: the family as the log names it, the memory Windows sees (1924 MB), the Snapdragon, the class; no log member");
    check(report.get("app").get("name").asString() == "Chat \xD0\xA7\xD0\xB0\xD1\x82" &&
              report.get("flags").dump() == "[\"trace-calls\",\"mesa-env-fdkmt_dump_hang=1\"]",
          "control characters out of the app's name; the flags in lower case, each once, those the worker would refuse left out: " +
              report.get("flags").dump());
    const std::string comment = report.get("comment").asString();
    check(comment.rfind("\xD0\x81\xD0\xBB\xD0\xBA\xD0\xB0 works\r\nfine\t", 0) == 0 && comment.find('\x7F') == std::string::npos &&
              comment.size() == 1000 + 4,
          format("the comment: line ends and tabs kept, DEL and ESC taken out, 1000 characters (%u bytes)", unsigned(comment.size())));
    check(report.get("files").size() == 2 && report.get("files").at(1).get("name").asString() == "megler.log" &&
              report.get("files").at(1).get("sha256").asString() == crypto::hex(crypto::sha256(scrubbedLog)),
          "its files: each log's name, size and SHA-256 as zipped");
    std::string signature;
    check(crypto::rsaSign(device, signedBytes(report), signature, error), "report.json signed without its sig " + error);
    report["sig"] = crypto::base64(signature);
    Sealed sealed;
    check(seal(scrubbed, report.dump(), id, testPublic, dir + L"\\payload.zip", sealed, error) && sealed.parts.size() == 1 &&
              !files::exists(dir + L"\\payload.zip"),
          format("sealed: %u bytes of ZIP, %u of blob, %u part ", unsigned(sealed.zipBytes), unsigned(sealed.blob.size()), unsigned(sealed.parts.size())) +
              error);
    check(sealed.blob.size() >= 2 && (unsigned char)sealed.blob[0] == 0x01 && (unsigned char)sealed.blob[1] == 0x80 &&
              sealed.blob.size() == 2 + 384 + 12 + sealed.zipBytes + 16,
          "the blob: 384 (0x0180, big-endian) || the wrapped key || the nonce || the ZIP encrypted || the tag");
    check(sealed.ctSha256 == crypto::hex(crypto::sha256(sealed.blob)), "ct_sha256 is the blob's");
    const Json header = makeHeader(report, sealed.ctSha256, sealed.parts.size());
    check(header.dump() == "{\"created\":\"2025-12-01T14:02:33Z\",\"kind\":\"app\",\"log\":{\"ct_sha256\":\"" + sealed.ctSha256 +
                               "\",\"enc\":\"rsa3072-oaep-sha256+aes256-gcm\",\"parts\":1},\"megler\":{\"arch\":\"ARM\",\"version\":\"0.1.0.825\"},"
                               "\"report_id\":\"" + id + "\",\"v\":1}",
          "the public header: routing alone, nothing of the phone, the app or the person: " + header.dump());
    const Outgoing o = outgoing(header, sealed);
    check(o.title == "report v1 " + id && o.body == "```json\n" + header.dump() + "\n```" && o.comments.size() == 1 &&
              o.comments[0].rfind("part 1/1\n", 0) == 0 && o.comments[0].size() <= 60000,
          "the issue: its title, the header in one ```json block, one comment \"part 1/1\"");
    check(o.body.find("RM-1045") == std::string::npos && o.body.find("com.example.chat") == std::string::npos &&
              o.body.find("works") == std::string::npos && o.body.find("sig") == std::string::npos,
          "the issue's text has neither the model, nor the app, nor the status, nor a key");
    Json readHeader;
    std::string blob, zip;
    check(readBack(o.title, o.body, o.comments, readHeader, blob, error) && readHeader == header && blob == sealed.blob,
          "read back from the issue: the header and the blob " + error);
    check(openBlob(blob, testPrivate, zip, error) && zip.size() == sealed.zipBytes && zip.compare(0, 4, "PK\x03\x04") == 0,
          "opened again with the TEST private key: a ZIP " + error);
    const auto entries = zipEntries(zip);
    check(entries.size() == 3 && entries[0].first == "package.txt" && entries[1].first == "megler.log" && entries[2].first == "report.json",
          "it holds the scrubbed logs, then report.json");
    std::string inside, log2;
    Json readReport;
    check(zipEntry(zip, "report.json", inside) && inside == report.dump() && Json::parse(inside, readReport) && zipEntry(zip, "megler.log", log2) &&
              log2 == scrubbedLog,
          "report.json in it is the canonical report, and megler.log the scrubbed log");
    std::string sigBytes;
    crypto::unbase64(readReport.get("sig").asString(), sigBytes);
    check(crypto::rsaVerify(device.pub, signedBytes(readReport), sigBytes), "the signature verifies over report.json read back without its sig");
    std::vector<std::string> spoiled = o.comments;
    spoiled[0][100] = spoiled[0][100] == 'A' ? 'B' : 'A';
    check(!readBack(o.title, o.body, spoiled, readHeader, blob, error), "a part changed: its SHA-256 is not the header's (" + error + ")");
    if (!out.empty()) {
        // For tools/report-check.py: the issue as GitHub would have it, the device key's public half.
        Json issue = Json::object();
        issue["title"] = o.title;
        issue["body"] = o.body;
        Json comments = Json::array();
        for (const std::string& c : o.comments) comments.push(c);
        issue["comments"] = comments;
        issue["device_pub"] = key.pub;
        issue["scrubbed_log"] = scrubbedLog;
        files::write(out + L"\\sealed-issue.json", issue.pretty());
    }

    // A log too large for 30 parts: the older file goes, then the middle of the newer; all logs that cannot fit are refused.
    std::string big;
    uint32_t x = 12345;
    while (big.size() < (5u << 20)) {
        // (Random hex, which deflate cannot shrink much: some 2.5 MB of ZIP.)
        x = x * 1103515245u + 12345u;
        big += format("10:00:00.000 I %08x%08x%08x%08x\n", x, x * 7, x * 13, x * 31);
    }
    files::write(dir + L"\\big.log", big);
    std::vector<ScrubbedFile> large;
    std::vector<LogInput> bigInputs = {{"megler.log", dir + L"\\big.log", {}, false}, {"megler.prev.log", dir + L"\\big.log", {}, false}};
    scrubLogs(bigInputs, dir + L"\\files-big", large, error);
    Fitted fitBig;
    check(fit(large, testPublic, dir + L"\\big.zip", true, fitBig, error) && fitBig.trimmed && fitBig.parts <= v1::maxParts && large.size() == 1,
          format("two logs of 5 MB of hex: the older left out, the newer cut, %u parts of %u at most ", unsigned(fitBig.parts), unsigned(v1::maxParts)) +
              error);
    const std::string cut = large.empty() ? std::string() : readText(large[0].path);
    check(cut.rfind("10:00:00.000 I ", 0) == 0 && cut.find("\n[Megler: ") != std::string::npos && cut.find("bytes of this log left out here") != std::string::npos,
          "the log that was cut keeps its first lines, and says where it was cut");
    Sealed bigSealed;
    report["files"] = filesList(large);
    check(seal(large, report.dump(), id, testPublic, dir + L"\\big2.zip", bigSealed, error) && bigSealed.parts.size() <= v1::maxParts &&
              bigSealed.blob.size() <= maxBlobBytes() && bigSealed.parts.size() > 1 && bigSealed.parts.back().size() <= 58668,
          format("... sealed with its report.json in %u parts of 44000 bytes ", unsigned(bigSealed.parts.size())) + error);
    std::vector<ScrubbedFile> refused;
    scrubLogs(bigInputs, dir + L"\\files-refused", refused, error);
    Fitted tooBig;
    check(!fit(refused, testPublic, dir + L"\\refused.zip", false, tooBig, error) && tooBig.tooBig,
          "all logs (no trimming) that cannot fit: refused, \"" + error + "\"");
    check(maxBlobBytes() == 30u * 44000u, format("30 parts carry %llu bytes", (unsigned long long)maxBlobBytes()));
    check(zipName("megler.log", false) == "megler.log" && zipName("MeglerApp.com.x.ab12/megler.prev.log", true) == "MeglerApp.com.x.ab12/megler.prev.log" &&
              zipName("shared/settings.ini", true) == "shared/settings.ini.txt" &&
              zipName("shared/apps/com.x/settings.ini", true) == "shared.apps.com.x/settings.ini.txt" &&
              zipName("Megler/flags.txt", false) == "Megler.flags.txt" && zipName("odd name!.LOG", false) == "odd_name_.log" &&
              zipName(".hidden", false) == "x.hidden.txt",
          "names the worker takes: a folder at the most, .log or .txt, nothing but letters, digits, . _ -");
}

/// The inbox's own reports (megler-reports/inbox's shared/fixtures/report-app and report-all, made by its worker's code):
/// read back and opened as the worker would, and their known answers met -- the canonical bytes the device key signed, its
/// signature, AES-256-GCM's ciphertext for the fixed key and nonce, the blob, report.json's exact bytes.
void testSample(const std::wstring& fixtures, const char* which) {
    printf("the inbox's sample report %s\n", which);
    const std::wstring dir = fixtures + L"\\" + widen(which);
    std::string error;
    Json wantHeader, wantReport, answers;
    check(Json::parse(readText(dir + L"\\header.json"), wantHeader, &error) && Json::parse(readText(dir + L"\\report.json"), wantReport, &error) &&
              Json::parse(readText(dir + L"\\known-answers.json"), answers, &error),
          "its header.json, report.json and known-answers.json read " + error);
    std::vector<std::string> comments;
    for (int i = 1;; i++) {
        const std::wstring part = dir + L"\\part-" + std::to_wstring(i) + L".txt";
        if (!files::exists(part)) break;
        comments.push_back(readText(part));
    }
    std::string title = readText(dir + L"\\title.txt");
    while (!title.empty() && (title.back() == '\n' || title.back() == '\r')) title.pop_back();
    Json header;
    std::string blob, zip, reportJson;
    check(readBack(title, readText(dir + L"\\body.md"), comments, header, blob, error) && header == wantHeader,
          format("its issue read back: the header, %u parts ", unsigned(comments.size())) + error);
    check(readText(dir + L"\\body.md") == "```json\n" + header.dump() + "\n```\n", "its body is the header's canonical JSON, as Megler writes it");
    check(crypto::hex(crypto::sha256(blob)) == answers.get("blob_sha256").asString() && blob.size() == size_t(answers.get("blob_length").asInt()),
          "the blob is the known one");
    crypto::RsaPrivate project;
    check(privateKeyOf(fixtures + L"\\keys\\TEST-ONLY-project-key.private.pem", project, error) && openBlob(blob, project, zip, error) &&
              zip == readText(dir + L"\\plaintext.zip"),
          "opened with the TEST project key: plaintext.zip " + error);
    Json report;
    check(zipEntry(zip, "report.json", reportJson) && reportJson == readText(dir + L"\\report.json") && Json::parse(reportJson, report) &&
              report == wantReport && report.dump() == reportJson,
          "its report.json, byte for byte the fixture's, and Megler's canonical JSON of it the same bytes");
    const std::string signedText = signedBytes(report);
    check(signedText == readText(dir + L"\\signed-bytes.json") && crypto::hex(crypto::sha256(signedText)) == answers.get("signed_bytes_sha256").asString(),
          "report.json without sig is the worker's signed-bytes.json, byte for byte");
    // AES-GCM for the fixed key and nonce: Megler's BCrypt gives the worker's ciphertext.
    std::string ct;
    check(crypto::aesGcmEncrypt(fromHex(answers.get("aes_key_hex").asString()), fromHex(answers.get("nonce_hex").asString()),
                                readText(dir + L"\\plaintext.zip"), ct, error) &&
              crypto::hex(crypto::sha256(ct)) == answers.get("gcm_ciphertext_and_tag_sha256").asString(),
          "AES-256-GCM of plaintext.zip with the known key and nonce: the known ciphertext " + error);
    // A signed one's signature, by the TEST device key.
    if (report.has("sig")) {
        crypto::RsaPrivate device;
        std::string sig, der;
        const bool read = privateKeyOf(fixtures + L"\\keys\\TEST-ONLY-device-key.private.pem", device, error);
        crypto::RsaPublic pub;
        check(read && crypto::unbase64(report.get("sig").asString(), sig) && crypto::rsaVerify(device.pub, signedText, sig) &&
                  crypto::unbase64(report.get("device_key").get("pub").asString(), der) && crypto::parsePublicKey(der, pub, error) &&
                  pub.modulus == device.pub.modulus,
              "its signature verifies with the TEST device key, which its device_key.pub is " + error);
    }
    // Each file its files list names, as listed.
    bool listed = report.get("files").size() > 0;
    for (const Json& f : report.get("files").items()) {
        std::string data;
        listed = listed && zipEntry(zip, f.get("name").asString(), data) && data.size() == size_t(f.get("size").asInt()) &&
                 crypto::hex(crypto::sha256(data)) == f.get("sha256").asString();
    }
    check(listed, format("each of its %u files as its files list says", unsigned(report.get("files").size())));
}

/// Reports as the form makes them, from the inbox's sample log (an HP Elite x3 on 0.1.0.844 whose app crashes), sealed under
/// the TEST project key: the app's signed by the TEST device key with the fixture's attestation, all logs' with no key.
/// Written as the issue's files (title.txt, body.md, part-N.txt) for the worker's own check (tools/report-check.py
/// --worker: python -m worker check), which must accept the first and quarantine the second.
void testEndToEnd(const std::wstring& root, const std::wstring& fixtures, const std::wstring& out) {
    printf("reports made from the inbox's sample log, for the worker's own check\n");
    std::string error;
    crypto::RsaPublic project;
    crypto::RsaPrivate device;
    std::string der;
    Json sample;
    const bool keys = crypto::pemToDer(readText(fixtures + L"\\keys\\TEST-ONLY-project-key.public.pem"), "PUBLIC KEY", der) &&
                      crypto::parsePublicKey(der, project, error) && privateKeyOf(fixtures + L"\\keys\\TEST-ONLY-device-key.private.pem", device, error) &&
                      Json::parse(readText(fixtures + L"\\report-app\\report.json"), sample);
    check(keys && files::exists(fixtures + L"\\sample-log\\megler.log"), "the TEST keys, the sample report's attestation and the sample log " + error);
    if (!keys) return;
    const std::wstring log = fixtures + L"\\sample-log\\megler.log", package = fixtures + L"\\sample-log\\package.txt";
    for (int all = 0; all < 2; all++) {
        const std::wstring dir = root + (all ? L"\\e2e-all" : L"\\e2e-app");
        std::vector<LogInput> inputs;
        if (!all) {
            inputs = {{"package.txt", package, {}, true}, {"megler.log", log, {}, false}};
        } else {
            const std::string app = "MeglerApp.com.example.notes.4d2a6c8e0b1f3a5c7e9d1b3f5a7";
            inputs = {{"summary.txt", {}, "Megler's logs\r\n\r\nMegler: 0.1.0.844\r\n", true},
                      {zipName("Megler/megler.log", true), log, {}, false},
                      {zipName(app + "/megler.log", true), log, {}, false},
                      {zipName(app + "/package.txt", true), package, {}, true}};
        }
        std::vector<ScrubbedFile> scrubbed;
        Fitted fitted;
        const std::string id = newReportId();
        const bool made = scrubLogs(inputs, dir + L"\\files", scrubbed, error) && fit(scrubbed, project, dir + L"\\fit.zip", !all, fitted, error);
        check(made, std::string(all ? "all logs" : "the app's log") + " scrubbed and fitted " + error);
        if (!made) continue;
        ReportInput in;
        in.reportId = id;
        in.allLogs = all != 0;
        in.created = utcIso(unixNow());
        in.facts.meglerVersion = "0.1.0.844";
        in.facts.meglerArch = "ARM";
        in.facts.meglerBuild = "844";
        in.facts.family = "Windows.Mobile";
        in.facts.osVersion = "10.0.15254.603";
        in.facts.osArch = "ARM";
        in.facts.manufacturer = "HP";
        in.facts.model = "Elite x3";
        in.facts.ramBytes = 3355443200ull; // the log's "3.20 GB of memory"
        in.facts.gpu = "Qualcomm Adreno 530";
        in.package = "com.example.notes";
        in.name = "Example Notes";
        in.versionName = "3.2.1";
        in.versionCode = 30201;
        in.packages = {"com.example.notes"};
        in.graphics = "ANGLE";
        in.status = "broken";
        unsigned removed = 0;
        in.comment = scrub::text("It ends when a note with a picture opens; mail me at walter@example.com", removed);
        in.files = filesList(scrubbed);
        DeviceKey key;
        if (!all) {
            key.kind = "hello-attested";
            key.pub = sample.get("device_key").get("pub").asString();
            key.attestation = sample.get("device_key").get("attestation").asString();
        }
        in.deviceKey = describe(key);
        Json report = makeReport(in);
        check(report.get("comment").asString().find("walter@") == std::string::npos && report.get("tier").asString() == "T4",
              "its comment scrubbed (" + report.get("comment").asString() + "), the class T4");
        if (!all) {
            std::string sig;
            check(crypto::rsaSign(device, signedBytes(report), sig, error), "signed by the TEST device key " + error);
            report["sig"] = crypto::base64(sig);
        }
        Sealed sealed;
        check(seal(scrubbed, report.dump(), id, project, dir + L"\\payload.zip", sealed, error), "sealed with its report.json " + error);
        const Outgoing o = outgoing(makeHeader(report, sealed.ctSha256, sealed.parts.size()), sealed);
        if (out.empty()) continue;
        const std::wstring issue = out + (all ? L"\\e2e-all" : L"\\e2e-app");
        files::makeDirectories(issue);
        bool written = files::write(issue + L"\\title.txt", o.title + "\n") && files::write(issue + L"\\body.md", o.body + "\n");
        for (size_t i = 0; i < o.comments.size(); i++) written = written && files::write(issue + L"\\part-" + std::to_wstring(i + 1) + L".txt", o.comments[i]);
        check(written, format("written for the worker: %u part(s)", unsigned(o.comments.size())));
    }
}

/// What the worker asks of a log, asked by Megler first (shell/ReportLogCheck.h): the inbox's sample log, made-up logs
/// the worker refuses, and real logs (--log, --check-log), whose verdicts tools/report-check.py holds against the worker's
/// own worker/logcheck.py.
void testLogCheck(const std::wstring& fixtures, const std::vector<std::wstring>& logs, const std::wstring& out) {
    printf("the worker's log checks, asked first\n");
    const std::string sample = readText(fixtures + L"\\sample-log\\megler.log");
    const LogHeader h = logHeader(sample);
    check(meglerLogProblem(sample).empty() && h.found && h.version == "0.1.0.844" && h.arch == "ARM" && h.family == "Windows.Mobile" &&
              h.osVersion == "10.0.15254.603",
          "the inbox's sample log passes; its header: Megler " + h.version + " " + h.arch + ", " + h.family + " " + h.osVersion);
    check(logHasDevice(sample, "HP", "Elite x3", 3276) && !logHasDevice(sample, "HP", "Elite x3", 2000) && !logHasDevice(sample, "HP", "Elite", 3276) &&
              logHasDevice(sample, "HP", "Elite x3", 3150),
          "its phone: line is the HP Elite x3 of 3.20 GB (within 6 %), no other");
    check(logOpensApp(sample, "com.example.notes") && !logOpensApp(sample, "com.example") && !logOpensApp(sample, "com.example.notesx"),
          "it opens com.example.notes, and nothing else by a part of its name");
    std::string lines;
    const std::string header = "10:00:00.100 I shell: Megler for Windows 10 Mobile 0.1.0.844 (ARM, Windows.Mobile 10.0.15254.603)\n";
    for (int i = 1; i <= 6; i++) lines += format("10:00:0%d.000 I shell: line %d\n", i, i);
    check(meglerLogProblem(header + lines).empty(), "a header and six timed lines: taken");
    check(!meglerLogProblem("a line without a time\n" + header + lines).empty(), "a first line without a time: refused");
    check(!meglerLogProblem(header + "10:00:01.000 I x\n").empty(), "two timed lines: too few");
    std::string untimed = header + lines;
    for (int i = 0; i < 20; i++) untimed += "\tat a.b.C.d(C.java:1)\n";
    check(!meglerLogProblem(untimed).empty(), "seven timed lines of 27: too few with a time");
    check(!meglerLogProblem(header + lines + "09:00:00.000 I shell: back an hour\n").empty(), "the time going back an hour: refused");
    check(meglerLogProblem(header + lines + "10:00:02.000 I shell: back four seconds\n").empty(), "... four seconds: taken (threads)");
    check(meglerLogProblem(header + lines + "10:00:06.500 I shell: app: suspending\n09:00:00.000 I shell: app: resuming\n").empty(),
          "back an hour beside a suspension: taken");
    check(meglerLogProblem("23:59:58.000 I shell: Megler for Windows 10 Mobile 0.1.0.844 (ARM, Windows.Mobile 10.0.15254.603)\n"
                           "23:59:59.000 I a\n00:00:01.000 I b\n00:00:02.000 I c\n00:00:03.000 I d\n00:00:04.000 I e\n")
                  .empty(),
          "over midnight: taken");
    check(meglerLogProblem(lines + "10:00:06.500 I shell: Megler for Windows 10 Mobile 0.1.0.844 (ARM, Windows.Mobile 10.0.15254.603)\n").empty(),
          "the header on the seventh line: taken");
    check(!meglerLogProblem(lines + header).empty(), "... six seconds before the line above it: refused (the time goes back)");
    std::string late = lines;
    for (int i = 0; i < 20; i++) late += "10:00:07.000 I shell: more\n";
    check(!meglerLogProblem(late + header).empty(), "the header after the first 20 lines: refused");
    check(!meglerLogProblem("25:00:00.000 I x\n" + header + lines).empty(), "hour 25: no time of day");
    check(isMeglerLog("megler.log") && isMeglerLog("megler.prev.log") && isMeglerLog("megler.prev2.log") && isMeglerLog("MeglerApp.x/megler.prev.log") &&
              !isMeglerLog("megler-boot.txt") && !isMeglerLog("package.txt") && !isMeglerLog("megler.prev.x.log"),
          "which files are Megler's logs");
    // Real logs: their verdicts, for the worker's own (tools/report-check.py).
    std::string verdicts;
    for (const std::wstring& path : logs) {
        std::string text;
        if (!files::read(path, text)) continue;
        const LogHeader lh = logHeader(text);
        verdicts += narrow(path) + "\t" + meglerLogProblem(text) + "\t" + (lh.found ? lh.version + " " + lh.arch + " " + lh.family + " " + lh.osVersion : "") + "\n";
    }
    if (!out.empty() && !verdicts.empty()) files::write(out + L"\\log-checks.txt", verdicts);
    printf("    %u real logs' verdicts written for the worker's\n", unsigned(logs.size()));
}

// MARK: The queue

/// A call of the mock's own (its plan, its state).
std::string mockCall(const std::wstring& base, const std::string& path, const std::string& body) {
    using namespace winrt::Windows::Web::Http;
    try {
        // (Nothing from Windows's cache: the mock's state changes between two asks.)
        winrt::Windows::Web::Http::Filters::HttpBaseProtocolFilter filter;
        filter.CacheControl().ReadBehavior(winrt::Windows::Web::Http::Filters::HttpCacheReadBehavior::MostRecent);
        filter.CacheControl().WriteBehavior(winrt::Windows::Web::Http::Filters::HttpCacheWriteBehavior::NoCache);
        HttpClient client(filter);
        HttpRequestMessage r(body.empty() ? HttpMethod::Get() : HttpMethod::Post(), winrt::Windows::Foundation::Uri(base + widen(path)));
        if (!body.empty()) r.Content(HttpStringContent(widen(body), winrt::Windows::Storage::Streams::UnicodeEncoding::Utf8, L"application/json"));
        return narrow(std::wstring(client.SendRequestAsync(r).get().Content().ReadAsStringAsync().get()));
    } catch (const winrt::hresult_error& e) {
        return "error " + narrow(e.message());
    }
}

Json mockState(const std::wstring& base) {
    Json j;
    Json::parse(mockCall(base, "/__mock/state", ""), j);
    return j;
}

Outgoing sampleReport(unsigned parts) {
    Outgoing o;
    o.reportId = newReportId();
    o.title = "report v1 " + o.reportId;
    o.body = "```json\n{\"report_id\":\"" + o.reportId + "\"}\n```";
    for (unsigned i = 0; i < parts; i++) o.comments.push_back(format("part %u/%u\n", i + 1, parts) + std::string(1000, char('A' + i)));
    return o;
}

/// The issue of the mock with that title, and how many there are of it.
const Json* issueOf(const Json& state, const std::string& title, int* count) {
    const Json* found = nullptr;
    *count = 0;
    for (const Json& i : state.get("issues").items())
        if (i.get("title").asString() == title) found = &i, (*count)++;
    return found;
}

std::vector<std::string> bodiesOf(const Json* issue) {
    std::vector<std::string> out;
    if (issue)
        for (const Json& c : issue->get("comments").items()) out.push_back(c.get("body").asString());
    return out;
}

/// The queue's first entry, or an empty one (a check that fails, not a crash).
Entry first(const Queue& q) {
    const std::vector<Entry> all = q.entries();
    return all.empty() ? Entry() : all[0];
}

void testQueue(const std::wstring& root, const std::wstring& mock, const std::string& token) {
    printf("the queue, against tools/report-inbox-mock.py at %s\n", narrow(mock).c_str());
    Endpoint e;
    e.api = mock;
    e.token = token;
    e.timeoutSeconds = 4;
    e.pauseMs = 0;
    e.partRetriesMs = {};
    e.userAgent = "Megler/0.1.0.0 (tests)";
    const std::wstring folder = root + L"\\queue";
    files::removeTree(folder);
    files::makeDirectories(folder);
    const int64_t now = 1764597753;
    std::string error;
    int count = 0;
    const auto clock = [&mock](int64_t at) { mockCall(mock, "/__mock/now", format("{\"now\": %lld}", (long long)at)); };
    // A report made afresh as shell/Report.cpp makes it: a new report_id, the same parts' kind.
    unsigned resealed = 0;
    const Reseal reseal = [&resealed](const std::wstring&, Outgoing& fresh, bool&, std::string&) {
        resealed++;
        fresh = sampleReport(2);
        return true;
    };
    const Reseal askUser = [](const std::wstring&, Outgoing&, bool& needsUser, std::string& why) {
        needsUser = true;
        why = "Windows Hello signs it";
        return false;
    };

    // Sent whole, and never again.
    mockCall(mock, "/__mock/reset", "{}");
    clock(now);
    Queue q(folder);
    const Outgoing a = sampleReport(3);
    check(q.add(a, "Chat", now, error) && q.entries().size() == 1, "a report queued " + error);
    check(!q.add(a, "Chat", now, error), "the same report_id refused while it waits (" + error + ")");
    check(q.run(e, now, reseal) == 1 && q.entries().empty() && q.accepted(a.reportId), "sent whole: out of the queue, its report_id taken");
    Json state = mockState(mock);
    const Json* issue = issueOf(state, a.title, &count);
    check(count == 1 && issue && issue->get("body").asString() == a.body && bodiesOf(issue) == a.comments,
          "GitHub has one issue, its body, and the three parts as comments in order");
    check(!q.add(a, "Chat", now, error) && q.run(e, now, reseal) == 0, "a report_id once taken is never queued or sent again (" + error + ")");
    int64_t last = 0;
    check(q.sentCount(&last) == 1 && last == now, "the sent count and when");

    // No network: it waits, and goes later.
    Endpoint nowhere = e;
    nowhere.api = L"http://127.0.0.1:9"; // (the discard port: nothing listens there)
    const Outgoing b = sampleReport(2);
    q.add(b, "Game", now, error);
    check(q.run(nowhere, now, reseal) == 0, "with no network nothing is sent");
    auto entries = q.entries();
    check(entries.size() == 1 && entries[0].state == EntryState::waiting && entries[0].attempts == 1 && entries[0].nextTry == now + 60 &&
              !entries[0].error.empty() && entries[0].reportId == b.reportId,
          "it waits a minute, why said, its report_id kept (nothing reached GitHub): " + (entries.empty() ? std::string() : entries[0].error));
    check(q.run(e, now + 30, reseal) == 0 && issueOf(mockState(mock), b.title, &count) == nullptr, "not tried before it is due");
    check(Queue(folder).run(e, now + 61, reseal) == 1 && issueOf(mockState(mock), b.title, &count) && count == 1,
          "sent once due, by a new Queue over the same folder (as at Megler's next start)");

    // The issue made, its answer lost: the next try finds it and makes no second one.
    const Outgoing c = sampleReport(3);
    q.add(c, "Lost", now, error);
    mockCall(mock, "/__mock/plan", "[{\"call\": \"create\", \"fault\": \"drop-after\"}]");
    check(q.run(e, now, reseal) == 0, "the issue's answer lost: not sent yet");
    check(q.run(e, now + 120, reseal) == 1, "two minutes on, the next try finds the issue and finishes it");
    state = mockState(mock);
    issue = issueOf(state, c.title, &count);
    check(count == 1 && bodiesOf(issue) == c.comments && q.accepted(c.reportId), format("one issue (%d), its parts once each", count));

    // A part's answer lost: the next try sends only what is not there.
    const Outgoing d = sampleReport(4);
    q.add(d, "Parts", now, error);
    mockCall(mock, "/__mock/plan", "[{\"call\": \"comment\"}, {\"call\": \"comment\", \"fault\": \"drop-after\"}]");
    check(q.run(e, now, reseal) == 0 && q.entries().size() == 1 && first(q).partsSent == 1 && first(q).issue > 0,
          "the second part's answer lost: one part counted, the issue kept");
    check(q.run(e, now + 120, reseal) == 1, "the next try finishes it");
    state = mockState(mock);
    issue = issueOf(state, d.title, &count);
    check(bodiesOf(issue) == d.comments, "each part once, in order");

    // A server error, then the rate limits, within the inbox's 15 minutes.
    const Outgoing f = sampleReport(2);
    q.add(f, "Errors", now, error);
    mockCall(mock, "/__mock/plan", "[{\"call\": \"comment\", \"fault\": \"status\", \"status\": 502}]");
    check(q.run(e, now, reseal) == 0 && first(q).nextTry == now + 60, "a 502: tried again in a minute");
    mockCall(mock, "/__mock/plan", "[{\"call\": \"comment\", \"fault\": \"status\", \"status\": 429, \"headers\": {\"Retry-After\": \"120\"}}]");
    check(q.run(e, now + 60, reseal) == 0 && first(q).nextTry == now + 60 + 120, "a 429 with Retry-After: 120 waits two minutes");
    mockCall(mock, "/__mock/plan", format("[{\"call\": \"comment\", \"fault\": \"status\", \"status\": 403, \"message\": \"API rate limit exceeded\", "
                                          "\"headers\": {\"X-RateLimit-Remaining\": \"0\", \"X-RateLimit-Reset\": \"%lld\"}}]",
                                          (long long)(now + 600)));
    check(q.run(e, now + 180, reseal) == 0 && first(q).nextTry == now + 600, "a 403 with nothing left of the hour waits for its reset");
    check(q.run(e, now + 600, reseal) == 1, "then goes, ten minutes after its issue");
    state = mockState(mock);
    issue = issueOf(state, f.title, &count);
    check(count == 1 && bodiesOf(issue) == f.comments && resealed == 0, "each part once, under its first report_id");

    // A part that fails tried again within the run.
    Endpoint again = e;
    again.partRetriesMs = {0};
    const Outgoing r = sampleReport(2);
    q.add(r, "Retried", now, error);
    mockCall(mock, "/__mock/plan", "[{\"call\": \"comment\", \"fault\": \"status\", \"status\": 502}]");
    check(q.run(again, now, reseal) == 1, "a part's 502 tried again at once within the run: sent in one");
    state = mockState(mock);
    issue = issueOf(state, r.title, &count);
    check(bodiesOf(issue) == r.comments, "each part once");

    // Parts that could not go within the inbox's 15 minutes: the report goes afresh under a new report_id.
    const Outgoing x = sampleReport(3);
    q.add(x, "Expired", now, error);
    mockCall(mock, "/__mock/plan", "[{\"call\": \"comment\", \"fault\": \"status\", \"status\": 503}]");
    check(q.run(e, now, reseal) == 0, "its first part refused (503)");
    clock(now + 14 * 60);
    check(q.run(e, now + 14 * 60, reseal) == 1 && resealed == 1 && !q.accepted(x.reportId),
          "fourteen minutes on its issue is past saving: made afresh and sent under a new report_id");
    state = mockState(mock);
    issue = issueOf(state, x.title, &count);
    check(count == 1 && bodiesOf(issue).empty(), "the old issue left as it was, for the worker to delete");
    clock(now);

    // A token GitHub does not take: failed, said, not tried again by itself.
    Endpoint badToken = e;
    badToken.token = "not-the-token";
    const Outgoing g = sampleReport(1);
    q.add(g, "Token", now, error);
    check(q.run(badToken, now, reseal) == 0 && first(q).state == EntryState::failed && first(q).error.find("401") != std::string::npos,
          "a token refused (401): failed, \"" + first(q).error + "\"");
    check(q.run(e, now + 99999, reseal) == 0 && first(q).state == EntryState::failed, "a failed report is not tried again by itself");
    check(q.retry(g.reportId) && q.run(e, now + 99999, reseal) == 1 && resealed == 1, "Try Again sends it, under its report_id (nothing had reached GitHub)");
    check(issueOf(mockState(mock), g.title, &count) && count == 1, "one issue");

    // The issue deleted by the inbox before every part came: made afresh under a new report_id.
    const Outgoing h = sampleReport(3);
    q.add(h, "Deleted", now, error);
    mockCall(mock, "/__mock/plan", "[{\"call\": \"comment\"}, {\"call\": \"comment\", \"fault\": \"status\", \"status\": 503}]");
    q.run(e, now, reseal);
    state = mockState(mock);
    issue = issueOf(state, h.title, &count);
    mockCall(mock, "/__mock/delete", format("{\"number\": %lld}", issue ? (long long)issue->get("number").asInt() : 0LL));
    check(q.run(e, now + 120, reseal) == 1 && resealed == 2 && q.entries().empty(), "its issue deleted meanwhile: made afresh, sent whole");
    // Without a way to make it afresh it fails, and says why.
    const Outgoing h2 = sampleReport(3);
    q.add(h2, "Deleted", now, error);
    mockCall(mock, "/__mock/plan", "[{\"call\": \"comment\"}, {\"call\": \"comment\", \"fault\": \"status\", \"status\": 503}]");
    q.run(e, now);
    state = mockState(mock);
    issue = issueOf(state, h2.title, &count);
    mockCall(mock, "/__mock/delete", format("{\"number\": %lld}", issue ? (long long)issue->get("number").asInt() : 0LL));
    const unsigned sentH2 = q.run(e, now + 120);
    entries = q.entries();
    check(sentH2 == 0 && entries.size() == 1 && entries[0].state == EntryState::failed && entries[0].error.find("removed") != std::string::npos,
          "... and without one: failed, \"" + (entries.empty() ? std::string() : entries[0].error) + "\"");
    check(!entries.empty() && q.remove(entries[0].id) && q.entries().empty(), "a failed report taken out of the queue");

    // Made afresh where only the user can (Windows Hello signs it): it waits for Send Again.
    const Outgoing u = sampleReport(2);
    q.add(u, "Hello", now, error);
    mockCall(mock, "/__mock/plan", "[{\"call\": \"comment\", \"fault\": \"status\", \"status\": 503}]");
    q.run(e, now, askUser);
    clock(now + 14 * 60);
    check(q.run(e, now + 14 * 60, askUser) == 0 && first(q).state == EntryState::needsUser, "past saving and signed by Windows Hello: it waits for the user");
    check(q.run(e, now + 99999, askUser) == 0, "and is not tried by itself");
    check(q.resealNow(first(q).id, reseal, error) && first(q).state == EntryState::waiting && q.run(e, now + 99999, reseal) == 1,
          "Send Again makes it afresh, and it goes " + error);
    clock(now);

    // An answer that never comes (past the timeout): unsure, then found.
    const Outgoing s = sampleReport(1);
    q.add(s, "Slow", now, error);
    mockCall(mock, "/__mock/plan", "[{\"call\": \"create\", \"fault\": \"slow\", \"seconds\": 6}]");
    check(q.run(e, now, reseal) == 0, "an answer slower than the timeout: not sent yet");
    std::this_thread::sleep_for(std::chrono::seconds(3));
    const unsigned before = resealed;
    check(q.run(e, now + 120, reseal) == 1 && resealed == before, "the next try finds the issue and finishes it, under its report_id");
    issueOf(mockState(mock), s.title, &count);
    check(count == 1, format("one issue (%d)", count));

    // A second between posts, as GitHub asks.
    Endpoint paced = e;
    paced.pauseMs = 300;
    const Outgoing p = sampleReport(3);
    q.add(p, "Paced", now, error);
    const auto t0 = std::chrono::steady_clock::now();
    q.run(paced, now, reseal);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    check(ms >= 850, format("three parts 300 ms apart took %.0f ms", ms));
    state = mockState(mock);
    printf("    the mock was called: %s\n", state.get("calls").dump().c_str());
}

/// The device key's parts that run without a user: the system id hashed, the summary's member.
void testDeviceKey() {
    printf("the device key\n");
    const std::string hash = systemIdHash();
    check(hash.empty() || (hash.size() == 64 && hash.find_first_not_of("0123456789abcdef") == std::string::npos && hash == systemIdHash()),
          hash.empty() ? "no system id for the publisher in this process (not a package): none" : "the system id hashed: 64 hex digits, the same each time");
    const DeviceKey none;
    check(describe(none).dump() == "{\"kind\":\"none\"}", "no key: {\"kind\":\"none\"}");
    DeviceKey id;
    id.kind = "system-id";
    id.idHash = std::string(64, 'a');
    check(describe(id).dump() == "{\"id_hash\":\"" + std::string(64, 'a') + "\",\"kind\":\"system-id\"}", "system-id: its hash");
    check(!deviceKey::helloChosen(), "no Windows Hello key unless the user opted in");
    check(reportConfig::token().empty() && reportConfig::keyName().empty() && reportConfig::publicKey().bits() == 0,
          "a build without ReportBuild.h (this one) has no token and no key");
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) {
        printf("usage: mg_report_tests <scratch> <app/Megler/reports> [--fixtures DIR] [--out DIR] [--mock URL --token TOKEN] [--log FILE]...\n");
        return 2;
    }
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    const std::wstring root = argv[1], data = argv[2];
    std::wstring fixtures = data + L"\\fixtures", out, mock;
    std::string token;
    std::vector<std::wstring> logs, checked;
    for (int i = 3; i + 1 < argc; i += 2) {
        const std::wstring k = argv[i], v = argv[i + 1];
        if (k == L"--fixtures") fixtures = v;
        else if (k == L"--out") out = v;
        else if (k == L"--mock") mock = v;
        else if (k == L"--token") token = narrow(v);
        else if (k == L"--log") logs.push_back(v);
        else if (k == L"--check-log") checked.push_back(v);
    }
    files::removeTree(root);
    gLocal = root + L"\\LocalState";
    if (!files::makeDirectories(gLocal) || (!out.empty() && !files::makeDirectories(out))) {
        printf("the scratch folder could not be made (error %lu)\n", GetLastError());
        return 2;
    }
    shellLog::initialize(gLocal);
    settings::load(gLocal, std::wstring(), std::string());
    printf("compatibility reports (shell/Report*.cpp)\n");
    testJson(out);
    testScrub(data, logs, out);
    testCrypto();
    testFacts();
    testText();
    testSeal(root, fixtures, out);
    for (const char* which : {"report-app", "report-all"}) {
        if (files::exists(fixtures + L"\\" + widen(which) + L"\\header.json")) testSample(fixtures, which);
        else check(false, std::string("the inbox's fixture ") + which + " is in " + narrow(fixtures));
    }
    testEndToEnd(root, fixtures, out);
    checked.insert(checked.end(), logs.begin(), logs.end());
    testLogCheck(fixtures, checked, out);
    if (!mock.empty()) testQueue(root, mock, token);
    else printf("(no --mock: the queue was not run against a GitHub of the tests' own)\n");
    testDeviceKey();
    shellLog::flush();
    printf("reports: %d checks, %d failed\n", gChecks, gFailed);
    return gFailed ? 1 : 0;
}
