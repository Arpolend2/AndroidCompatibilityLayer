// Compatibility reports, as Megler's screens use them (docs/REPORTS.md): what a report is about, its making ready while
// its form is open (the logs gathered, scrubbed and fitted to the parts on a thread of their own), its sending from the
// form (report.json made, signed, sealed with the logs, the public header made), and the
// sender that takes the queue to GitHub whenever it is due, at Megler's start too.
//
// Nothing is sent but from the form, after the user pressed Send on it; the form shows the public header, the report and
// the scrubbed log first. Megler's Settings turn reports off altogether (megler.reports=off): no form is offered and the queue waits.
// A build has the bot's token only where it was given one (tools/build-appx.sh: MEGLER_REPORT_TOKEN or
// build/report-token.txt, never in the repository); without one, the form says reports are not set up in this build.
#pragma once

#include "shell/ReportFacts.h"
#include "shell/ReportJson.h"
#include "shell/ReportKey.h"
#include "shell/ReportPackage.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace megler::app::report {

enum class Kind { app, all };

/// What a report is about.
struct Subject {
    Kind kind = Kind::app;
    std::string package, label;      // the Android app's
    std::string versionName;
    int64_t versionCode = 0;
    std::string crash;               // the end of the app's reason, for a report from it
};

/// Whether reports are on (Settings): on unless set off.
bool enabled();
void setEnabled(bool on);
/// Whether this device's reports count: the compatibility table is of Windows 10 Mobile's phones for now, and the worker
/// takes no other's (its ACCEPTED_FAMILIES). Elsewhere the flag reports-anywhere (LocalState\flags) offers them all the
/// same, to try the form and the sending out on a PC.
bool deviceCounts();
/// Whether the screens offer a report: on, and a device that counts.
inline bool available() { return enabled() && deviceCounts(); }
/// Whether this build has the token reports are sent with.
bool configured();
/// Whether this build seals reports with the fixture's TEST key (not the project's).
bool testKey();

/// A report made ready.
struct Draft {
    std::string reportId;
    Subject subject;
    reports::Facts facts;
    std::string graphics;                       // "ANGLE", "Mesa"
    std::vector<std::string> flags;
    std::vector<std::string> packages;          // kind all: the apps whose logs are in it
    std::vector<reports::ScrubbedFile> files;   // as they are sent
    reports::Fitted fitted;                     // the logs fitted to the parts: their size, about how many parts
    reports::DeviceKey key;
    std::wstring folder;                        // LocalState\reports\drafts\<report_id>
    unsigned removed() const;
};

/// The making ready, on a thread of its own: poll it. Its files (the scrubbed logs) are kept as long as someone holds it --
/// the form, its preview, a Send under way -- and go with the last, unless it was sent.
class Preparation {
public:
    ~Preparation();
    bool done() const { return done_; }
    /// What it does now, for the form.
    std::string step() const;
    /// Why no report can be made (no log, too large, a failure), once done.
    std::string error() const;
    /// The draft, once done without an error.
    const Draft& draft() const { return draft_; }
private:
    friend std::shared_ptr<Preparation> prepare(Subject subject);
    friend bool send(const std::shared_ptr<Preparation>&, const std::string&, const std::string&, std::string&);
    mutable std::mutex mutex_;
    std::atomic<bool> done_{false};
    std::atomic<bool> sent_{false};
    std::string step_, error_;
    Draft draft_;
};
std::shared_ptr<Preparation> prepare(Subject subject);

/// report.json as it goes for `status` ("works", "caveats", "partial", "broken") and the comment (scrubbed here), without
/// its signature: the form's "what will be sent".
reports::Json reportOf(const Draft& draft, const std::string& status, const std::string& comment);
/// The public header that goes with it, its log's SHA-256 and parts not known before Send: placeholders.
reports::Json headerPreview(const Draft& draft, const reports::Json& report);
/// Sends: report.json made and signed (Windows Hello may ask for the PIN), sealed with the logs, the public header made,
/// the report queued, the sender woken. Off the UI thread. False with why.
bool send(const std::shared_ptr<Preparation>& prepared, const std::string& status, const std::string& comment, std::string& error);

/// The sender, started once at Megler's start (every package's: an app's own sends from its crash screen too).
void startSender();
/// The queue tried now (Settings' Send Now; after a Send).
void sendNow();
/// Where the queue stands, a line for the screens; empty when nothing was ever queued.
std::string queueText();
/// Whether reports wait.
bool waiting();
/// Whether a report waits for the user: it must go again under a new report_id, and Windows Hello signs it.
bool needsUser();
/// Those made afresh and signed now (Windows Hello may show its dialog), and sent; `said` why one could not be. Off the UI
/// thread.
void sendAgain(std::string& said);
/// Every report not sent tried again now, the failed too (Settings' Send Now).
void retryAll();
/// The reports not sent taken out of the queue.
void deleteWaiting();
/// Changes when the queue does (for the screens' refresh).
unsigned queueGeneration();

} // namespace megler::app::report
