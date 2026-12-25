/*
 * megler.WifiNative: the phone's Wi-Fi behind a Java app's android.net.wifi.WifiManager, over the shell's (megler_wifi_host,
 * core/include/megler.h). The Java side (framework-overlay/megler/Wifi.java) keeps the scans' results, decides when the
 * phone is scanned, makes Android's ScanResults and sends the broadcast; this asks the host: whether the phone can scan, a
 * scan, and the network it is connected to.
 *
 * The log says what the host answers as it changes, and what scans find: each of the first eight -- how many networks, how
 * many of them on 5 GHz, the strongest signal, how long Windows took -- and then once a minute while scans are made, how
 * many and what they found, so that a phone's log shows whether the Wi-Fi is heard without a line for every scan.
 */
#include "mg_java.h"
#include "../../include/android_compatibility_layer_network.h"

#include <stdio.h>
#include <string.h>

#include "../dvm/mg_dvm.h"
#include "../host/mg_host.h"
#include "../bionic/mg_net.h"

#define N(name) static void name(mg_jcall *c)

/* At most this many networks a scan: Android keeps a few hundred; a city street hears dozens. */
#define MAX_NETWORKS 128
#define SAID_SCANS 8

static megler_wifi_host g_host;
static mg_lock g_lock = MG_LOCK_INIT;
static int g_said_state = -1;
/* Read the state and its network ID together so Java never matches an old ID
   against the capabilities of a new link. */
static mg_lock g_network_lock = MG_LOCK_INIT;
static i64 g_network = ((i64)100 << 32) | ANDROID_COMPATIBILITY_LAYER_NETWORK_LEGACY;
static android_compatibility_layer_link g_link;
static unsigned int g_last_network_interface;

static i64 network_snapshot(void)
{
    i64 snapshot;
    mg_lock_acquire(&g_network_lock);
    snapshot = g_network;
    mg_lock_release(&g_network_lock);
    return snapshot;
}

u32 mg_net_default_id(void)
{
    u64 snapshot = (u64)network_snapshot();
    int state = (int)(snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_STATE_MASK);
    return state == ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED || state == ANDROID_COMPATIBILITY_LAYER_NETWORK_LEGACY
           ? (u32)(snapshot >> 32) : 0;
}

void android_compatibility_layer_network_publish(int snapshot)
{
    android_compatibility_layer_network_publish_link(snapshot, NULL);
}

void android_compatibility_layer_network_publish_link(int snapshot, const android_compatibility_layer_link *link)
{
    int state = snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_STATE_MASK;
    int transport = snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_MASK;
    int old;
    u32 id;
    unsigned int interface_index;
    bool new_link;
    if (state > ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED ||
        transport > ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_BLUETOOTH ||
        (snapshot & ~(ANDROID_COMPATIBILITY_LAYER_NETWORK_STATE_MASK | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_MASK |
                      ANDROID_COMPATIBILITY_LAYER_NETWORK_INTERNET | ANDROID_COMPATIBILITY_LAYER_NETWORK_VALIDATED |
                      ANDROID_COMPATIBILITY_LAYER_NETWORK_TRUSTED | ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_METERED |
                      ANDROID_COMPATIBILITY_LAYER_NETWORK_METERED | ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_ROAMING |
                      ANDROID_COMPATIBILITY_LAYER_NETWORK_ROAMING | ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_RESTRICTED |
                      ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_VPN)) ||
        ((snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_METERED) && (snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_METERED)) ||
        ((snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_ROAMING) && (snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_ROAMING)))
        snapshot = ANDROID_COMPATIBILITY_LAYER_NETWORK_UNKNOWN;
    state = snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_STATE_MASK;
    if (state != ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED) snapshot = state;
    transport = snapshot & ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_MASK;
    interface_index = (state == ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED && transport && link) ? link->interface_index : 0;
    mg_lock_acquire(&g_network_lock);
    old = (int)(u32)g_network;
    id = (u32)((u64)g_network >> 32);
    if (old == ANDROID_COMPATIBILITY_LAYER_NETWORK_LEGACY)
        old = ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI;
    new_link = state == ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED &&
               ((old & ANDROID_COMPATIBILITY_LAYER_NETWORK_STATE_MASK) != ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED ||
                (old & ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_MASK) != transport ||
                (interface_index && g_last_network_interface && interface_index != g_last_network_interface));
    if (new_link) id = id == 0x7fffffff ? 100 : id + 1;
    if (new_link || state != ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED || interface_index)
        g_last_network_interface = interface_index;
    g_network = ((i64)id << 32) | (u32)snapshot;
    if (interface_index) {
        unsigned int i;
        g_link = *link;
        if (g_link.dns_server_count > 8) g_link.dns_server_count = 8;
        for (i = 0; i < g_link.dns_server_count; i++)
            g_link.dns_servers[i][sizeof(g_link.dns_servers[i]) - 1] = 0;
    } else memset(&g_link, 0, sizeof(g_link));
    mg_lock_release(&g_network_lock);
    if (new_link) mg_note_once("ACL network: allocated a new default network identity");
}

