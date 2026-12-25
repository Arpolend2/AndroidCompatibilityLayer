#include "pch.h"

#include "shell/Report.h"

#include "megler.h"
#include "shell/AppPackage.h"
#include "shell/Files.h"
#include "shell/LogArchive.h"
#include "shell/LogMirror.h"
#include "shell/Platform.h"
#include "shell/ReportConfig.h"
#include "shell/ReportLogCheck.h"
#include "shell/ReportScrub.h"
#include "shell/ReportText.h"
#include "shell/Settings.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include <winrt/Windows.Security.ExchangeActiveSyncProvisioning.h>

#include <algorithm>
#include <condition_variable>
#include <set>

namespace megler::app::report {

using namespace megler::app::reports;
using reportText::t;

namespace {

constexpr const char* enabledSetting = "megler.reports";

std::wstring reportsFolder() { return platform::localStateDirectory() + L"\\reports"; }
std::wstring queueFolder() { return reportsFolder() + L"\\queue"; }
std::wstring draftsFolder() { return reportsFolder() + L"\\drafts"; }

std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\n' || s.back() == '\t')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) i++;
    return s.substr(i);
}

/// The lines of a text, trimmed, the empty ones left out.
std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = trimmed(text.substr(at, end - at));
        if (!line.empty()) out.push_back(line);
        at = end + 1;
    }
    return out;
}

/// The graphics adapter Windows draws with: the first DXGI lists.
std::string gpuName() {
    winrt::com_ptr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), factory.put_void()))) return std::string();
    winrt::com_ptr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 desc{};
    if (FAILED(factory->EnumAdapters1(0, adapter.put())) || FAILED(adapter->GetDesc1(&desc))) return std::string();
    return narrow(desc.Description);
}

const char* nativeArch() {
    SYSTEM_INFO info{};
    GetNativeSystemInfo(&info);
    switch (info.wProcessorArchitecture) {
    case PROCESSOR_ARCHITECTURE_ARM: return "ARM";
    case 12: return "ARM64"; // PROCESSOR_ARCHITECTURE_ARM64, which SDK 15063's headers lack
    case PROCESSOR_ARCHITECTURE_AMD64: return "x64";
    case PROCESSOR_ARCHITECTURE_INTEL: return "x86";
    default: return "other";
    }
}

Facts gatherFacts() {
    Facts f;
    f.meglerVersion = platform::packageVersion();
    f.meglerArch = platform::architecture();
    const size_t dot = f.meglerVersion.rfind('.');
    f.meglerBuild = dot == std::string::npos ? f.meglerVersion : f.meglerVersion.substr(dot + 1);
    f.family = platform::deviceFamily();
    f.osVersion = platform::osVersion();
    f.osArch = nativeArch();
    // (As the log's "phone:" line names the device, platform::deviceSummary: the worker compares the two.)
    try {
        winrt::Windows::Security::ExchangeActiveSyncProvisioning::EasClientDeviceInformation eas;
        f.manufacturer = narrow(std::wstring(eas.SystemManufacturer()));
        f.model = narrow(std::wstring(eas.SystemProductName()));
    } catch (...) {
    }
    if (f.model.empty()) f.model = "(no model said)";
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) f.ramBytes = memory.ullTotalPhys;
    f.gpu = gpuName();
    return f;
}

std::string graphicsOf(const std::string& package) { return appPackage::glesFor(package) == "mesa" ? "Mesa" : "ANGLE"; }

