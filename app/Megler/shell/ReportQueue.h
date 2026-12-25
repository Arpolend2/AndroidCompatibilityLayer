// The compatibility reports waiting to go, and their sending (docs/REPORTS.md, protocol v1 section 1): a folder of
// LocalState (LocalState\reports\queue), one folder a report, kept until GitHub has every part of it -- so a report sent
// with no network, or into GitHub's rate limit, goes later, at Megler's next start if need be -- and the sending itself:
// the issue in megler-reports/inbox, then its parts as comments a second apart, through GitHub's REST API with the bot's
// token (Windows.Web.Http, as Megler's own update asks GitHub).
//
//   <folder>\<entry>\report.json    what is sent now: its report_id, the issue's title and body, each comment's body
//   <folder>\<entry>\state.json     how far it is: the issue's number and when it was made, the parts GitHub has, the
//                                   tries, when the next is, the last error, the report_ids used before
//   <folder>\<entry>\payload\       what the report is made of, to make it afresh (shell/Report.cpp's: its scrubbed logs)
//   <folder>\accepted.txt           every report_id GitHub took whole, a line each: never sent again
//   <folder>\sent.txt               the same with when, for the screens ("3 sent, the last on 2026-12-01 14:02 UTC")
//
// The inbox takes a report_id once: its worker deletes an issue whose parts are not all in after 15 minutes, and a report
// sent again under the id of one it saw is a replay. So an issue whose parts could not all go within 13 minutes, and one
// whose making may have reached GitHub without its answer and is not to be found, are given up, and the report is made
// afresh under a new report_id (Reseal) -- by itself where that needs no one (a report signed by no key, or by none that
// asks), by the user's Send Again where Windows Hello must sign it. What may have reached GitHub though its answer did not
// is looked for before anything is sent again: the issue by its title among the bot's, the parts among its comments.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace megler::app::reports {

/// Where reports go: GitHub's API (the tests' own fake one), the inbox, the bot that makes its issues, its token; how long
/// a request may take, the pause between two posts, the tries of a part within one run.
struct Endpoint {
    std::wstring api = L"https://api.github.com";
    std::string repo = "megler-reports/inbox";
    std::string bot = "megler-reports-bot";
    std::string token;
    std::string userAgent = "Megler";
    unsigned timeoutSeconds = 60;
    unsigned pauseMs = 1000;
    std::vector<unsigned> partRetriesMs = {3000, 10000};
    /// How long after its issue was made a report's parts may still go: the worker deletes it at 15 minutes.
    int64_t partsWindow = 13 * 60;
};

/// A report as it is sent: the issue, then each part a comment.
struct Outgoing {
    std::string reportId;
    std::string title, body;
    std::vector<std::string> comments;
};

/// The report in `entryDir` made afresh under a new report_id, into `fresh`: false with `needsUser` where only the user
/// can (Windows Hello signs it), or with `error` where it cannot be.
using Reseal = std::function<bool(const std::wstring& entryDir, Outgoing& fresh, bool& needsUser, std::string& error)>;

enum class EntryState { waiting, failed, needsUser, sent };

struct Entry {
    std::string id;             // its folder's name: the report_id it was queued under
    std::string reportId;       // the report_id it goes under now
    EntryState state = EntryState::waiting;
    std::string label;          // what it is about, for the screens: the app's name, or "all logs"
    int64_t issue = 0;          // its issue's number once GitHub made it
    int64_t issueAt = 0;        // ... and when (seconds since 1970, UTC)
    size_t parts = 0, partsSent = 0;
    unsigned attempts = 0;      // the tries that ended without all of it
    int64_t nextTry = 0;        // seconds since 1970 (UTC): not before then
    std::string error;          // why the last try ended short
    int64_t queuedAt = 0;
    unsigned resealed = 0;      // how many report_ids it went under before this one
};

class Queue {
public:
    explicit Queue(std::wstring folder);

    /// The report put in the queue, with `payload` (a folder, moved into it; empty: none) for making it afresh; false with
    /// why where it cannot be: a report_id already sent or waiting, or the folder not written.
    bool add(const Outgoing& report, const std::string& label, int64_t now, std::string& error, const std::wstring& payload = {});
    /// The reports waiting, failed or waiting for the user, the oldest first.
    std::vector<Entry> entries() const;
    /// Whether GitHub took the report_id whole.
    bool accepted(const std::string& reportId) const;
    /// How many were sent, and when the last was (seconds since 1970, 0 never).
    unsigned sentCount(int64_t* last = nullptr) const;
    /// A failed one tried again at the next run; a waiting one at once.
    bool retry(const std::string& id);
    /// One taken out of the queue unsent (its parts already at GitHub stay there, and the worker drops them in time).
    bool remove(const std::string& id);
    /// The folder of an entry, for its payload.
    std::wstring folderOf(const std::string& id) const;

    /// Every report that is due sent as far as it goes, the oldest first, on the calling thread (a worker's); `now` in
    /// seconds since 1970. Stops at the first that has to wait for the network or the rate limit: the others would too.
    /// `reseal` makes a report afresh where its report_id cannot be used again; without one, such a report fails. How many
    /// were sent whole.
    unsigned run(const Endpoint& endpoint, int64_t now, const Reseal& reseal = {});
    /// An entry waiting for the user made afresh now with `reseal` (whose Windows Hello may ask), and due at once.
    bool resealNow(const std::string& id, const Reseal& reseal, std::string& error);
    /// The earliest time a waiting report is due, 0 when none waits.
    int64_t nextDue() const;

private:
    std::wstring folder_;
};

/// "2026-12-01 14:02" (UTC) of seconds since 1970.
std::string utcText(int64_t seconds);
/// Seconds since 1970, now.
int64_t unixNow();

} // namespace megler::app::reports
