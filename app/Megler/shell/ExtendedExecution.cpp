#include "pch.h"

#include "shell/ExtendedExecution.h"

#include "shell/Files.h"
#include "shell/Platform.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include <winrt/Windows.ApplicationModel.ExtendedExecution.Foreground.h>

#include <map>

// Left out of the app partition by the SDK's headers, in every Windows's kernelbase all the same (shell/AppPackage.cpp).
extern "C" __declspec(dllimport) HMODULE WINAPI GetModuleHandleW(LPCWSTR moduleName);

namespace megler::app::extendedExecution {

namespace {

using namespace winrt::Windows::ApplicationModel::ExtendedExecution;
namespace fg = winrt::Windows::ApplicationModel::ExtendedExecution::Foreground;

struct Want {
    bool on = false;
    std::string why;
    std::function<void(bool)> revoked;
};

struct Running {
    std::string what;
    std::function<std::string()> where;
};

std::mutex gMutex; // guards everything below; never held across a call to Windows or a holder's callback
Want gWants[3];
Ledger gLedger;
bool gVisible = true;
bool gRefused = false; // Facts::refused
Kind gHeld = Kind::none; // held, or being asked for
ExtendedExecutionSession gOrdinary{nullptr};
fg::ExtendedExecutionForegroundSession gUnconstrained{nullptr};
int gSessionId = 0; // each session asked for has its own: a Revoked of one let go of is not taken for the one held now
bool gSettling = false, gSettleAgain = false;
std::string gLetGoWhy; // why the last that wanted the session no longer does
// The unconstrained session: refused in this run (and why), the capability in the token (tokenHas; -2 not looked at yet).
bool gUnconstrainedRefused = false;
int gUnconstrainedGranted = -2;
std::map<int, Running> gWorks;
int gNextWork = 1;

long long nowMs() { return (long long)GetTickCount64(); }

const char* holderName(Holder who) {
    return who == Holder::app ? "the app (Settings, In the Background: Keeps Running)" : who == Holder::work ? "Megler's own work" : "the auto run's checks";
}

/// Those that want the session, and why, in a line. Under gMutex.
std::string reasonsLocked() {
    std::string all;
    for (int i = 0; i < 3; i++)
        if (gWants[i].on) all += (all.empty() ? "" : "; ") + gWants[i].why;
    return all.empty() ? std::string("no one") : all;
}

Facts factsLocked(bool noUnconstrainedFlag) {
    Facts f;
    f.app = gWants[int(Holder::app)].on;
    f.work = gWants[int(Holder::work)].on;
    f.checks = gWants[int(Holder::checks)].on;
    f.held = gHeld;
    f.visible = gVisible;
    f.unconstrainedUsable = !noUnconstrainedFlag && !gUnconstrainedRefused && gUnconstrainedGranted != 0;
    f.refused = gRefused;
    return f;
}

/// The works under way, in a line. Under gMutex.
std::string worksLocked() {
    std::string all;
    for (const auto& [id, w] : gWorks) all += (all.empty() ? "" : ", ") + w.what;
    return all;
}

void settle();

/// Windows took the session `id` back: let go of, said, and each that wanted it told; Megler's works say where they stand.
/// Taken back as Megler was resumed, or while it is shown, it is asked for again at once; out of sight (system policy: the
/// ten minutes up, the screen locked), not until Megler is shown again. Windows's thread.
void revoked(int id, bool resumed) {
    Kind was;
    bool visible, again;
    std::string reasons;
    std::vector<std::function<void(bool)>> tell;
    std::vector<std::pair<std::string, std::function<std::string()>>> works;
    ExtendedExecutionSession ordinary{nullptr};
    fg::ExtendedExecutionForegroundSession unconstrained{nullptr};
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (id != gSessionId || gHeld == Kind::none) return;
        was = gHeld;
        ordinary = gOrdinary;
        unconstrained = gUnconstrained;
        gOrdinary = nullptr;
        gUnconstrained = nullptr;
        gHeld = Kind::none;
        gSessionId++;
        gLedger.revocations++;
        visible = gVisible;
        // (Taken back as Megler was resumed, maybe after its window was shown again: no word of Windows's against running on,
        // and no "shown" to come that would ask again.)
        again = resumed || visible;
        if (!again) gRefused = true;
        reasons = reasonsLocked();
        for (auto& w : gWants)
            if (w.on && w.revoked) tell.push_back(w.revoked);
        for (const auto& [n, w] : gWorks) works.emplace_back(w.what, w.where);
    }
    shellLog::writeNow(std::string("background: Windows took back ") + kindName(was) + (resumed ? ", as Megler was resumed" : " (system policy)") +
                       ", held for " + reasons +
                       (again ? ": asked for again now" : ": out of sight, Megler is suspended from now on, until it is shown again"));
    for (const auto& [what, where] : works) {
        std::string at;
        try {
            if (where) at = where();
        } catch (...) {
        }
        shellLog::writeNow("background: Megler's work under way as the session goes: " + what + (at.empty() ? std::string() : ": " + at) +
                           " -- it goes on where it stops once Megler runs again");
    }
    try {
        if (ordinary) ordinary.Close();
        if (unconstrained) unconstrained.Close();
    } catch (const winrt::hresult_error&) {
    }
    for (const auto& then : tell) {
        try {
            then(resumed);
        } catch (...) {
        }
    }
    shellLog::flush();
    if (again) settle();
}

std::string hresultText(const winrt::hresult_error& e) { return format("0x%08X ", unsigned(e.code())) + narrow(std::wstring(e.message())); }

/// What is held brought to what is wanted (plan), one step at a time, until nothing is left to do; one settle at a time --
/// a change meanwhile is looked at by the one under way. Any thread.
winrt::fire_and_forget settling() {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gSettling) {
            gSettleAgain = true;
            co_return;
        }
        gSettling = true;
    }
    for (;;) {
        const bool noUnconstrainedFlag = files::exists(platform::localStateDirectory() + L"\\flags\\no-unconstrained-session");
        Plan p;
        Kind was = Kind::none;
        bool visible = true;
        std::string reasons, letGoWhy;
        int id = 0;
        ExtendedExecutionSession ordinary{nullptr};
        fg::ExtendedExecutionForegroundSession unconstrained{nullptr};
        {
            std::lock_guard<std::mutex> lock(gMutex);
            const Facts f = factsLocked(noUnconstrainedFlag);
            p = plan(f);
            if (!p.letGo && p.ask == Kind::none) {
                if (!gSettleAgain) {
                    gSettling = false;
                    break;
                }
                gSettleAgain = false;
                continue;
            }
            visible = gVisible;
            reasons = reasonsLocked();
            letGoWhy = gLetGoWhy;
            if (p.letGo) {
                was = gHeld;
                ordinary = gOrdinary;
                unconstrained = gUnconstrained;
                gOrdinary = nullptr;
                gUnconstrained = nullptr;
                gHeld = Kind::none;
                gSessionId++;
            }
            if (p.ask != Kind::none) {
                gHeld = p.ask;
                id = ++gSessionId;
            }
        }
        if (p.letGo) {
            try {
                if (ordinary) ordinary.Close();
                if (unconstrained) unconstrained.Close();
            } catch (const winrt::hresult_error&) {
            }
            if (p.ask == Kind::none)
                shellLog::write("background: the extended execution session is let go of: " + (letGoWhy.empty() ? std::string("no one wants it") : letGoWhy) +
                                " (it was " + kindName(was) + ")");
            else
                shellLog::write(std::string("background: ") + kindName(was) + " is let go of, Megler shown, for " + kindName(p.ask) + ", for " + reasons);
        }
        if (p.ask == Kind::none) continue;
        shellLog::write(std::string("background: ") + kindName(p.ask) + " asked for, for " + reasons + (visible ? ", Megler shown" : ", Megler out of sight"));
        bool allowed = false;
        std::string failed;
        if (p.ask == Kind::unconstrained) {
            fg::ExtendedExecutionForegroundSession asked{nullptr};
            try {
                asked = fg::ExtendedExecutionForegroundSession();
                asked.Reason(fg::ExtendedExecutionForegroundReason::Unconstrained);
                asked.Description(L"Megler installs and updates apps");
                asked.Revoked([id](auto&&, fg::ExtendedExecutionForegroundRevokedEventArgs const& e) {
                    revoked(id, e.Reason() == fg::ExtendedExecutionForegroundRevokedReason::Resumed);
                });
                allowed = co_await asked.RequestExtensionAsync() == fg::ExtendedExecutionForegroundResult::Allowed;
            } catch (const winrt::hresult_error& e) {
                failed = hresultText(e);
            }
            bool current;
            {
                std::lock_guard<std::mutex> lock(gMutex);
                current = gSessionId == id;
                if (current && allowed) gUnconstrained = asked;
                if (current && !allowed) gHeld = Kind::none;
                if (!allowed) gUnconstrainedRefused = true;
            }
            if (allowed && current) {
                shellLog::write("background: Windows allowed the unconstrained session (ExtendedExecutionForegroundResult::Allowed): out of sight, Megler "
                                "runs on while it is held, for " + reasons);
            } else {
                // (Allowed after it was taken back or let go of meanwhile: let go of too.)
                if (asked) {
                    try {
                        asked.Close();
                    } catch (const winrt::hresult_error&) {
                    }
                }
                if (!allowed)
                    shellLog::write("background: " + (failed.empty() ? std::string("Windows denied the unconstrained session (ExtendedExecutionForegroundResult::Denied)")
                                                                     : "no unconstrained session: " + failed) +
                                    ": an ordinary one instead, and the unconstrained one is not asked for again in this run");
            }
        } else {
            ExtendedExecutionSession asked{nullptr};
            try {
                asked = ExtendedExecutionSession();
                asked.Reason(ExtendedExecutionReason::Unspecified);
                asked.Description(widen(reasons.size() > 200 ? reasons.substr(0, 200) : reasons));
                asked.Revoked([id](auto&&, ExtendedExecutionRevokedEventArgs const& e) {
                    revoked(id, e.Reason() == ExtendedExecutionRevokedReason::Resumed);
                });
                allowed = co_await asked.RequestExtensionAsync() == ExtendedExecutionResult::Allowed;
            } catch (const winrt::hresult_error& e) {
                failed = hresultText(e);
            }
            bool current;
            {
                std::lock_guard<std::mutex> lock(gMutex);
                current = gSessionId == id;
                if (current && allowed) gOrdinary = asked;
                if (current && !allowed) {
                    gHeld = Kind::none;
                    gRefused = true;
                }
            }
            if ((!allowed || !current) && asked) {
                try {
                    asked.Close();
                } catch (const winrt::hresult_error&) {
                }
            }
            if (!failed.empty())
                shellLog::write("background: no extended execution session: " + failed + ": out of sight, Megler is suspended");
            else if (allowed)
                shellLog::write("background: an extended execution session is held (ExtendedExecutionResult::Allowed): out of sight, Megler runs on for as "
                                "long as Windows lets it (some ten minutes on a phone), for " + reasons);
            else
                shellLog::write("background: Windows denied an extended execution session: out of sight, Megler is suspended");
        }
    }
}