/// One app's logs: its own package's LocalState where this is that package, else their copies in the shared folder
/// (shell/LogMirror.h).
std::vector<LogInput> appLogs(const Subject& s, std::vector<std::string>& flags) {
    std::vector<LogInput> logs;
    std::wstring dir;
    std::string flagText;
    if (appPackage::isSingleApp() && appPackage::single().package == s.package) {
        shellLog::flush();
        dir = platform::localStateDirectory();
        flagText = logMirror::flagsText();
        logs.push_back({"package.txt", {}, logMirror::packageText(), true});
    } else {
        char identity[64] = {};
        const std::wstring root = logMirror::root();
        if (root.empty() || !megler_appx_app_identity(s.package.c_str(), identity, sizeof(identity))) return logs;
        dir = root + L"\\" + widen(identity);
        files::read(dir + L"\\flags.txt", flagText);
        if (files::exists(dir + L"\\package.txt")) logs.push_back({"package.txt", dir + L"\\package.txt", {}, true});
    }
    flags = lines(flagText);
    if (!files::exists(dir + L"\\megler.log")) return {};
    // The newest first: what has to give way to fit a report is the oldest.
    for (const wchar_t* name : {L"megler-boot.txt", L"megler.log", L"megler.prev.log", L"megler.prev2.log"})
        if (files::exists(dir + L"\\" + name)) logs.push_back({narrow(name), dir + L"\\" + name, {}, std::wstring(name) == L"megler-boot.txt"});
    return logs;
}

/// Every log Save All Logs gathers.
std::vector<LogInput> allLogs(std::vector<std::string>& packages, std::vector<std::string>& flags) {
    std::vector<LogInput> logs;
    flags = lines(logMirror::flagsText());
    for (const logArchive::Item& item : logArchive::items()) {
        // (Not the dumps of a hung GPU's command buffers, which are no text: mesa-env-FDKMT_DUMP_HANG's .bin.)
        if (item.name.size() > 4 && _stricmp(item.name.c_str() + item.name.size() - 4, ".bin") == 0) continue;
        // (Not "small": the Windows headers define that away.)
        const bool whole = item.path.empty() || item.name.find("settings.ini") != std::string::npos;
        // (Named as the worker takes a file of the ZIP: a folder at the most, .log or .txt.)
        logs.push_back({zipName(item.name, true), item.path, item.text, whole});
        // "<identity>/package.txt": "the app: <package>, <name>".
        if (item.name.size() > 12 && item.name.compare(item.name.size() - 12, 12, "/package.txt") == 0) {
            std::string text = item.text;
            if (text.empty() && !item.path.empty()) files::read(item.path, text);
            const size_t at = text.find("the app: ");
            if (at != std::string::npos) {
                const size_t end = text.find_first_of(",\r\n", at + 9);
                const std::string package = trimmed(text.substr(at + 9, end == std::string::npos ? std::string::npos : end - at - 9));
                if (!package.empty() && std::find(packages.begin(), packages.end(), package) == packages.end()) packages.push_back(package);
            }
        }
    }
    std::sort(packages.begin(), packages.end());
    packages.erase(std::remove_if(packages.begin(), packages.end(), [](const std::string& p) { return !packageName(p); }), packages.end());
    if (packages.size() > v1::maxAllPackages) packages.resize(v1::maxAllPackages);
    return logs;
}

