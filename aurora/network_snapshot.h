#ifndef AURORA_NETWORK_SNAPSHOT_H
#define AURORA_NETWORK_SNAPSHOT_H

#include "../core/include/android_compatibility_layer_network.h"

inline int auroraNetworkSnapshot(bool hasKnownConfiguration, int activeCount,
                                 int activeTransport, bool online)
{
    if (activeCount > 0 || online)
        return ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED |
               (activeCount == 1 ? activeTransport : 0) |
               (online ? ANDROID_COMPATIBILITY_LAYER_NETWORK_INTERNET : 0);
    return hasKnownConfiguration ? ANDROID_COMPATIBILITY_LAYER_NETWORK_OFFLINE : ANDROID_COMPATIBILITY_LAYER_NETWORK_UNKNOWN;
}

inline int auroraNetworkCapabilities(int snapshot, bool routeValid, bool routeConnected,
                                     int routeTransport, bool routeOnline, bool routeFavorite,
                                     int metered = -1, int roaming = -1)
{
    const int transport = snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_MASK;
    if ((snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_STATE_MASK) != ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED ||
        !routeValid || !routeConnected || !transport || routeTransport != transport)
        return snapshot;
    // ConnMan stays "ready" when its own online check is not configured, so a ready route
    // plus Qt's successful probe is enough; WorkManager requires VALIDATED to run downloads.
    (void)routeOnline;
    if (snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_INTERNET)
        snapshot |= ANDROID_COMPATIBILITY_LAYER_NETWORK_VALIDATED;
    if ((transport == ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI && routeFavorite) ||
        transport == ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_CELLULAR ||
        transport == ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_ETHERNET)
        snapshot |= ANDROID_COMPATIBILITY_LAYER_NETWORK_TRUSTED;
    snapshot |= ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_VPN;
    if (snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_INTERNET)
        snapshot |= ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_RESTRICTED;
    if (metered < 0) {
        // Match the platform transport defaults where ConnMan has no metering property.
        if (transport == ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_CELLULAR) metered = 1;
        if (transport == ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI ||
            transport == ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_ETHERNET) metered = 0;
    }
    if (metered >= 0)
        snapshot |= metered ? ANDROID_COMPATIBILITY_LAYER_NETWORK_METERED : ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_METERED;
    if (transport != ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_CELLULAR) roaming = 0;
    if (roaming >= 0)
        snapshot |= roaming ? ANDROID_COMPATIBILITY_LAYER_NETWORK_ROAMING : ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_ROAMING;
    return snapshot;
}

#endif
