#ifndef ANDROID_COMPATIBILITY_LAYER_NETWORK_H
#define ANDROID_COMPATIBILITY_LAYER_NETWORK_H

#include "megler.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A snapshot, not a guarantee of internet reachability. Zero is unknown. */
enum {
    ANDROID_COMPATIBILITY_LAYER_NETWORK_UNKNOWN = 0,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_OFFLINE = 1,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED = 2,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_LEGACY = 3,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_STATE_MASK = 3,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI = 4,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_CELLULAR = 8,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_ETHERNET = 12,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_BLUETOOTH = 16,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_MASK = 28,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_INTERNET = 32,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_VALIDATED = 64,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_TRUSTED = 128,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_METERED = 256,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_METERED = 512,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_ROAMING = 1024,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_ROAMING = 2048,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_RESTRICTED = 4096,
    ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_VPN = 8192
};

/* May be called on any thread; pass UNKNOWN when the host stops. */
MEGLER_API void android_compatibility_layer_network_publish(int snapshot);
typedef struct android_compatibility_layer_link {
    unsigned int interface_index;
    bool has_default_ipv4, has_default_ipv6;
    uint8_t gateway4[4], gateway6[16]; /* Network order; all zero for an on-link default route. */
    unsigned int dns_server_count;
    char dns_servers[8][48];
} android_compatibility_layer_link;
/* The link is copied, or cleared when unknown. */
MEGLER_API void android_compatibility_layer_network_publish_link(int snapshot, const android_compatibility_layer_link *link);

#ifdef __cplusplus
}
#endif
#endif