/// The scrubbed logs looked at as the inbox's worker will (shell/ReportLogCheck.h), which answers nothing: one of Megler's
/// that it would refuse the report for is left out, a run before this one's as a rule, and report.json says of Megler and
/// Windows what the main log's own header does -- an app's log may be of an older Megler than this one. Empty, or why there
/// is no report, for the user.
std::string checkLogs(Draft& d) {
    const bool app = d.subject.kind == Kind::app;
    const auto notWhole = [&](const std::string& name, const std::string& why) {
        shellLog::write("reports: " + name + " would not be taken: " + why);
        return t("log.notWhole");
    };
    for (size_t i = 0; i < d.files.size();) {
        std::string text;
        const ScrubbedFile& f = d.files[i];
        const std::string problem = !isMeglerLog(f.name) ? std::string() : !files::read(f.path, text) ? "it could not be read back" : meglerLogProblem(text);
        if (problem.empty()) {
            i++;
            continue;
        }
        if (app && f.name == "megler.log") return notWhole(f.name, problem);
        shellLog::write("reports: " + f.name + " left out: " + problem);
        files::remove(f.path);
        d.files.erase(d.files.begin() + ptrdiff_t(i));
    }
    // The main log, as the worker picks it: the app's, or Megler's own, or else the first package's by its name.
    const ScrubbedFile* main = nullptr;
    for (const ScrubbedFile& f : d.files) {
        const bool named = f.name == "megler.log" || (f.name.size() > 11 && f.name.compare(f.name.size() - 11, 11, "/megler.log") == 0);
        if (!named) continue;
        if (f.name == (app ? "megler.log" : "Megler/megler.log")) {
            main = &f;
            break;
        }
        if (!main || f.name < main->name) main = &f;
    }
    if (!main) return app ? t("log.noApp", {{"app", d.subject.label}}) : t("log.noAll");
    std::string text;
    if (!files::read(main->path, text)) return notWhole(main->name, "it could not be read back");
    const LogHeader header = logHeader(text);
    d.facts.meglerVersion = header.version;
    d.facts.meglerArch = header.arch;
    const size_t dot = header.version.rfind('.');
    d.facts.meglerBuild = dot == std::string::npos ? header.version : header.version.substr(dot + 1);
    d.facts.family = header.family;
    d.facts.osVersion = header.osVersion;
    if (!logHasDevice(text, d.facts.manufacturer, d.facts.model, int64_t(d.facts.ramBytes >> 20)))
        return notWhole(main->name, "it does not name this device");
    if (app && !logOpensApp(text, d.subject.package)) return t("log.noApp", {{"app", d.subject.label}});
    return std::string();
}

Endpoint endpoint() {
    Endpoint e;
    e.api = widen(reportConfig::api());
    e.repo = reportConfig::repo();
    e.bot = reportConfig::bot();
    e.token = reportConfig::token();
    e.userAgent = "Megler/" + platform::packageVersion() + " (" + platform::deviceFamily() + "; reports)";
    return e;
}

// MARK: Made afresh
//
// A report kept in the queue keeps what it is made of (its payload: the draft's folder, its scrubbed logs as they were
// shown and meta.json), so that it can go again under a new report_id when the inbox will not take its first
// (shell/ReportQueue.h): the same logs and words, a new ZIP, a new summary, signed again.

Json metaOf(const Draft& d, const std::string& status, const std::string& comment) {
    Json m = Json::object();
    m["kind"] = d.subject.kind == Kind::app ? "app" : "all";
    m["package"] = d.subject.package;
    m["label"] = d.subject.label;
    m["version_name"] = d.subject.versionName;
    m["version_code"] = (long long)d.subject.versionCode;
    m["graphics"] = d.graphics;
    m["status"] = status;
    m["comment"] = comment;
    Json flags = Json::array(), packages = Json::array(), files = Json::array();
    for (const std::string& f : d.flags) flags.push(f);
    for (const std::string& p : d.packages) packages.push(p);
    for (const ScrubbedFile& f : d.files) {
        Json one = Json::object();
        one["name"] = f.name;
        one["file"] = narrow(f.path.substr(f.path.find_last_of(L'\\') + 1));
        one["keep"] = f.keep;
        one["removed"] = f.removed;
        files.push(one);
    }
    m["flags"] = flags;
    m["packages"] = packages;
    m["files"] = files;
    const Facts& f = d.facts;
    Json facts = Json::object();
    facts["megler_version"] = f.meglerVersion;
    facts["megler_arch"] = f.meglerArch;
    facts["megler_build"] = f.meglerBuild;
    facts["family"] = f.family;
    facts["os_version"] = f.osVersion;
    facts["os_arch"] = f.osArch;
    facts["manufacturer"] = f.manufacturer;
    facts["model"] = f.model;
    facts["ram_bytes"] = (long long)f.ramBytes;
    facts["gpu"] = f.gpu;
    m["facts"] = facts;
    return m;
}