static bool current_link(u32 id, mg_gif *out, android_compatibility_layer_link *route)
{
    mg_gif *list;
    unsigned int index;
    int n, i;
    bool found = false;
    mg_lock_acquire(&g_network_lock);
    index = id == (u32)((u64)g_network >> 32) ? g_link.interface_index : 0;
    mg_lock_release(&g_network_lock);
    if (!index) return false;
    n = mg_net_interfaces_android(&list);
    for (i = 0; i < n; i++) {
        if (list[i].host.index != index || list[i].host.kind == MG_IF_LOOPBACK) continue;
        *out = list[i];
        found = true;
        break;
    }
    free(list);
    if (found) {
        mg_lock_acquire(&g_network_lock);
        found = id == (u32)((u64)g_network >> 32) && index == g_link.interface_index;
        if (found) *route = g_link;
        mg_lock_release(&g_network_lock);
    }
    return found;
}
/* The scans said one by one, and the minute's summary after them. */
static int g_scans;
static u64 g_minute_from;
static int g_minute_scans, g_minute_failed, g_minute_most;

void mg_java_wifi_set_host(const megler_wifi_host *host)
{
    mg_lock_acquire(&g_lock);
    if (host) g_host = *host;
    else memset(&g_host, 0, sizeof(g_host));
    g_said_state = -1;
    g_scans = 0;
    g_minute_from = 0;
    g_minute_scans = g_minute_failed = g_minute_most = 0;
    mg_lock_release(&g_lock);
}

static const char *state_name(int s)
{
    switch (s) {
    case MEGLER_WIFI_ON: return "on: the phone's Wi-Fi can be scanned";
    case MEGLER_WIFI_OFF: return "off: the phone's Wi-Fi is switched off";
    case MEGLER_WIFI_DENIED: return "denied: Windows does not let Megler have the Wi-Fi (the package's wiFiControl, or a policy)";
    case MEGLER_WIFI_UNKNOWN: return "not asked yet";
    default: return "none: the phone has no Wi-Fi adapter";
    }
}

int mg_jwifi_state(bool ask)
{
    int s = g_host.state ? g_host.state(g_host.user, ask) : MEGLER_WIFI_NONE;
    bool say;
    mg_lock_acquire(&g_lock);
    say = s != g_said_state;
    g_said_state = s;
    mg_lock_release(&g_lock);
    if (say) mg_info("wifi: %s%s", state_name(s), ask ? " (asked)" : "");
    return s;
}

