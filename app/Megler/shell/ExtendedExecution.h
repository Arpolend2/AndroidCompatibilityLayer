// Megler kept running out of sight: the one extended execution session of its process, for whoever wants it, and the time
// Megler spends shown, hidden and suspended, which the waits of its own work count by.
//
// Windows suspends a UWP app the moment it is not in front -- minimized, or the phone's screen off -- unless it holds an
// extended execution session. A process may hold one at a time ("only one extended execution session can be requested at
// any time": a second one's constructor throws 0x8007139F while one is held), and ExtendedExecutionForegroundSession and
// ExtendedExecutionSession are not to be held together; so this file holds it for all that want it:
//
//   - a Java app shown in this process, Settings' In the Background: Keeps Running (player/Session.cpp): an ordinary session
//     (ExtendedExecutionSession, ExtendedExecutionReason::Unspecified), with which a phone runs the app some ten minutes
//     minimized (a Lumia 650's was taken back at ten, "system policy", 0.1.0.655);
//   - Megler's own work: Update All and an app's own install or update, the compiles ahead of time they start in the apps'
//     packages (megler.Aot, player/PlayService.h), Megler's own update downloaded from GitHub and installed (ui/Ota.h,
//     appPackage::installOwnUpdate): held from the moment the work begins, while Megler is still shown -- one asked for
//     once Windows has suspended it is too late (the owner minimized Megler during Update All on the HP Elite x3, 0.1.0.947:
//     suspended at 18:21:21, resumed at 18:34:05, and Subway Surfers' compile "let go of, 777.8 s after its start (it had
//     failed)") -- and let go of when it ends;
//   - an auto run's checks (App.cpp, a test build's).
//
// For Megler's own work and the checks it asks for the unconstrained session first: ExtendedExecutionForegroundSession with
// ExtendedExecutionForegroundReason::Unconstrained, which keeps the app running "regardless of the energy state of the device"
// for as long as it is held, for a sideloaded package that declares the restricted capability extendedExecutionUnconstrained
// (Package.appxmanifest; Microsoft's "Run in the background indefinitely"). It is in Windows.Foundation.UniversalApiContract
// 1.0, every device family's (Windows 10 from 10.0.10240.0); whether a phone's Windows grants the capability and answers
// Allowed is what the log says (tokenHas, and the answer): Microsoft's page speaks of the desktop. Where it is not granted, or
// Windows denies the session or has no such class, the ordinary session is asked for instead, and the unconstrained one is not
// asked again in this run. The flag no-unconstrained-session (LocalState\flags) asks only for the ordinary one, to compare.
//
// A session held of the other kind than is wanted now (the app's ordinary one when Update All begins, the unconstrained one
// when the work has ended and the app still wants one) is changed only while Megler is shown: between the one let go of and
// the other's answer a hidden Megler would be suspended.
//
// Taken back by Windows ("system policy": the ten minutes up, or, in some cases, the phone's screen locked), the session is
// gone, Megler is suspended a moment later, and each that wanted it is told (its `revoked`): Megler's work says where it
// stood. A session is asked for again, for those that still want one, when Megler is shown again. Its work then goes on where
// it stopped: the waits count the time Megler ran alone (Stopwatch), and a compile cut off meanwhile is started again, not
// counted failed (player/PlayService.cpp, ui/SeparateApps.cpp).
//
// The screen off: Megler keeps the screen on while it installs (ui/AppShell.cpp, updateDisplayRequest), but only while it is
// shown -- Windows lets a hidden app's display request go. Minimized, the phone's own timeout turns the screen off and locks
// it; with the ordinary session Windows may then take it back and suspend Megler (the Keeps Running history in
// player/Session.cpp). What the unconstrained session does on a locked phone is the log's to say: "background:" lines.
#pragma once

#include <atomic>
#include <cstdio>
#include <functional>
#include <string>

