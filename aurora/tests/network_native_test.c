#include "../../core/src/drivers/mg_java_wifi.c"

#include <assert.h>
#include <pthread.h>

void mg_lock_acquire(mg_lock *lock) { assert(pthread_mutex_lock(&lock->m) == 0); }
void mg_lock_release(mg_lock *lock) { assert(pthread_mutex_unlock(&lock->m) == 0); }

void mg_note_once(const char *fmt, ...) { (void)fmt; }

int mg_net_interfaces_android(mg_gif **out)
{
    *out = calloc(2, sizeof(**out));
    assert(*out);
    (*out)[0].host.index = 1;
    (*out)[0].host.kind = MG_IF_LOOPBACK;
    (*out)[1].host.index = 7;
    (*out)[1].host.kind = MG_IF_WIFI;
    (*out)[1].host.mtu = 1372;
    strcpy((*out)[1].name, "wlan1");
    return 2;
}

static int read_snapshot(void)
{
    mg_jcall call = {0};
    Network_state(&call);
    return call.ret.i;
}

static u64 read_network(void)
{
    mg_jcall call = {0};
    Network_snapshot(&call);
    return (u64)call.ret.j;
}

static void *publish_many(void *unused)
{
    int i;
    (void)unused;
    for (i = 0; i < 100000; ++i)
        android_compatibility_layer_network_publish((i & 1) ? ANDROID_COMPATIBILITY_LAYER_NETWORK_OFFLINE :
            ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI | ANDROID_COMPATIBILITY_LAYER_NETWORK_INTERNET);
    return NULL;
}

int main(void)
{
    pthread_t thread;
    int i;
    assert(read_snapshot() == ANDROID_COMPATIBILITY_LAYER_NETWORK_LEGACY);
    assert(read_network() >> 32 == 100);
    android_compatibility_layer_network_publish(ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI);
    assert(read_network() >> 32 == 100);
    android_compatibility_layer_network_publish(ANDROID_COMPATIBILITY_LAYER_NETWORK_UNKNOWN);
    assert(read_snapshot() == ANDROID_COMPATIBILITY_LAYER_NETWORK_UNKNOWN);
    android_compatibility_layer_network_publish(ANDROID_COMPATIBILITY_LAYER_NETWORK_OFFLINE | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI);
    assert(read_snapshot() == ANDROID_COMPATIBILITY_LAYER_NETWORK_OFFLINE);
    assert(read_network() >> 32 == 100);
    android_compatibility_layer_network_publish(ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_CELLULAR | ANDROID_COMPATIBILITY_LAYER_NETWORK_INTERNET);
    assert(read_snapshot() == (ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_CELLULAR | ANDROID_COMPATIBILITY_LAYER_NETWORK_INTERNET));
    assert(read_network() >> 32 == 101);
    android_compatibility_layer_network_publish(ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI |
                           ANDROID_COMPATIBILITY_LAYER_NETWORK_INTERNET | ANDROID_COMPATIBILITY_LAYER_NETWORK_VALIDATED | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRUSTED);
    assert(read_snapshot() == (ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI |
                               ANDROID_COMPATIBILITY_LAYER_NETWORK_INTERNET | ANDROID_COMPATIBILITY_LAYER_NETWORK_VALIDATED | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRUSTED));
    assert(read_network() >> 32 == 102);
    android_compatibility_layer_network_publish(ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI);
    assert(read_network() >> 32 == 102);
    {
        int snapshot = ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED | ANDROID_COMPATIBILITY_LAYER_NETWORK_METERED |
                       ANDROID_COMPATIBILITY_LAYER_NETWORK_ROAMING;
        android_compatibility_layer_network_publish(snapshot);
        assert(read_snapshot() == snapshot);
        android_compatibility_layer_network_publish(snapshot | ANDROID_COMPATIBILITY_LAYER_NETWORK_NOT_ROAMING);
        assert(read_snapshot() == ANDROID_COMPATIBILITY_LAYER_NETWORK_UNKNOWN);
        assert(read_network() >> 32 == 103);
    }
    android_compatibility_layer_network_publish(0x4000);
    assert(read_snapshot() == ANDROID_COMPATIBILITY_LAYER_NETWORK_UNKNOWN);
    assert(pthread_create(&thread, NULL, publish_many, NULL) == 0);
    for (i = 0; i < 100000; ++i) {
        u64 snapshot = read_network();
        int s = (int)(u32)snapshot;
        assert(s == ANDROID_COMPATIBILITY_LAYER_NETWORK_UNKNOWN || s == ANDROID_COMPATIBILITY_LAYER_NETWORK_OFFLINE ||
               s == (ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI | ANDROID_COMPATIBILITY_LAYER_NETWORK_INTERNET));
        assert(snapshot >> 32 >= (s == ANDROID_COMPATIBILITY_LAYER_NETWORK_UNKNOWN ? 103u : 104u));
    }
    assert(pthread_join(thread, NULL) == 0);
    assert(read_network() >> 32 == 50103);
    {
        const int wifi = ANDROID_COMPATIBILITY_LAYER_NETWORK_CONNECTED | ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI;
        mg_gif link;
        android_compatibility_layer_link published = {
            .interface_index = 7, .has_default_ipv4 = true, .gateway4 = {192, 0, 2, 1},
            .dns_server_count = 2, .dns_servers = {"192.0.2.53", "2001:4860:4860::8888"}
        };
        android_compatibility_layer_link route;
        u32 id;
        android_compatibility_layer_network_publish_link(wifi, &published);
        id = (u32)(read_network() >> 32);
        published.gateway4[3] = 2;
        assert(current_link(id, &link, &route));
        assert(!strcmp(link.name, "wlan1") && link.host.mtu == 1372);
        assert(route.has_default_ipv4 && !route.has_default_ipv6 && route.gateway4[3] == 1);
        assert(route.dns_server_count == 2 && !strcmp(route.dns_servers[0], "192.0.2.53"));
        strcpy(published.dns_servers[0], "192.0.2.54");
        assert(current_link(id, &link, &route) && !strcmp(route.dns_servers[0], "192.0.2.53"));
        published.dns_server_count = 9;
        android_compatibility_layer_network_publish_link(wifi, &published);
        assert(read_network() >> 32 == id);
        assert(current_link(id, &link, &route) && route.dns_server_count == 8);
        assert(!current_link(id - 1, &link, &route));
        android_compatibility_layer_network_publish(wifi);
        assert(!current_link(id, &link, &route));
        published.interface_index = 8;
        android_compatibility_layer_network_publish_link(wifi, &published);
        assert(read_network() >> 32 == id + 1);
        assert(!current_link(id + 1, &link, &route));
        published.interface_index = 7;
        android_compatibility_layer_network_publish_link(ANDROID_COMPATIBILITY_LAYER_NETWORK_OFFLINE, &published);
        assert(!current_link(id + 1, &link, &route));
    }
    return 0;
}