void settle() { settling(); }

/// The capabilities the unconstrained session and the apps' compiles go by, as Megler's manifest declares them and as its
/// token has them, said once; whether the unconstrained one is tried goes by the token where it can be read.
void sayCapabilitiesOnce() {
    static std::once_flag once;
    std::call_once(once, [] {
        std::string manifest;
        files::read(platform::installDirectory() + L"\\AppxManifest.xml", manifest);
        std::string line = "background: Megler's capabilities for running out of sight:";
        int unconstrained = -1;
        for (const wchar_t* name : {L"extendedExecutionUnconstrained", L"extendedBackgroundTaskTime"}) {
            const bool declared = manifest.find("Name=\"" + narrow(name) + "\"") != std::string::npos;
            const int has = tokenHas(name);
            if (name == std::wstring(L"extendedExecutionUnconstrained")) unconstrained = declared ? has : 0;
            line += " " + narrow(name) + (declared ? " declared" : " not declared") +
                    (has == 1 ? ", granted (in the token)" : has == 0 ? ", not granted (not in the token)" : ", the token could not be read") + ";";
        }
        line.pop_back();
        shellLog::write(line);
        std::lock_guard<std::mutex> lock(gMutex);
        gUnconstrainedGranted = unconstrained;
    });
}

} // namespace