int mg_jwifi_scan(megler_wifi_network *out, int max, long long *time_ns)
{
    u64 t0 = mg_time_monotonic_ns(), now;
    int n = -1, i, five = 0, strongest = -1000, said, summary_scans = 0, summary_failed = 0, summary_most = 0;
    long long summary_s = 0;
    *time_ns = 0;
    if (max > 0 && g_host.scan) n = g_host.scan(g_host.user, out, max, time_ns);
    if (n > max) n = max;
    now = mg_time_monotonic_ns();
    for (i = 0; i < n; i++) {
        if (out[i].frequency_mhz >= 4900 && out[i].frequency_mhz < 5950) five++;
        if (out[i].rssi_dbm > strongest) strongest = out[i].rssi_dbm;
        if (out[i].ssid_size < 0) out[i].ssid_size = 0;
        if (out[i].ssid_size > 32) out[i].ssid_size = 32;
    }
    mg_lock_acquire(&g_lock);
    said = g_scans++;
    if (!g_minute_from) g_minute_from = now;
    g_minute_scans++;
    if (n < 0) g_minute_failed++;
    if (n > g_minute_most) g_minute_most = n;
    if (said >= SAID_SCANS && now - g_minute_from >= 60000000000ull) {
        summary_scans = g_minute_scans;
        summary_failed = g_minute_failed;
        summary_most = g_minute_most;
        summary_s = (long long)((now - g_minute_from) / 1000000000ull);
        g_minute_from = now;
        g_minute_scans = g_minute_failed = g_minute_most = 0;
    }
    if (said < SAID_SCANS) {
        /* (The scans said one by one count for no minute.) */
        g_minute_from = now;
        g_minute_scans = g_minute_failed = g_minute_most = 0;
    }
    mg_lock_release(&g_lock);
    if (said < SAID_SCANS) {
        char best[40] = "";
        if (n > 0) snprintf(best, sizeof(best), ", the strongest at %d dBm", strongest);
        if (n < 0) mg_info("wifi: scan %d could not be made (%s)", said + 1, g_host.scan ? "the shell's scan failed or the Wi-Fi is not to be had" : "no Wi-Fi here");
        else
            mg_info("wifi: scan %d found %d network%s (%d on 5 GHz)%s, in %llu ms", said + 1, n, n == 1 ? "" : "s", five, best,
                    (unsigned long long)((now - t0) / 1000000ull));
        if (said + 1 == SAID_SCANS) mg_info("wifi: the scans after these are said once a minute");
    } else if (summary_scans) {
        mg_info("wifi: %d scan%s in the last %lld s, %d of them failed; %d networks at most", summary_scans, summary_scans == 1 ? "" : "s", summary_s, summary_failed,
                summary_most);
    }
    return n;
}

bool mg_jwifi_connection(megler_wifi_network *out)
{
    memset(out, 0, sizeof(*out));
    return g_host.connection && g_host.connection(g_host.user, out);
}

/* What scan() and connection() hand Java, by index in meta (megler.WifiNative's M_*). */
enum { M_COUNT, M_TIME, M_COUNT_OF };
/* Each network's numbers in the int[] (megler.WifiNative's I_*). */
enum { I_SSID_SIZE, I_RSSI, I_FREQUENCY, I_SECURITY, I_PHY, I_ADHOC, I_RX_MBPS, I_TX_MBPS, I_STRIDE };

/* The networks as {long[] bssids, byte[] ssids (32 bytes each), int[] numbers (I_STRIDE each)}. */
static mg_jobj *networks_of(const megler_wifi_network *v, int n)
{
    mg_jobj *out = mg_dvm_new_array("[Ljava/lang/Object;", 3), *b, *s, *ints;
    int i;
    if (!out) return NULL;
    b = mg_dvm_new_array("[J", n);
    s = mg_dvm_new_array("[B", n * 32);
    ints = mg_dvm_new_array("[I", n * I_STRIDE);
    if (!b || !s || !ints) return NULL;
    for (i = 0; i < n; i++) {
        i32 *p = (i32 *)ints->u.arr.data + i * I_STRIDE;
        ((i64 *)b->u.arr.data)[i] = (i64)(v[i].bssid & 0xFFFFFFFFFFFFull);
        memcpy((u8 *)s->u.arr.data + i * 32, v[i].ssid, 32);
        p[I_SSID_SIZE] = v[i].ssid_size;
        p[I_RSSI] = v[i].rssi_dbm;
        p[I_FREQUENCY] = v[i].frequency_mhz;
        p[I_SECURITY] = v[i].security;
        p[I_PHY] = v[i].phy;
        p[I_ADHOC] = v[i].adhoc;
        p[I_RX_MBPS] = v[i].rx_mbps;
        p[I_TX_MBPS] = v[i].tx_mbps;
    }
    mg_dvm_ref_store(&out->u.oarr.v[0], b);
    mg_dvm_ref_store(&out->u.oarr.v[1], s);
    mg_dvm_ref_store(&out->u.oarr.v[2], ints);
    return out;
}