/// report.json signed by the device key (Windows Hello may show its dialog), sealed with the logs, and the public header
/// made from the blob: what goes to GitHub.
bool sealReport(Json report, const DeviceKey& key, const std::vector<ScrubbedFile>& logs, const std::wstring& zipPath, Outgoing& out,
                std::string& error) {
    if (key.sign) {
        std::string signature;
        if (!key.sign(signedBytes(report), signature, error)) return false;
        report["sig"] = crypto::base64(signature);
    }
    Sealed sealed;
    const std::string id = report.get("report_id").asString();
    if (!seal(logs, report.dump(), id, reportConfig::publicKey(), zipPath, sealed, error)) return false;
    out = outgoing(makeHeader(report, sealed.ctSha256, sealed.parts.size()), sealed);
    return true;
}

/// The report in `entryDir` sealed and summed up afresh under a new report_id, signed by the device key -- where that is
/// Windows Hello's, only with `user` (it may show its dialog), else `needsUser`.
bool resealEntry(const std::wstring& entryDir, Outgoing& fresh, bool& needsUser, std::string& error, bool user) {
    const std::wstring payload = entryDir + L"\\payload";
    std::string text;
    Json m;
    if (!files::read(payload + L"\\meta.json", text) || !Json::parse(text, m)) return error = "what it was made of is not kept", false;
    std::vector<ScrubbedFile> logs;
    for (const Json& f : m.get("files").items()) {
        ScrubbedFile s;
        s.name = f.get("name").asString();
        s.path = payload + L"\\files\\" + widen(f.get("file").asString());
        s.keep = f.get("keep").asBool();
        s.removed = unsigned(f.get("removed").asInt());
        s.size = files::size(s.path);
        if (files::exists(s.path)) logs.push_back(s);
    }
    const DeviceKey key = deviceKey::current();
    if (key.kind == "hello-attested" && !user) return needsUser = true, error = t("key.helloAgain"), false;
    const std::string id = newReportId();
    if (logs.empty() || id.empty()) return error = "no logs kept", false;
    const Json& f = m.get("facts");
    ReportInput in;
    in.reportId = id;
    in.allLogs = m.get("kind").asString() == "all";
    in.created = utcIso(unixNow());
    in.facts.meglerVersion = f.get("megler_version").asString();
    in.facts.meglerArch = f.get("megler_arch").asString();
    in.facts.meglerBuild = f.get("megler_build").asString();
    in.facts.family = f.get("family").asString();
    in.facts.osVersion = f.get("os_version").asString();
    in.facts.osArch = f.get("os_arch").asString();
    in.facts.manufacturer = f.get("manufacturer").asString();
    in.facts.model = f.get("model").asString();
    in.facts.ramBytes = uint64_t(f.get("ram_bytes").asInt());
    in.facts.gpu = f.get("gpu").asString();
    in.package = m.get("package").asString();
    in.name = m.get("label").asString();
    in.versionName = m.get("version_name").asString();
    in.versionCode = m.get("version_code").asInt();
    for (const Json& p : m.get("packages").items()) in.packages.push_back(p.asString());
    in.graphics = m.get("graphics").asString();
    for (const Json& x : m.get("flags").items()) in.flags.push_back(x.asString());
    in.status = m.get("status").asString();
    in.comment = m.get("comment").asString();
    in.files = filesList(logs);
    in.deviceKey = describe(key);
    return sealReport(makeReport(in), key, logs, payload + L"\\payload.zip", fresh, error);
}

const Reseal resealQuietly = [](const std::wstring& dir, Outgoing& fresh, bool& needsUser, std::string& error) {
    return resealEntry(dir, fresh, needsUser, error, false);
};

/// The folders of the drafts this run holds (Preparation).
std::mutex gDraftsMutex;
std::set<std::wstring> gDrafts;

// MARK: The sender

std::mutex gSender;
std::condition_variable gWake;
bool gStarted = false, gWoken = false;
std::atomic<bool> gSending{false};
std::atomic<unsigned> gGeneration{1};