void want(Holder who, const std::string& why, std::function<void(bool resumed)> revoked) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        Want& w = gWants[int(who)];
        w.on = true;
        w.why = why;
        w.revoked = std::move(revoked);
    }
    if (who != Holder::app) sayCapabilitiesOnce();
    settle();
}

void unwant(Holder who, const std::string& why) {
    bool was, others;
    Kind heldNow;
    std::string reasons;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        Want& w = gWants[int(who)];
        was = w.on;
        w = Want();
        heldNow = gHeld;
        others = gWants[0].on || gWants[1].on || gWants[2].on;
        reasons = reasonsLocked();
        if (was && !others) gLetGoWhy = why;
    }
    if (!was) return;
    if (others && heldNow != Kind::none)
        shellLog::write(std::string("background: ") + holderName(who) + " no longer wants the extended execution session (" + why + "): kept for " + reasons);
    settle();
}

Kind held() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gHeld;
}

void setVisible(bool visible) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gVisible == visible) return;
        gVisible = visible;
        gLedger.setHidden(!visible, nowMs());
        if (visible) gRefused = false;
    }
    settle();
}

void setSuspended(bool suspended) {
    std::lock_guard<std::mutex> lock(gMutex);
    gLedger.setSuspended(suspended, nowMs());
}

bool visible() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gVisible;
}

