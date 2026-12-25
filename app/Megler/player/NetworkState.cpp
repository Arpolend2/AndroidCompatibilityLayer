#include "pch.h"

#include "player/NetworkState.h"

#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include <winrt/Windows.Networking.Connectivity.h>

#include <atomic>
#include <mutex>

namespace megler::app::networkState {
namespace {

using winrt::Windows::Networking::Connectivity::ConnectionCost;
using winrt::Windows::Networking::Connectivity::ConnectionProfile;
using winrt::Windows::Networking::Connectivity::NetworkInformation;

/// A profile as Windows says it; an empty one for none.
Profile profileOf(const ConnectionProfile& p) {
    Profile out;
    if (!p) return out;
    out.present = true;
    out.level = int(p.GetNetworkConnectivityLevel());
    out.wlan = p.IsWlanConnectionProfile();
    out.wwan = p.IsWwanConnectionProfile();
    try {
        const ConnectionCost cost = p.GetConnectionCost();
        if (cost) {
            out.cost = int(cost.NetworkCostType());
            out.roaming = cost.Roaming();
            out.overDataLimit = cost.OverDataLimit();
        }
    } catch (const winrt::hresult_error&) {
        // (Its cost not said: unknown, which is metered for a cellular network alone.)
    }
    return out;
}

/// tell() one at a time: two of Windows' events at once would tell the core in either order.
std::mutex gTellMutex;
std::string gSaid;
megler_network gCurrent{};
bool gHaveProfile = false;
std::atomic<bool> gSaidRefusal{false};
std::once_flag gWatch;

} // namespace

megler_network describe(const Profile& internet, const Profile& local) {
    megler_network n = {};
    n.transport = MEGLER_NETWORK_WIFI;
    const Profile& p = internet.present && internet.level > 0 ? internet : local;
    if (!p.present || p.level <= 0) return n;
    n.access = p.level >= 3 ? MEGLER_NETWORK_INTERNET : p.level == 2 ? MEGLER_NETWORK_CONSTRAINED : MEGLER_NETWORK_LOCAL;
    n.transport = p.wlan ? MEGLER_NETWORK_WIFI : p.wwan ? MEGLER_NETWORK_CELLULAR : MEGLER_NETWORK_ETHERNET;
    n.roaming = p.roaming;
    n.metered = p.cost == 2 || p.cost == 3 || p.roaming || p.overDataLimit || (p.cost == 0 && p.wwan);
    return n;
}

std::string line(const megler_network& n) {
    if (n.access == MEGLER_NETWORK_NONE) return "no network";
    const char* reach = n.access == MEGLER_NETWORK_INTERNET ? "the Internet" : n.access == MEGLER_NETWORK_CONSTRAINED ? "the Internet behind a captive portal"
                                                                                                                     : "the local network alone";
    const char* over = n.transport == MEGLER_NETWORK_CELLULAR ? "the cellular network" : n.transport == MEGLER_NETWORK_ETHERNET ? "Ethernet" : "Wi-Fi";
    return format("%s over %s, %s%s", reach, over, n.metered ? "metered" : "not metered", n.roaming ? ", roaming" : "");
}

bool now(megler_network& out) {
    try {
        const Profile internet = profileOf(NetworkInformation::GetInternetConnectionProfile());
        Profile local;
        if (!internet.present || internet.level <= 0) {
            // (A Wi-Fi network with no way to the Internet is no Internet profile, but the phone is on it, as Android's would be.)
            for (const ConnectionProfile& p : NetworkInformation::GetConnectionProfiles()) {
                if (!p.IsWlanConnectionProfile() && !p.IsWwanConnectionProfile()) continue;
                const Profile candidate = profileOf(p);
                if (candidate.level <= 0) continue;
                if (!local.present || candidate.level > local.level || (candidate.level == local.level && candidate.wlan && !local.wlan)) local = candidate;
            }
        }
        out = describe(internet, local);
        return true;
    } catch (const winrt::hresult_error& e) {
        if (!gSaidRefusal.exchange(true)) {
            shellLog::write(format("network: Windows does not say the network (0x%08X): %s; an app is told what it was told before", unsigned(e.code()),
                                   narrow(e.message()).c_str()));
        }
        return false;
    }
}

bool current(megler_network& out) {
    std::lock_guard<std::mutex> lock(gTellMutex);
    if (!gHaveProfile) return false;
    out = gCurrent;
    return true;
}

void tell() {
    std::lock_guard<std::mutex> lock(gTellMutex);
    megler_network n = {};
    if (!now(n)) return;
    gCurrent = n;
    gHaveProfile = true;
    const std::string said = line(n);
    if (said == gSaid) return;
    gSaid = said;
    megler_set_network(&n);
    shellLog::write("network: " + said);
}

void watch() {
    std::call_once(gWatch, [] {
        tell();
        try {
            // Never taken off: wanted until the process ends. It comes on threads of Windows' own.
            NetworkInformation::NetworkStatusChanged([](auto&&) { tell(); });
        } catch (const winrt::hresult_error& e) {
            shellLog::write(format("network: no word of the network's changes (0x%08X): an app is told the network as it was at its start", unsigned(e.code())));
        }
    });
}

} // namespace megler::app::networkState