void senderLoop() {
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (...) {
    }
    // (Out of the way of the start's own work.)
    {
        std::unique_lock<std::mutex> lock(gSender);
        gWake.wait_for(lock, std::chrono::seconds(20), [] { return gWoken; });
        gWoken = false;
    }
    for (;;) {
        Queue queue(queueFolder());
        int64_t wait = 15 * 60;
        if (enabled() && configured() && !queue.entries().empty()) {
            gSending = true;
            gGeneration++;
            try {
                queue.run(endpoint(), unixNow(), resealQuietly);
            } catch (...) {
                shellLog::write("reports: the sender failed");
            }
            gSending = false;
            gGeneration++;
            const int64_t due = queue.nextDue();
            if (due) wait = std::max<int64_t>(5, std::min<int64_t>(wait, due - unixNow()));
        }
        std::unique_lock<std::mutex> lock(gSender);
        gWake.wait_for(lock, std::chrono::seconds(wait), [] { return gWoken; });
        gWoken = false;
    }
}

} // namespace

bool enabled() { return settings::megler(enabledSetting).value_or("") != "off"; }

bool deviceCounts() {
    static const bool counts = platform::isMobile() || files::exists(platform::localStateDirectory() + L"\\flags\\reports-anywhere");
    return counts;
}

void setEnabled(bool on) {
    settings::setMegler(enabledSetting, on ? "" : "off");
    shellLog::write(std::string("reports: turned ") + (on ? "on" : "off"));
    if (on) sendNow();
    gGeneration++;
}

bool configured() { return !reportConfig::token().empty() && reportConfig::publicKey().bits() >= 2048; }

bool testKey() { return reportConfig::keyName() != "project"; }

unsigned Draft::removed() const {
    unsigned n = 0;
    for (const ScrubbedFile& f : files) n += f.removed;
    return n;
}

std::string Preparation::step() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return step_;
}

std::string Preparation::error() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return error_;
}

Preparation::~Preparation() {
    if (draft_.folder.empty()) return;
    if (!sent_) files::removeTree(draft_.folder);
    std::lock_guard<std::mutex> lock(gDraftsMutex);
    gDrafts.erase(draft_.folder);
}