Ledger ledger(long long* now) {
    std::lock_guard<std::mutex> lock(gMutex);
    if (now) *now = nowMs();
    return gLedger;
}

int tokenHas(const wchar_t* name) {
    using Derive = BOOL(WINAPI*)(LPCWSTR, PSID**, DWORD*, PSID**, DWORD*);
    using Check = BOOL(WINAPI*)(HANDLE, PSID, PBOOL);
    HMODULE kernel = GetModuleHandleW(L"kernelbase.dll");
    if (!kernel) return -1;
    const auto derive = reinterpret_cast<Derive>(reinterpret_cast<void*>(GetProcAddress(kernel, "DeriveCapabilitySidsFromName")));
    const auto check = reinterpret_cast<Check>(reinterpret_cast<void*>(GetProcAddress(kernel, "CheckTokenCapability")));
    if (!derive || !check) return -1;
    PSID* groups = nullptr;
    PSID* capabilities = nullptr;
    DWORD groupCount = 0, capabilityCount = 0;
    if (!derive(name, &groups, &groupCount, &capabilities, &capabilityCount)) return -1;
    int has = -1;
    for (DWORD i = 0; i < capabilityCount; i++) {
        BOOL yes = FALSE;
        // (No token: the thread's, else the process's.)
        if (!check(nullptr, capabilities[i], &yes)) continue;
        if (yes) has = 1;
        else if (has < 0) has = 0;
    }
    for (DWORD i = 0; i < groupCount; i++) LocalFree(groups[i]);
    for (DWORD i = 0; i < capabilityCount; i++) LocalFree(capabilities[i]);
    if (groups) LocalFree(groups);
    if (capabilities) LocalFree(capabilities);
    return has;
}

Work::Work(std::string what, std::function<std::string()> where) : what_(std::move(what)) {
    std::string works;
    bool shown;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        id_ = gNextWork++;
        gWorks[id_] = Running{what_, std::move(where)};
        works = worksLocked();
        shown = gVisible;
    }
    shellLog::write("background: " + what_ + " begins, Megler " + (shown ? "shown" : "out of sight"));
    want(Holder::work, "Megler's own work: " + works);
}

Work::~Work() { end(); }

void Work::end(const std::string& what) {
    if (ended_.exchange(true)) return;
    long long now = 0;
    const Ledger l = ledger(&now);
    shellLog::write(spanLine(what.empty() ? what_ : what, watch_.span(), l, now) + "; at its end " + kindName(held()) + " is held");
    std::string works;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gWorks.erase(id_);
        works = worksLocked();
    }
    if (works.empty())
        unwant(Holder::work, "Megler's own work has ended");
    else
        want(Holder::work, "Megler's own work: " + works);
}

} // namespace megler::app::extendedExecution