namespace megler::app::extendedExecution {

/// Who wants Megler kept running out of sight.
enum class Holder {
    app,    // a Java app shown in this process (Settings' In the Background: Keeps Running; player/Session.cpp)
    work,   // Megler's own work (Work, below)
    checks, // an auto run's checks (App.cpp)
};

/// The kinds of session.
enum class Kind {
    none,
    ordinary,      // ExtendedExecutionSession, ExtendedExecutionReason::Unspecified
    unconstrained, // ExtendedExecutionForegroundSession, ExtendedExecutionForegroundReason::Unconstrained
};

inline const char* kindName(Kind k) {
    return k == Kind::ordinary ? "an ordinary session (ExtendedExecutionSession, Unspecified)"
           : k == Kind::unconstrained ? "the unconstrained session (ExtendedExecutionForegroundSession, Unconstrained)"
                                      : "no session";
}

/// What the choice of a session goes by.
struct Facts {
    bool app = false, work = false, checks = false; // who wants one now
    Kind held = Kind::none;                         // the session held (or being asked for)
    bool visible = true;                            // Megler's window is shown
    bool unconstrainedUsable = true;                // the capability not known to be missing, no refusal this run, no flag
    bool refused = false;                           // Windows denied the session or took it back since Megler was last shown
};

/// The kind wanted now: none where no one wants one; the unconstrained one for Megler's own work and the checks where it
/// may be had; else the ordinary one.
inline Kind wanted(const Facts& f) {
    if (!f.app && !f.work && !f.checks) return Kind::none;
    if ((f.work || f.checks) && f.unconstrainedUsable) return Kind::unconstrained;
    return Kind::ordinary;
}

struct Plan {
    bool letGo = false;   // the session held is let go of
    Kind ask = Kind::none; // ... and this one asked for then
};

/// What is done now about the session, from what is held to what is wanted.
inline Plan plan(const Facts& f) {
    const Kind want = wanted(f);
    if (want == f.held) return {};
    if (want == Kind::none) return {true, Kind::none};
    if (f.held == Kind::none) {
        // (Denied, or taken back: not asked again until Megler is shown again -- Windows has just said no to running on.)
        if (f.refused) return {};
        return {false, want};
    }
    // Of the other kind: changed while shown alone.
    if (!f.visible) return {};
    return {true, want};
}

/// What Megler went through, as App.cpp tells it: shown or hidden, suspended or running, its session taken back. Times are
/// milliseconds of one monotonic clock (GetTickCount64, which runs on while Megler is suspended).
struct Ledger {
    bool hidden = false, suspended = false;
    long long hiddenSince = 0, suspendedSince = 0;
    long long hiddenTotal = 0, suspendedTotal = 0;
    unsigned suspensions = 0, revocations = 0;

    void setHidden(bool h, long long now) {
        if (h == hidden) return;
        if (h) hiddenSince = now;
        else hiddenTotal += now - hiddenSince;
        hidden = h;
    }
    void setSuspended(bool s, long long now) {
        if (s == suspended) return;
        if (s) {
            suspendedSince = now;
            suspensions++;
        } else {
            suspendedTotal += now - suspendedSince;
        }
        suspended = s;
    }
    long long hiddenMs(long long now) const { return hiddenTotal + (hidden ? now - hiddenSince : 0); }
    /// (Suspended still, as Windows has let Megler's threads go on and its Resuming has not been heard yet: counted until now.)
    long long suspendedMs(long long now) const { return suspendedTotal + (suspended ? now - suspendedSince : 0); }
};

/// A stretch of time from `start` on, measured against the ledger.
struct Span {
    long long start = 0, hiddenAt = 0, suspendedAt = 0;
    unsigned suspensionsAt = 0, revocationsAt = 0;