/* state(boolean ask): MEGLER_WIFI_* */
N(Wifi_state) { c->ret.i = mg_jwifi_state(c->args[0].z != 0); }
N(Network_state) { c->ret.i = (int)(u32)network_snapshot(); }
N(Network_snapshot) { c->ret.j = network_snapshot(); }
N(Network_linkInfo)
{
    mg_gif link;
    android_compatibility_layer_link route;
    char values[MG_NETIF_ADDRS][56], mtu[16];
    int i, n = 0;
    mg_jobj *result;
    c->ret.l = NULL;
    if (!current_link((u32)c->args[0].i, &link, &route)) return;
    for (i = 0; i < link.host.naddrs && i < MG_NETIF_ADDRS; i++) {
        const mg_sockaddr *addr = &link.host.addrs[i].addr;
        int prefix = link.host.addrs[i].prefix;
        char text[48];
        if (prefix < 0 || prefix > (addr->family == MG_AF_INET ? 32 : 128) ||
            !mg_net_format_address(addr, text, sizeof(text))) continue;
        snprintf(values[n++], sizeof(values[0]), "%s/%d", text, prefix);
    }
    result = mg_dvm_new_array("[Ljava/lang/String;", n + 4 + (int)route.dns_server_count);
    if (!result) return;
    snprintf(mtu, sizeof(mtu), "%u", link.host.mtu);
    mg_dvm_ref_store(&result->u.oarr.v[0], mg_dvm_new_string(link.name));
    mg_dvm_ref_store(&result->u.oarr.v[1], mg_dvm_new_string(mtu));
    for (i = 0; i < 2; i++) {
        mg_sockaddr gateway = { 0 };
        char text[48];
        if (i == 0 ? !route.has_default_ipv4 : !route.has_default_ipv6) continue;
        gateway.family = i == 0 ? MG_AF_INET : MG_AF_INET6;
        if (i == 0) memcpy(gateway.addr, route.gateway4, sizeof(route.gateway4));
        else memcpy(gateway.addr, route.gateway6, sizeof(route.gateway6));
        if (mg_net_format_address(&gateway, text, sizeof(text)))
            mg_dvm_ref_store(&result->u.oarr.v[i + 2], mg_dvm_new_string(text));
    }
    for (i = 0; i < n; i++) mg_dvm_ref_store(&result->u.oarr.v[i + 4], mg_dvm_new_string(values[i]));
    for (i = 0; i < (int)route.dns_server_count; i++)
        mg_dvm_ref_store(&result->u.oarr.v[n + 4 + i], mg_dvm_new_string(route.dns_servers[i]));
    if (route.dns_server_count) mg_note_once("ACL network: reported active per-network DNS servers");
    c->ret.l = result;
}

/*
 * scan(long[] meta): a scan, waited for; meta[M_COUNT] the networks' number (-1 for no scan), meta[M_TIME] when Windows' report
 * was made (ns since 1970); the networks as networks_of has them, null for no scan.
 */
N(Wifi_scan)
{
    mg_jobj *meta = c->args[0].l;
    static megler_wifi_network nets[MAX_NETWORKS];
    static mg_lock scanning = MG_LOCK_INIT;
    long long time_ns = 0;
    int n;
    c->ret.l = NULL;
    if (!meta || meta->u.arr.len < M_COUNT_OF) return;
    /* (One scan at a time: there is one thread of the framework's that asks, and the array is the core's.) */
    mg_lock_acquire(&scanning);
    memset(nets, 0, sizeof(nets));
    n = mg_jwifi_scan(nets, MAX_NETWORKS, &time_ns);
    ((i64 *)meta->u.arr.data)[M_COUNT] = n;
    ((i64 *)meta->u.arr.data)[M_TIME] = time_ns;
    if (n >= 0) c->ret.l = networks_of(nets, n);
    mg_lock_release(&scanning);
}