std::shared_ptr<Preparation> prepare(Subject subject) {
    auto p = std::make_shared<Preparation>();
    p->draft_.subject = subject;
    p->step_ = t("log.preparing");
    // (4 MB of stack: std::regex, which scrubs the logs, calls itself over a line.)
    const bool started = platform::startThread([p] {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (...) {
        }
        Draft& d = p->draft_;
        std::string error;
        try {
            // Drafts an earlier run left behind (Megler ended with a form open) go first: not those of this run's other forms.
            {
                std::lock_guard<std::mutex> lock(gDraftsMutex);
                for (const std::wstring& old : files::listFolders(draftsFolder(), L"*"))
                    if (!gDrafts.count(draftsFolder() + L"\\" + old)) files::removeTree(draftsFolder() + L"\\" + old);
                d.reportId = newReportId();
                d.folder = draftsFolder() + L"\\" + widen(d.reportId);
                gDrafts.insert(d.folder);
            }
            d.facts = gatherFacts();
            d.key = deviceKey::current();
            std::vector<LogInput> logs;
            if (d.subject.kind == Kind::app) {
                d.graphics = graphicsOf(d.subject.package);
                logs = appLogs(d.subject, d.flags);
            } else {
                d.graphics = graphicsOf(std::string());
                logs = allLogs(d.packages, d.flags);
            }
            if (logs.empty() || d.reportId.empty()) {
                error = d.subject.kind == Kind::app ? t("log.noApp", {{"app", d.subject.label}}) : t("log.noAll");
            } else if (d.subject.kind == Kind::app ? !packageName(d.subject.package) : d.packages.empty()) {
                // (An "all" report names the apps whose logs it has: one at least, or the worker refuses it.)
                error = d.subject.kind == Kind::app ? t("log.noApp", {{"app", d.subject.label}}) : t("log.noApps");
            } else if (!scrubLogs(logs, d.folder + L"\\files", d.files, error, [p](uint64_t done, uint64_t total) {
                           std::lock_guard<std::mutex> lock(p->mutex_);
                           p->step_ = t("log.preparing") + format(" %u%%", unsigned(total ? done * 100 / total : 0));
                       })) {
                error = t("log.failed", {{"why", error}});
            } else {
                const crypto::RsaPublic key = reportConfig::publicKey();
                std::string why;
                if (!key.bits()) {
                    error = t("send.notSetUp");
                } else if (!(error = checkLogs(d)).empty()) {
                    // (Said already.)
                } else if (!fit(d.files, key, d.folder + L"\\payload.zip", d.subject.kind == Kind::app, d.fitted, why)) {
                    // (All logs that do not fit are refused, with what to do instead; one app's are cut to fit.)
                    error = d.fitted.tooBig ? t("log.tooBig", {{"size", formattedByteCount(d.fitted.blobBytes)},
                                                               {"limit", formattedByteCount(maxBlobBytes())}})
                                            : t("log.failed", {{"why", why}});
                } else if (d.fitted.trimmed) {
                    // (What was cut to fit looked at again: its times may go back over the cut.)
                    error = checkLogs(d);
                }
            }
        } catch (const winrt::hresult_error& e) {
            error = t("log.failed", {{"why", narrow(e.message())}});
        } catch (const std::exception& e) {
            error = t("log.failed", {{"why", e.what()}});
        }
        shellLog::write("reports: " + (d.subject.kind == Kind::app ? d.subject.package : std::string("all logs")) + " made ready: " +
                        (error.empty() ? format("%u files, %u pieces of personal data taken out, %u parts", unsigned(d.files.size()), d.removed(),
                                                unsigned(d.fitted.parts))
                                       : error));
        {
            std::lock_guard<std::mutex> lock(p->mutex_);
            p->error_ = error;
            p->step_.clear();
        }
        p->done_ = true;
    }, 4u << 20);
    if (!started) {
        p->error_ = t("log.failed", {{"why", "no thread could be started"}});
        p->step_.clear();
        p->done_ = true;
    }
    return p;
}

/// (Reads and hashes every log: off the UI thread.)
Json reportOf(const Draft& d, const std::string& status, const std::string& comment) {
    ReportInput in;
    in.reportId = d.reportId;
    in.allLogs = d.subject.kind == Kind::all;
    in.created = utcIso(unixNow());
    in.facts = d.facts;
    in.package = d.subject.package;
    in.name = d.subject.label;
    in.versionName = d.subject.versionName;
    in.versionCode = d.subject.versionCode;
    in.packages = d.packages;
    in.graphics = d.graphics;
    in.flags = d.flags;
    in.status = status;
    // The comment scrubbed as the logs are (a whole text: its lines, and what one gives away taken out of the others).
    unsigned removed = 0;
    in.comment = scrub::text(cleanText(comment, v1::commentMaxChars, true), removed);
    in.files = filesList(d.files);
    in.deviceKey = describe(d.key);
    return makeReport(in);
}

Json headerPreview(const Draft& d, const Json& report) {
    // (The blob's SHA-256 and its parts are known once it is made, at Send.)
    Json h = makeHeader(report, std::string(64, '-'), d.fitted.parts);
    return h;
}

bool send(const std::shared_ptr<Preparation>& p, const std::string& status, const std::string& comment, std::string& error) {
    if (!enabled()) return error = t("send.off"), false;
    if (!configured()) return error = t("send.notSetUp"), false;
    if (!p || !p->done() || !p->error().empty()) return error = t("log.footer"), false;
    if (p->sent_) return error = "already sent", false;
    const Draft& d = p->draft();
    const Json report = reportOf(d, status, comment);
    Outgoing out;
    if (!sealReport(report, d.key, d.files, d.folder + L"\\payload.zip", out, error)) {
        shellLog::write("reports: not sealed: " + error);
        return error = d.key.sign ? t("key.helloFailed", {{"why", error}}) : t("log.failed", {{"why", error}}), false;
    }
    // What it is made of goes into the queue with it (its payload), to go again under a new report_id if it must.
    files::write(d.folder + L"\\meta.json", metaOf(d, status, report.get("comment").asString()).pretty() + "\n");
    Queue queue(queueFolder());
    const std::string label = d.subject.kind == Kind::app ? d.subject.label : t("all.label");
    if (!queue.add(out, label, unixNow(), error, d.folder)) return false;
    p->sent_ = true;
    gGeneration++;
    sendNow();
    return true;
}

