// The phone's network, for an Android app's ConnectivityManager (megler_set_network, core/include/megler.h; the framework's
// megler.Connectivity), as Windows says it (Windows.Networking.Connectivity): the Internet connection profile
// (NetworkInformation.GetInternetConnectionProfile) and its connectivity level -- the Internet, the Internet behind a captive
// portal (ConstrainedInternetAccess), the local network alone, none --; what it goes over: a WLAN profile is Wi-Fi, a WWAN
// one the cellular network, any other Ethernet (a PC's cable, a phone's USB); and its cost (ConnectionCost): a fixed or
// variable plan, roaming, or over its data limit is metered, and so is a cellular network whose cost Windows does not know,
// as Android takes a cellular network to be. Where Windows names no Internet profile, or one that reaches nothing, a Wi-Fi
// or cellular profile that reaches the local network is the network the phone is on (a Wi-Fi network with no way to the
// Internet); with none of those there is no network. The same on a phone and on a PC.
//
// Said to the core before an app starts and at each of Windows' NetworkStatusChanged, which comes on a thread of Windows'
// own; the log says each state once ("network: ..."). Where Windows will not say, the core is told nothing and keeps what
// it has -- at first, the Internet over Wi-Fi, which is what apps were always told.
//
// Play Store on the HP Elite x3 with no network (package 778) asked its user to sign in again, where Android shows its
// "You're offline" page: Megler had told it the phone was connected over Wi-Fi, always.
#pragma once

#include "megler.h"

#include <string>

namespace megler::app::networkState {

/// What Windows says of a connection profile, in its own numbers.
struct Profile {
    bool present = false;            // there is one
    int level = 0;                   // NetworkConnectivityLevel: 0 none, 1 local access, 2 constrained Internet access, 3 Internet access
    bool wlan = false, wwan = false; // IsWlanConnectionProfile, IsWwanConnectionProfile
    int cost = 0;                    // NetworkCostType: 0 unknown, 1 unrestricted, 2 fixed, 3 variable
    bool roaming = false, overDataLimit = false;
};

/// The network the core is told of: the Internet profile's, or where it reaches nothing (or there is none) the local one's
/// -- the Wi-Fi or cellular profile with the most access, which the caller picks --, or none.
megler_network describe(const Profile& internet, const Profile& local);
/// In the log's words: "the Internet over Wi-Fi, not metered".
std::string line(const megler_network& n);
/// What Windows says now; false when it would not say.
bool now(megler_network& out);
/// The last profile Windows reported, accessible from player threads without a WinRT apartment.
bool current(megler_network& out);
/// Tells the core what Windows says now when it has changed since it was last told (and says it in the log).
void tell();
/// tell() now and at every change of Windows' from now on, for as long as the process lives; the first call does it, the
/// others nothing.
void watch();

} // namespace megler::app::networkState