/* connection(long[] meta): the network the phone is connected to by Wi-Fi as networks_of has one, null when it is not on Wi-Fi. */
N(Wifi_connection)
{
    mg_jobj *meta = c->args[0].l;
    megler_wifi_network net;
    c->ret.l = NULL;
    if (!meta || meta->u.arr.len < M_COUNT_OF) return;
    if (!mg_jwifi_connection(&net)) return;
    ((i64 *)meta->u.arr.data)[M_COUNT] = 1;
    ((i64 *)meta->u.arr.data)[M_TIME] = 0;
    c->ret.l = networks_of(&net, 1);
}

/*
 * join(byte[] ssid, String password): the phone joined to that network (WifiManager.connect, from a thread of the framework's:
 * it waits for the shell's answer): MEGLER_WIFI_JOIN_*, FAILED where the shell cannot. power(boolean on): the radio turned
 * (WifiManager.setWifiEnabled): true when it was.
 */
N(Wifi_join)
{
    mg_jobj *ssid = c->args[0].l;
    const char *password = c->args[1].l ? mg_dvm_string_utf8(c->args[1].l) : NULL;
    int n = ssid ? (int)ssid->u.arr.len : 0;
    if (!g_host.join || n <= 0 || n > 32) {
        c->ret.i = MEGLER_WIFI_JOIN_FAILED;
        return;
    }
    mg_info("wifi: the phone to join \"%.*s\"%s, as the app asks", n, (const char *)ssid->u.arr.data, password && *password ? " with a password" : "");
    c->ret.i = g_host.join(g_host.user, (const unsigned char *)ssid->u.arr.data, n, password && *password ? password : NULL);
    mg_info("wifi: joining \"%.*s\": %d", n, (const char *)ssid->u.arr.data, c->ret.i);
    if (c->ret.i == MEGLER_WIFI_JOIN_OK) mg_note_once("ACL wifi: joined a network for the app");
}
N(Wifi_power)
{
    bool on = c->args[0].z != 0;
    c->ret.z = g_host.power && g_host.power(g_host.user, on);
    mg_info("wifi: the radio to be turned %s, as the app asks: %s", on ? "on" : "off", c->ret.z ? "done" : "not done");
    if (c->ret.z) mg_note_once("ACL wifi: turned the radio for the app");
}

/*
 * known(): the networks the shell knows (megler_wifi_host.known), each "<kind>\t<name>" -- for WifiManager.getConfiguredNetworks --,
 * or null where the shell cannot say.
 */
N(Wifi_known)
{
    char buf[8192];
    int n, i, count = 0;
    mg_jobj *arr;
    const char *p;
    c->ret.l = NULL;
    if (!g_host.known) return;
    buf[0] = 0;
    n = g_host.known(g_host.user, buf, (int)sizeof(buf));
    if (n < 0) return;
    buf[sizeof(buf) - 1] = 0;
    for (p = buf; *p; p++) if (*p == '\n') count++;
    arr = mg_dvm_new_array("[Ljava/lang/String;", count);
    if (!arr) return;
    for (p = buf, i = 0; *p && i < count; i++) {
        const char *end = strchr(p, '\n');
        char line[512];
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = 0;
        mg_dvm_ref_store(&arr->u.oarr.v[i], mg_dvm_new_string(line));
        p = end ? end + 1 : p + len;
    }
    c->ret.l = arr;
}

static const mg_jhle k_wifi[] = {
    { "megler/NetworkNative", "state", NULL, Network_state },
    { "megler/NetworkNative", "snapshot", "()J", Network_snapshot },
    { "megler/NetworkNative", "linkInfo", "(I)[Ljava/lang/String;", Network_linkInfo },
    { "megler/WifiNative", "state", NULL, Wifi_state },
    { "megler/WifiNative", "scan", NULL, Wifi_scan },
    { "megler/WifiNative", "connection", NULL, Wifi_connection },
    { "megler/WifiNative", "join", NULL, Wifi_join },
    { "megler/WifiNative", "power", NULL, Wifi_power },
    { "megler/WifiNative", "known", NULL, Wifi_known },
    { NULL, NULL, NULL, NULL },
};

const mg_jhle *mg_java_wifi_natives(void) { return k_wifi; }
