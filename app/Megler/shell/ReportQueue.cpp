#include "pch.h"

#include "shell/ReportQueue.h"

#include "shell/Files.h"
#include "shell/ReportJson.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <set>

namespace megler::app::reports {

using namespace winrt;
using namespace winrt::Windows::Web::Http;
using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;
using winrt::Windows::Foundation::AsyncStatus;
using winrt::Windows::Foundation::Uri;

namespace {

/// The queue's files are changed under this, by the UI thread and the sender alike; never held over a request.
std::mutex gFiles;
/// One run at a time.
std::recursive_mutex gRun;

bool validId(const std::string& id) {
    if (id.size() != 32) return false;
    for (char c : id)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

const char* stateName(EntryState s) {
    switch (s) {
    case EntryState::sent: return "sent";
    case EntryState::failed: return "failed";
    case EntryState::needsUser: return "needs-user";
    default: return "waiting";
    }
}
EntryState stateOf(const std::string& s) {
    return s == "sent" ? EntryState::sent : s == "failed" ? EntryState::failed : s == "needs-user" ? EntryState::needsUser : EntryState::waiting;
}

/// What state.json keeps, beside Entry.
struct State {
    Entry entry;
    std::set<size_t> posted;           // the parts GitHub has, from 0
    bool unsureIssue = false;          // the issue's request may have made one: the report_id is used up unless it is found
    bool unsurePart = false;           // a part's may have made a comment
    std::vector<std::string> usedIds;  // the report_ids it went under before
};

bool writeAtomically(const std::wstring& path, const std::string& text) {
    const std::wstring part = path + L".part";
    return files::write(part, text) && files::move(part, path);
}

bool readState(const std::wstring& dir, State& s) {
    std::string text;
    Json j;
    if (!files::read(dir + L"\\state.json", text) || !Json::parse(text, j) || !j.isObject()) return false;
    s.entry.id = j.get("id").asString();
    s.entry.reportId = j.get("report_id").asString();
    s.entry.state = stateOf(j.get("state").asString());
    s.entry.label = j.get("label").asString();
    s.entry.issue = j.get("issue").asInt();
    s.entry.issueAt = j.get("issue_at").asInt();
    s.entry.parts = size_t(j.get("parts").asInt());
    s.entry.attempts = unsigned(j.get("attempts").asInt());
    s.entry.nextTry = j.get("next_try").asInt();
    s.entry.error = j.get("error").asString();
    s.entry.queuedAt = j.get("queued_at").asInt();
    for (const Json& p : j.get("posted").items()) s.posted.insert(size_t(p.asInt()));
    for (const Json& p : j.get("used_ids").items()) s.usedIds.push_back(p.asString());
    s.unsureIssue = j.get("unsure_issue").asBool();
    s.unsurePart = j.get("unsure_part").asBool();
    s.entry.partsSent = s.posted.size();
    s.entry.resealed = unsigned(s.usedIds.size());
    return validId(s.entry.id) && validId(s.entry.reportId);
}

bool writeState(const std::wstring& dir, const State& s) {
    Json j = Json::object();
    j["id"] = s.entry.id;
    j["report_id"] = s.entry.reportId;
    j["state"] = stateName(s.entry.state);
    j["label"] = s.entry.label;
    j["issue"] = (long long)s.entry.issue;
    j["issue_at"] = (long long)s.entry.issueAt;
    j["parts"] = (long long)s.entry.parts;
    j["attempts"] = s.entry.attempts;
    j["next_try"] = (long long)s.entry.nextTry;
    j["error"] = s.entry.error;
    j["queued_at"] = (long long)s.entry.queuedAt;
    Json posted = Json::array();
    for (size_t p : s.posted) posted.push((long long)p);
    j["posted"] = posted;
    Json used = Json::array();
    for (const std::string& id : s.usedIds) used.push(id);
    j["used_ids"] = used;
    j["unsure_issue"] = s.unsureIssue;
    j["unsure_part"] = s.unsurePart;
    return writeAtomically(dir + L"\\state.json", j.pretty() + "\n");
}

std::string outgoingText(const Outgoing& report) {
    Json j = Json::object();
    j["report_id"] = report.reportId;
    j["title"] = report.title;
    j["body"] = report.body;
    Json comments = Json::array();
    for (const std::string& c : report.comments) comments.push(c);
    j["comments"] = comments;
    return j.dump();
}

bool readOutgoing(const std::wstring& dir, Outgoing& out) {
    std::string text;
    Json j;
    if (!files::read(dir + L"\\report.json", text) || !Json::parse(text, j)) return false;
    out.reportId = j.get("report_id").asString();
    out.title = j.get("title").asString();
    out.body = j.get("body").asString();
    out.comments.clear();
    for (const Json& c : j.get("comments").items()) out.comments.push_back(c.asString());
    return validId(out.reportId) && !out.title.empty();
}

std::set<std::string> acceptedIds(const std::wstring& folder) {
    std::set<std::string> ids;
    std::string text;
    if (!files::read(folder + L"\\accepted.txt", text)) return ids;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (validId(line)) ids.insert(line);
        at = end + 1;
    }
    return ids;
}

/// "2026-12-01T14:02:33Z" in seconds since 1970; 0 for anything else.
int64_t fromIso(const std::string& s) {
    std::tm t = {};
    if (sscanf(s.c_str(), "%d-%d-%dT%d:%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec) != 6) return 0;
    t.tm_year -= 1900;
    t.tm_mon -= 1;
    return int64_t(_mkgmtime(&t));
}

// MARK: GitHub

struct Response {
    bool reached = false;   // GitHub answered at all
    bool unsure = false;    // ... or the request may have gone without its answer coming back
    int status = 0;
    std::string body;
    std::string error;      // why there is no answer, or what GitHub said
    int64_t waitUntil = 0;  // a rate limit's end (seconds since 1970), 0 none
    bool limited = false;   // a rate limit, primary or secondary
};

std::string header(HttpResponseMessage const& r, const wchar_t* name) {
    try {
        auto headers = r.Headers();
        if (headers.HasKey(name)) return narrow(std::wstring(headers.Lookup(name)));
    } catch (hresult_error const&) {
    }
    return std::string();
}

/// What GitHub said in its JSON's "message", on one line.
std::string githubMessage(const std::string& body) {
    JsonObject o{nullptr};
    if (JsonObject::TryParse(widen(body), o) && o && o.HasKey(L"message")) return narrow(std::wstring(o.GetNamedString(L"message", L"")));
    std::string line = body.substr(0, 200);
    for (char& c : line)
        if (c == '\r' || c == '\n') c = ' ';
    return line;
}

Response call(const Endpoint& e, HttpMethod const& method, const std::string& path, const std::string* json, int64_t now) {
    Response out;
    try {
        using namespace winrt::Windows::Web::Http::Filters;
        HttpBaseProtocolFilter filter;
        filter.AllowUI(false);
        filter.AllowAutoRedirect(false);
        filter.CacheControl().ReadBehavior(HttpCacheReadBehavior::MostRecent);
        filter.CacheControl().WriteBehavior(HttpCacheWriteBehavior::NoCache);
        filter.CookieUsageBehavior(HttpCookieUsageBehavior::NoCookies);
        HttpClient client(filter);
        HttpRequestMessage request(method, Uri(e.api + widen(path)));
        request.Headers().UserAgent().TryParseAdd(widen(e.userAgent));
        request.Headers().Accept().TryParseAdd(L"application/vnd.github+json");
        request.Headers().TryAppendWithoutValidation(L"X-GitHub-Api-Version", L"2022-11-28");
        // A connection of its own for every request, closed after it: WinINet, under HttpClient, sends a request again by
        // itself when a connection it kept open fails before the answer -- a POST too, which made the issue twice when an
        // answer was lost (the tests' drop-after). On a fresh connection it says the failure instead, and the queue looks
        // for what was made before it sends anything again.
        request.Headers().Connection().TryParseAdd(L"close");
        if (!e.token.empty())
            request.Headers().Authorization(winrt::Windows::Web::Http::Headers::HttpCredentialsHeaderValue(L"Bearer", widen(e.token)));
        if (json)
            request.Content(HttpStringContent(widen(*json), winrt::Windows::Storage::Streams::UnicodeEncoding::Utf8, L"application/json"));
        auto op = client.SendRequestAsync(request);
        const AsyncStatus done = op.wait_for(std::chrono::seconds(e.timeoutSeconds));
        if (done != AsyncStatus::Completed) {
            if (done == AsyncStatus::Started) op.Cancel();
            out.unsure = true;
            out.error = done == AsyncStatus::Started ? format("no answer within %u s", e.timeoutSeconds)
                                                     : format("0x%08X", unsigned(op.ErrorCode().value));
            // (The reason, where Windows has one: GetResults throws it.)
            if (done == AsyncStatus::Error) {
                try {
                    op.GetResults();
                } catch (hresult_error const& x) {
                    out.error = format("0x%08X ", unsigned(x.code())) + narrow(x.message());
                    while (!out.error.empty() && (out.error.back() == '\n' || out.error.back() == '\r' || out.error.back() == ' '))
                        out.error.pop_back();
                    // Never connected, or no such host: nothing went.
                    const unsigned code = unsigned(x.code());
                    if (code == 0x80072EFD || code == 0x80072EE7 || code == 0x80072EE5) out.unsure = false;
                }
            }
            return out;
        }
        HttpResponseMessage response = op.GetResults();
        out.reached = true;
        out.status = int(response.StatusCode());
        try {
            out.body = narrow(std::wstring(response.Content().ReadAsStringAsync().get()));
        } catch (hresult_error const&) {
        }
        if (out.status >= 200 && out.status < 300) return out;
        out.error = format("GitHub answered %d: ", out.status) + githubMessage(out.body);
        // Rate limits: 429, or 403 with nothing left of the hour's (X-RateLimit-Remaining: 0) or a secondary limit's word.
        const std::string remaining = header(response, L"X-RateLimit-Remaining"), reset = header(response, L"X-RateLimit-Reset"),
                          retryAfter = header(response, L"Retry-After");
        std::string lowered = out.body;
        for (char& c : lowered) c = char(tolower((unsigned char)c));
        if (out.status == 429 || (out.status == 403 && (remaining == "0" || lowered.find("rate limit") != std::string::npos))) {
            out.limited = true;
            if (!retryAfter.empty()) out.waitUntil = now + std::max<int64_t>(1, _atoi64(retryAfter.c_str()));
            else if (!reset.empty()) out.waitUntil = std::max<int64_t>(now + 1, _atoi64(reset.c_str()));
            else out.waitUntil = now + 60;
        }
        // (A server's error may have made the issue all the same.)
        if (out.status >= 500) out.unsure = true;
    } catch (hresult_error const& x) {
        out.unsure = true;
        out.error = format("0x%08X ", unsigned(x.code())) + narrow(x.message());
    }
    return out;
}

std::string issuesPath(const Endpoint& e) { return "/repos/" + e.repo + "/issues"; }

/// The issue of that title among the bot's, any state: its number and when it was made; 0 none, -1 the list not had.
int64_t findIssue(const Endpoint& e, const std::string& title, int64_t now, int64_t& at, std::string& error) {
    const Response r = call(e, HttpMethod::Get(), issuesPath(e) + "?state=all&creator=" + e.bot + "&per_page=100&sort=created&direction=desc",
                            nullptr, now);
    if (!r.reached || r.status != 200) {
        error = r.error;
        return -1;
    }
    JsonArray list{nullptr};
    if (!JsonArray::TryParse(widen(r.body), list) || !list) {
        error = "GitHub's list of issues could not be read";
        return -1;
    }
    for (auto const& v : list) {
        if (v.ValueType() != JsonValueType::Object) continue;
        const JsonObject o = v.GetObject();
        if (narrow(std::wstring(o.GetNamedString(L"title", L""))) != title) continue;
        at = fromIso(narrow(std::wstring(o.GetNamedString(L"created_at", L""))));
        return int64_t(o.GetNamedNumber(L"number", 0));
    }
    return 0;
}

/// The bodies of the issue's comments; false with `status` where they were not had (404: the issue is gone).
bool listComments(const Endpoint& e, int64_t issue, int64_t now, std::vector<std::string>& bodies, int& status, std::string& error) {
    bodies.clear();
    for (int page = 1; page <= 5; page++) {
        const Response r = call(e, HttpMethod::Get(), issuesPath(e) + format("/%lld/comments?per_page=100&page=%d", (long long)issue, page), nullptr, now);
        status = r.status;
        if (!r.reached || r.status != 200) {
            error = r.error;
            return false;
        }
        JsonArray list{nullptr};
        if (!JsonArray::TryParse(widen(r.body), list) || !list) {
            error = "GitHub's list of comments could not be read";
            return false;
        }
        for (auto const& v : list)
            if (v.ValueType() == JsonValueType::Object) bodies.push_back(narrow(std::wstring(v.GetObject().GetNamedString(L"body", L""))));
        if (list.Size() < 100) break;
    }
    return true;
}

/// How long a report waits after `attempts` tries that ended without an answer: 1, 2, 4 ... minutes, six hours at the most.
int64_t backoff(unsigned attempts) {
    const unsigned shift = std::min(attempts ? attempts - 1 : 0, 9u);
    return std::min<int64_t>(int64_t(60) << shift, 6 * 3600);
}

bool retryable(const Response& r) { return !r.reached || r.limited || r.status >= 500 || r.status == 408; }

void sleepMs(unsigned ms) {
    if (ms) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

enum class Outcome { sent, waitNetwork, failed, needsUser };

/// The report made afresh under a new report_id: its old one kept among the used, its state begun again.
Outcome renew(const std::wstring& dir, Outgoing& out, State& s, const Reseal& reseal, const std::string& why, int64_t now) {
    s.unsureIssue = s.unsurePart = false;
    if (!reseal) {
        s.entry.state = EntryState::failed;
        s.entry.error = why;
        std::lock_guard<std::mutex> lock(gFiles);
        writeState(dir, s);
        return Outcome::failed;
    }
    Outgoing fresh;
    bool needsUser = false;
    std::string error;
    if (!reseal(dir, fresh, needsUser, error) || !validId(fresh.reportId) || fresh.reportId == out.reportId) {
        s.entry.state = needsUser ? EntryState::needsUser : EntryState::failed;
        s.entry.error = why + (error.empty() ? std::string() : ": " + error);
        std::lock_guard<std::mutex> lock(gFiles);
        writeState(dir, s);
        shellLog::write("reports: " + s.entry.reportId + (needsUser ? " waits for the user to send it again: " : " could not be made afresh: ") + s.entry.error);
        return needsUser ? Outcome::needsUser : Outcome::failed;
    }
    shellLog::write("reports: " + s.entry.reportId + " made afresh as " + fresh.reportId + ": " + why);
    std::lock_guard<std::mutex> lock(gFiles);
    s.usedIds.push_back(s.entry.reportId);
    s.entry.reportId = fresh.reportId;
    s.entry.resealed = unsigned(s.usedIds.size());
    s.entry.issue = s.entry.issueAt = 0;
    s.entry.parts = fresh.comments.size();
    s.entry.state = EntryState::waiting;
    s.entry.error.clear();
    s.posted.clear();
    s.entry.partsSent = 0;
    out = fresh;
    writeAtomically(dir + L"\\report.json", outgoingText(out));
    writeState(dir, s);
    (void)now;
    return Outcome::sent; // (to go on: what follows sends it)
}

/// One report sent as far as it goes. The state written after every step, under the lock.
Outcome send(const Endpoint& e, const std::wstring& folder, const std::wstring& dir, Outgoing& out, State& s, int64_t now, const Reseal& reseal) {
    const auto save = [&] {
        std::lock_guard<std::mutex> lock(gFiles);
        writeState(dir, s);
    };
    const auto wait = [&](const Response& r, const std::string& what) {
        s.entry.attempts++;
        s.entry.error = what + ": " + r.error;
        s.entry.nextTry = r.limited ? r.waitUntil : now + backoff(s.entry.attempts);
        save();
        shellLog::write("reports: " + s.entry.reportId + " waits until " + utcText(s.entry.nextTry) + " UTC: " + s.entry.error);
        return Outcome::waitNetwork;
    };
    const auto fail = [&](const std::string& why) {
        s.entry.state = EntryState::failed;
        s.entry.attempts++;
        s.entry.error = why;
        save();
        shellLog::write("reports: " + s.entry.reportId + " not sent: " + why);
        return Outcome::failed;
    };

    // An issue made too long ago for its parts to come in time: the worker deletes it, and its report_id is spent.
    if (s.entry.issue && s.entry.issueAt && now - s.entry.issueAt > e.partsWindow) {
        const Outcome o = renew(dir, out, s, reseal, "its parts did not all go within the inbox's 15 minutes", now);
        if (o != Outcome::sent) return o;
    }
    // The issue: looked for first where an earlier request may have made it.
    if (!s.entry.issue && s.unsureIssue) {
        std::string error;
        int64_t at = 0;
        const int64_t found = findIssue(e, out.title, now, at, error);
        if (found < 0) {
            Response r;
            r.error = error;
            return wait(r, "looking for the report's issue");
        }
        if (found > 0 && (!at || now - at <= e.partsWindow)) {
            s.entry.issue = found;
            s.entry.issueAt = at ? at : now;
            s.unsureIssue = false;
            s.unsurePart = true; // whatever was sent before is looked for too
            save();
            shellLog::write(format("reports: %s's issue #%lld was made by an earlier try", s.entry.reportId.c_str(), (long long)found));
        } else {
            // Not there (never made, or made and deleted since), or there too long: its report_id may have been seen.
            const Outcome o = renew(dir, out, s, reseal, found > 0 ? "its issue was made too long ago" : "its issue may have reached the inbox unseen", now);
            if (o != Outcome::sent) return o;
        }
    }
    if (!s.entry.issue) {
        Json body = Json::object();
        body["title"] = out.title;
        body["body"] = out.body;
        const std::string text = body.dump();
        const Response r = call(e, HttpMethod::Post(), issuesPath(e), &text, now);
        if (!r.reached || r.status != 201) {
            if (r.unsure) {
                s.unsureIssue = true;
                save();
            }
            if (retryable(r)) return wait(r, "making the issue");
            return fail("making the issue: " + r.error);
        }
        JsonObject o{nullptr};
        if (!JsonObject::TryParse(widen(r.body), o) || !o || !o.HasKey(L"number")) return fail("GitHub's answer to the issue could not be read");
        s.entry.issue = int64_t(o.GetNamedNumber(L"number", 0));
        s.entry.issueAt = now;
        s.unsureIssue = false;
        save();
        shellLog::write(format("reports: %s is issue #%lld, %u parts to go", s.entry.reportId.c_str(), (long long)s.entry.issue,
                               unsigned(out.comments.size())));
    }
    // The parts GitHub may have from an earlier try, looked for among the issue's comments.
    if (s.unsurePart) {
        std::vector<std::string> bodies;
        int status = 0;
        std::string error;
        if (!listComments(e, s.entry.issue, now, bodies, status, error)) {
            if (status == 404 || status == 410) {
                const Outcome o = renew(dir, out, s, reseal, "the inbox removed its issue before all of it came", now);
                return o == Outcome::sent ? send(e, folder, dir, out, s, now, reseal) : o;
            }
            Response r;
            r.error = error;
            return wait(r, "looking for the parts GitHub has");
        }
        for (size_t i = 0; i < out.comments.size(); i++)
            if (std::find(bodies.begin(), bodies.end(), out.comments[i]) != bodies.end()) s.posted.insert(i);
        s.unsurePart = false;
        s.entry.partsSent = s.posted.size();
        save();
    }
    for (size_t i = 0; i < out.comments.size(); i++) {
        if (s.posted.count(i)) continue;
        Json body = Json::object();
        body["body"] = out.comments[i];
        const std::string text = body.dump();
        Response r;
        // (A second between posts, as GitHub asks of content made; a part that fails tried again within the run, for the
        // inbox gives the parts 15 minutes from the issue.)
        for (size_t attempt = 0;; attempt++) {
            sleepMs(e.pauseMs);
            r = call(e, HttpMethod::Post(), issuesPath(e) + format("/%lld/comments", (long long)s.entry.issue), &text, now);
            if (r.reached && r.status == 201) break;
            if (r.unsure) {
                s.unsurePart = true;
                save();
            }
            if (!retryable(r) || r.limited || attempt >= e.partRetriesMs.size()) break;
            sleepMs(e.partRetriesMs[attempt]);
            if (s.unsurePart) {
                // (Looked for before it is sent again.)
                std::vector<std::string> bodies;
                int status = 0;
                std::string error;
                if (listComments(e, s.entry.issue, now, bodies, status, error)) {
                    s.unsurePart = false;
                    if (std::find(bodies.begin(), bodies.end(), out.comments[i]) != bodies.end()) {
                        r.reached = true;
                        r.status = 201;
                        break;
                    }
                }
            }
        }
        if (!r.reached || r.status != 201) {
            if (r.status == 404 || r.status == 410) {
                const Outcome o = renew(dir, out, s, reseal, "the inbox removed its issue before all of it came", now);
                return o == Outcome::sent ? send(e, folder, dir, out, s, now, reseal) : o;
            }
            if (retryable(r)) return wait(r, format("sending part %u of %u", unsigned(i + 1), unsigned(out.comments.size())));
            return fail(format("sending part %u: ", unsigned(i + 1)) + r.error);
        }
        s.posted.insert(i);
        s.unsurePart = false;
        s.entry.partsSent = s.posted.size();
        save();
    }
    // Whole: never sent again.
    {
        std::lock_guard<std::mutex> lock(gFiles);
        files::append(folder + L"\\accepted.txt", s.entry.reportId + "\n");
        files::append(folder + L"\\sent.txt", s.entry.reportId + format(" %lld ", (long long)now) + s.entry.label + "\n");
        s.entry.state = EntryState::sent;
        s.entry.error.clear();
        writeState(dir, s);
        files::removeTree(dir);
    }
    shellLog::write(format("reports: %s sent whole (issue #%lld, %u parts)", s.entry.reportId.c_str(), (long long)s.entry.issue,
                           unsigned(out.comments.size())));
    return Outcome::sent;
}

} // namespace

int64_t unixNow() { return int64_t(std::time(nullptr)); }

std::string utcText(int64_t seconds) {
    const std::time_t t = std::time_t(seconds);
    std::tm utc = {};
    gmtime_s(&utc, &t);
    return format("%04d-%02d-%02d %02d:%02d", utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min);
}

Queue::Queue(std::wstring folder) : folder_(std::move(folder)) {}

std::wstring Queue::folderOf(const std::string& id) const { return validId(id) ? folder_ + L"\\" + widen(id) : std::wstring(); }

bool Queue::add(const Outgoing& report, const std::string& label, int64_t now, std::string& error, const std::wstring& payload) {
    if (!validId(report.reportId)) return error = "the report has no valid report_id", false;
    std::lock_guard<std::mutex> lock(gFiles);
    if (acceptedIds(folder_).count(report.reportId)) return error = "this report was sent already", false;
    const std::wstring dir = folder_ + L"\\" + widen(report.reportId);
    if (files::exists(dir + L"\\state.json")) return error = "this report is in the queue already", false;
    State s;
    s.entry.id = s.entry.reportId = report.reportId;
    s.entry.label = label;
    s.entry.parts = report.comments.size();
    s.entry.queuedAt = now;
    s.entry.nextTry = now;
    // (report.json and the payload before state.json: a folder without state.json is no report, and is taken away.)
    bool ok = files::makeDirectories(dir) && writeAtomically(dir + L"\\report.json", outgoingText(report));
    if (ok && !payload.empty()) ok = files::move(payload, dir + L"\\payload");
    if (!ok || !writeState(dir, s)) {
        error = format("the report could not be written in LocalState (error %lu)", GetLastError());
        files::removeTree(dir);
        return false;
    }
    shellLog::write(format("reports: %s queued (%s, %u parts)", report.reportId.c_str(), label.c_str(), unsigned(report.comments.size())));
    return true;
}

std::vector<Entry> Queue::entries() const {
    std::vector<Entry> out;
    std::lock_guard<std::mutex> lock(gFiles);
    for (const std::wstring& name : files::listFolders(folder_, L"*")) {
        State s;
        if (readState(folder_ + L"\\" + name, s) && s.entry.state != EntryState::sent) out.push_back(s.entry);
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.queuedAt != b.queuedAt ? a.queuedAt < b.queuedAt : a.id < b.id; });
    return out;
}

bool Queue::accepted(const std::string& reportId) const {
    std::lock_guard<std::mutex> lock(gFiles);
    return acceptedIds(folder_).count(reportId) != 0;
}

unsigned Queue::sentCount(int64_t* last) const {
    std::lock_guard<std::mutex> lock(gFiles);
    std::string text;
    unsigned n = 0;
    int64_t newest = 0;
    if (files::read(folder_ + L"\\sent.txt", text)) {
        size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at);
            if (end == std::string::npos) end = text.size();
            const std::string line = text.substr(at, end - at);
            const size_t space = line.find(' ');
            if (space != std::string::npos) {
                n++;
                newest = std::max<int64_t>(newest, _atoi64(line.c_str() + space + 1));
            }
            at = end + 1;
        }
    }
    if (last) *last = newest;
    return n;
}

bool Queue::retry(const std::string& id) {
    if (!validId(id)) return false;
    std::lock_guard<std::mutex> lock(gFiles);
    const std::wstring dir = folder_ + L"\\" + widen(id);
    State s;
    if (!readState(dir, s) || s.entry.state == EntryState::sent) return false;
    s.entry.state = EntryState::waiting;
    s.entry.nextTry = 0;
    // (What a failed try may have left at GitHub is looked for first: its parts. An issue that may have been made is marked
    // so already, when its request went unanswered.)
    if (s.entry.issue) s.unsurePart = true;
    return writeState(dir, s);
}

bool Queue::remove(const std::string& id) {
    if (!validId(id)) return false;
    std::lock_guard<std::mutex> lock(gFiles);
    const bool removed = files::removeTree(folder_ + L"\\" + widen(id));
    if (removed) shellLog::write("reports: " + id + " taken out of the queue unsent");
    return removed;
}

int64_t Queue::nextDue() const {
    int64_t due = 0;
    for (const Entry& e : entries())
        if (e.state == EntryState::waiting && (!due || e.nextTry < due)) due = e.nextTry;
    return due;
}

bool Queue::resealNow(const std::string& id, const Reseal& reseal, std::string& error) {
    std::lock_guard<std::recursive_mutex> running(gRun);
    const std::wstring dir = folderOf(id);
    State s;
    Outgoing out;
    {
        std::lock_guard<std::mutex> lock(gFiles);
        if (dir.empty() || !readState(dir, s) || !readOutgoing(dir, out)) return error = "the report is not in the queue", false;
    }
    if (renew(dir, out, s, reseal, "sent again", unixNow()) != Outcome::sent) return error = s.entry.error, false;
    std::lock_guard<std::mutex> lock(gFiles);
    s.entry.nextTry = 0;
    return writeState(dir, s);
}

unsigned Queue::run(const Endpoint& endpoint, int64_t now, const Reseal& reseal) {
    std::lock_guard<std::recursive_mutex> running(gRun);
    unsigned sent = 0;
    std::vector<std::wstring> names;
    {
        std::lock_guard<std::mutex> lock(gFiles);
        names = files::listFolders(folder_, L"*");
    }
    std::vector<std::pair<State, std::wstring>> due;
    for (const std::wstring& name : names) {
        const std::wstring dir = folder_ + L"\\" + name;
        State s;
        bool read;
        {
            std::lock_guard<std::mutex> lock(gFiles);
            read = readState(dir, s);
            // A folder an add never finished (no state.json), or a report sent whose folder outlived it: taken away.
            if (!read && !files::exists(dir + L"\\state.json")) files::removeTree(dir);
            if (read && acceptedIds(folder_).count(s.entry.reportId)) {
                files::removeTree(dir);
                read = false;
            }
        }
        if (read && s.entry.state == EntryState::waiting && s.entry.nextTry <= now) due.emplace_back(s, dir);
    }
    std::sort(due.begin(), due.end(), [](const auto& a, const auto& b) { return a.first.entry.queuedAt < b.first.entry.queuedAt; });
    for (auto& [s, dir] : due) {
        Outgoing out;
        bool read;
        {
            std::lock_guard<std::mutex> lock(gFiles);
            read = readOutgoing(dir, out);
        }
        if (!read || out.reportId != s.entry.reportId) {
            s.entry.state = EntryState::failed;
            s.entry.error = "the report's file could not be read";
            std::lock_guard<std::mutex> lock(gFiles);
            writeState(dir, s);
            continue;
        }
        const Outcome o = send(endpoint, folder_, dir, out, s, now, reseal);
        if (o == Outcome::sent) sent++;
        if (o == Outcome::waitNetwork) break;
    }
    return sent;
}

} // namespace megler::app::reports