bool needsUser() {
    for (const Entry& e : Queue(queueFolder()).entries())
        if (e.state == EntryState::needsUser) return true;
    return false;
}

void sendAgain(std::string& said) {
    Queue queue(queueFolder());
    unsigned done = 0;
    for (const Entry& e : queue.entries()) {
        if (e.state != EntryState::needsUser) continue;
        std::string error;
        const Reseal withUser = [](const std::wstring& dir, Outgoing& fresh, bool& needsUser, std::string& why) {
            return resealEntry(dir, fresh, needsUser, why, true);
        };
        if (queue.resealNow(e.id, withUser, error)) done++;
        else said = error;
    }
    gGeneration++;
    if (done) sendNow();
}

void retryAll() {
    Queue queue(queueFolder());
    for (const Entry& e : queue.entries())
        if (e.state == EntryState::failed || e.state == EntryState::waiting) queue.retry(e.id);
    gGeneration++;
    sendNow();
}

void startSender() {
    // Whatever waits is tried at start; nothing is queued but by the form, so there is no thread until something has been.
    if (!files::exists(queueFolder())) return;
    std::lock_guard<std::mutex> lock(gSender);
    if (gStarted) return;
    // (1 MB: a report made afresh is sealed on it.)
    gStarted = platform::startThread(senderLoop, 1u << 20);
}

void sendNow() {
    {
        std::lock_guard<std::mutex> lock(gSender);
        gWoken = true;
    }
    gWake.notify_all();
    startSender();
}

bool waiting() { return !Queue(queueFolder()).entries().empty(); }

std::string queueText() {
    const Queue queue(queueFolder());
    const std::vector<Entry> entries = queue.entries();
    int64_t last = 0;
    const unsigned sent = queue.sentCount(&last);
    std::string text;
    unsigned waitingCount = 0, failed = 0, user = 0;
    std::string failedWhy, nextWhy;
    int64_t next = 0;
    for (const Entry& e : entries) {
        if (e.state == EntryState::failed) {
            failed++;
            failedWhy = e.error;
        } else if (e.state == EntryState::needsUser) {
            user++;
        } else {
            waitingCount++;
            if (!next || e.nextTry < next) next = e.nextTry, nextWhy = e.error;
        }
    }
    if (waitingCount) {
        const std::string when = gSending ? t("queue.sending")
                                 : !enabled() ? t("send.off")
                                 : nextWhy.empty() || next <= unixNow() ? std::string()
                                                                         : t("queue.next", {{"time", utcText(next)}, {"why", nextWhy}});
        text += t("queue.waiting", {{"n", std::to_string(waitingCount)}, {"when", when}});
    }
    if (user) text += (text.empty() ? "" : " ") + t("queue.needsUser", {{"n", std::to_string(user)}});
    if (failed) text += (text.empty() ? "" : " ") + t("queue.failed", {{"n", std::to_string(failed)}, {"why", failedWhy}});
    if (sent) text += (text.empty() ? "" : " ") + t("queue.sent", {{"n", std::to_string(sent)}, {"time", utcText(last)}});
    return trimmed(text);
}

void deleteWaiting() {
    Queue queue(queueFolder());
    for (const Entry& e : queue.entries()) queue.remove(e.reportId);
    gGeneration++;
}

unsigned queueGeneration() { return gGeneration; }

} // namespace megler::app::report