    static Span from(const Ledger& l, long long now) { return Span{now, l.hiddenMs(now), l.suspendedMs(now), l.suspensions, l.revocations}; }
    long long totalMs(long long now) const { return now - start; }
    long long hiddenMs(const Ledger& l, long long now) const { return l.hiddenMs(now) - hiddenAt; }
    long long suspendedMs(const Ledger& l, long long now) const { return l.suspendedMs(now) - suspendedAt; }
    /// The time Megler ran: the whole of it but its suspensions.
    long long awakeMs(const Ledger& l, long long now) const { return totalMs(now) - suspendedMs(l, now); }
    unsigned suspensions(const Ledger& l) const { return l.suspensions - suspensionsAt; }
    unsigned revocations(const Ledger& l) const { return l.revocations - revocationsAt; }
    /// Suspended or its session taken back since the start (or still suspended).
    bool interrupted(const Ledger& l) const { return suspensions(l) != 0 || revocations(l) != 0 || l.suspended; }
};

/// "12.3 min", "45.6 s".
inline std::string duration(long long ms) {
    char text[32];
    if (ms < 0) ms = 0;
    if (ms >= 120000)
        snprintf(text, sizeof(text), "%.1f min", double(ms) / 60000.0);
    else
        snprintf(text, sizeof(text), "%.1f s", double(ms) / 1000.0);
    return text;
}

/// The line at the end of a work: how long it took, and whether Megler was out of sight meanwhile -- minimized or the
/// screen off --, suspended, its session taken back. `what` is the work ("Update All, 12 jobs").
inline std::string spanLine(const std::string& what, const Span& s, const Ledger& l, long long now) {
    const long long total = s.totalMs(now), hidden = s.hiddenMs(l, now), suspended = s.suspendedMs(l, now);
    std::string line = "background: " + what + " is over after " + duration(total);
    if (hidden <= 0 && !s.suspensions(l)) {
        line += ": Megler was shown all along";
    } else {
        line += ", " + duration(hidden) + " of it with Megler out of sight (minimized or the screen off)";
        line += s.suspensions(l) ? ", " + duration(suspended) + " of that suspended (" + std::to_string(s.suspensions(l)) +
                                       (s.suspensions(l) == 1 ? " suspension)" : " suspensions)")
                                 : ", never suspended";
    }
    if (const unsigned r = s.revocations(l)) line += "; Windows took the extended execution session back " + (r == 1 ? std::string("once") : std::to_string(r) + " times");
    return line;
}

// ---- the session (ExtendedExecution.cpp)

/// `who` wants Megler kept running out of sight from now on, for `why` (said in the log): a session is asked for where none
/// is held. `revoked`, where given, is told when Windows takes the session back (true: as Megler was resumed; false: system
/// policy), on Windows's thread. Any thread; wanted again, `why` and `revoked` are replaced.
void want(Holder who, const std::string& why, std::function<void(bool resumed)> revoked = nullptr);
/// `who` no longer does: the session is let go of when no one does; `why` said.
void unwant(Holder who, const std::string& why);
/// The session held now.
Kind held();

/// App.cpp: Megler's window shown or not (VisibilityChanged), Megler suspended or resumed. Shown again, a session is asked for
/// again for those that still want one.
void setVisible(bool visible);
void setSuspended(bool suspended);
bool visible();

/// The ledger as it stands now, and the clock's now (ms).
Ledger ledger(long long* now);

/// Whether this process's token has the capability `name` (DeriveCapabilitySidsFromName and CheckTokenCapability, in a
/// phone's kernelbase from 15063 on): 1 yes, 0 no, -1 not known.
int tokenHas(const wchar_t* name);

/// A wait that counts the time Megler ran alone: a suspension is not counted (a compile's ten minutes were up at Megler's
/// resume after thirteen minutes suspended, 0.1.0.947). And whether Megler was suspended or its session taken back since.
class Stopwatch {
public:
    Stopwatch() { restart(); }
    void restart() {
        long long now = 0;
        const Ledger l = ledger(&now);
        span_ = Span::from(l, now);
    }
    long long awakeMs() const {
        long long now = 0;
        const Ledger l = ledger(&now);
        return span_.awakeMs(l, now);
    }
    long long totalMs() const {
        long long now = 0;
        ledger(&now);
        return span_.totalMs(now);
    }
    bool interrupted() const {
        long long now = 0;
        return span_.interrupted(ledger(&now));
    }
    const Span& span() const { return span_; }

private:
    Span span_;
};

/// Megler's own work, from its start to its end: the session wanted for it while it lasts (Holder::work, held while any work
/// is), and at its end a line that says how long it took and whether Megler was out of sight and suspended meanwhile
/// (spanLine). `where`, where given, says where the work stands, for the line said when Windows takes the session back.
/// Begun on any thread -- while Megler is shown, as its own work begins at a tap -- and ended on any.
class Work {
public:
    explicit Work(std::string what, std::function<std::string()> where = nullptr);
    ~Work();
    Work(const Work&) = delete;
    Work& operator=(const Work&) = delete;
    /// Its end, said with `what` (as it is known by then: "Update All, 12 jobs"; empty: as begun). Once.
    void end(const std::string& what = std::string());
    const Stopwatch& stopwatch() const { return watch_; }

private:
    std::string what_;
    Stopwatch watch_;
    int id_ = 0;
    std::atomic<bool> ended_{false};
};

} // namespace megler::app::extendedExecution
