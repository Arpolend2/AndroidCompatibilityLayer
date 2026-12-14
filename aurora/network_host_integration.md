# Aurora network host

The Android framework reads the latest process-local snapshot through
`megler.NetworkNative`. The Qt host publishes it from the Qt thread; the
native snapshot is atomic. For compatibility, shells that do not publish retain
the previous synthetic Wi-Fi behavior. The Aurora preview constructs the host
before starting Android, so Aurora receives an actual snapshot or unknown;
after the host shuts down the state is unknown.

Integration:

1. The application target includes `aurora/network_host.cpp` and links
   `Qt5::Network` and `Qt5::DBus`; the core includes
   `core/src/drivers/mg_java_wifi.c`.
2. The Android child constructs exactly one `AuroraNetworkHost`
   on the Qt application thread after `QGuiApplication` is created and before
   `megler_run`. Keep it alive while the Android app runs. Call `shutdown()`
   on that same thread before destroying the Qt application; it is idempotent.
3. Keep the framework DEX and core in sync. After changing network Java
   sources or `framework-overlay/megler/NetworkNative.java`, rebuild and deploy
   every generated DEX part with the Android root. Do not mix the framework
   with an older core lacking the native registration.
4. On the device, verify unknown startup, Wi-Fi, mobile data, airplane mode,
   network changes, callback unregister and shutdown. A build or SDK package
   does not establish that the device's network backend reports these states.

Qt's active configuration indicates an active bearer, not necessarily
internet access. Aurora's `isOnline()` probes a configured address and is used
as evidence for `NET_CAPABILITY_INTERNET`. ConnMan services are queried
asynchronously over the system D-Bus every two seconds; only a single connected
service is considered unambiguous. For that service matching the single active
Qt bearer, its `ready` or `online` state plus
Qt's successful probe maps to `NET_CAPABILITY_VALIDATED`. ConnMan stays `ready`
when its own online check is not configured, and WorkManager (used by Aurora
Store downloads) cancels work without VALIDATED. This is not a guarantee of
internet access: the probe endpoint is configurable, including a private one.
For that same matching default route, a favorite Wi-Fi connection, a cellular
connection or Ethernet maps to `NET_CAPABILITY_TRUSTED`. ConnMan's favorite
status means a successful connection was saved; it is an approximation of
Android's implicit user trust, not an assessment of network security.
No extra external connectivity probe is performed. Multiple
active configurations, unsupported bearers, or no known configuration do not
invent a transport. No known configuration and a failed probe yield unknown;
known inactive configurations and a failed probe yield offline. Check these
semantics against the device backend, particularly when saved configurations
remain visible offline.

Android reports no active network for unknown or offline. Existing callbacks
wait through unknown; a known offline state emits `onLost`. Callbacks are
polled every 500 ms and dispatched through their requested handler. This
represents one default network rather than Android's complete network set.
Its ID is published atomically with the state. Capability updates preserve the
ID; a new transport or a return from offline or unknown gets a new ID. Each
lost callback carries the previous ID, even if polling missed the offline
state. The Android handle and `Parcel` can reconstruct a `Network` value; a
stale value does not resolve to the new default route.

`WifiManager.getCurrentNetwork()` returns that ID only while Wi-Fi is the
default bearer. Its connection info reports the active Wi-Fi line and its
DHCP address/mask come from that interface, if known. This is not a DHCP
lease database or a radio-state query; it does not invent a frequency or
link speed. `TelephonyManager.getDataState()` reports an active cellular
bearer as connected independently of internet validation.

The matching service can also supply its interface index. The core exposes
that interface by its Android-visible name and reports the current addresses,
MTU, connected prefixes and explicit defaults visible in Linux's IPv4/IPv6
route tables. It does not infer a gateway from an address or pick between
ambiguous defaults. `onLinkPropertiesChanged` can fire without a change of
network ID. DNS still uses the host-wide resolver; the snapshot is not the
complete set of Linux policy routes.

The bionic `android_res_*` APIs use the host's raw DNS resolver. A query
returns a guest descriptor which becomes readable once the reply or resolver
error is ready. `android_res_nresult` and `android_res_cancel` consume the
descriptor; an in-progress host exchange can still run until it returns or
times out. This supports the current Android network handle or the system
default, not separate resolver settings for each link.

`NsdManager` uses the reported active interface for multicast DNS, joins
`224.0.0.251:5353`, and uses a separate socket bound to that link for queries.
It rejects a stale or unresolvable link and stops when the known network or
interface addresses change. If joining the group fails, discovery and
resolution can still use direct replies; registration fails explicitly.
This does not implement IPv6 multicast, offload, or continuous service-info
callbacks. The link needs an IPv4 address even when a service supplies AAAA
records.

Only a matching, unambiguous default route supplies metering and roaming facts.
An explicit ConnMan metering property takes precedence; otherwise a matched
cellular route is treated as metered and a matched Wi-Fi or Ethernet route as
unmetered. An absent cellular roaming property remains unknown. A matched
non-VPN bearer can report `NOT_VPN`; this does not detect independent tunnels.
The bridge does not report bandwidth, signal strength, network binding or
Wi-Fi radio power. Without a trusted match, unknown capabilities are
not asserted. Explicit requests can therefore fail to match when a capability
is either required or forbidden but its state is unknown.

The framework polls the snapshot for sticky `CONNECTIVITY_ACTION` and
`WifiManager.NETWORK_STATE_CHANGED_ACTION`. Known link loss and replacement
notify runtime receivers on their registered Handler; manifest receivers
require targets below API 24 and 26 respectively. Unknown startup and
capability-only changes do not emit a link transition. Wi-Fi association
reflects the default bearer, not other connected Wi-Fi interfaces or
`WIFI_STATE_CHANGED_ACTION` for radio power.

`NetworkInfo` uses the same snapshot. A lost bearer retains its reported
roaming value, and a replacement marks the lost bearer as failover and
includes the new bearer. Each receiver gets its own copy of this payload.
Native default-bearer selection accepts only the current handle or zero;
it does not pin sockets to an interface or select a different DNS resolver.

`JobScheduler` uses these same default-route facts when deciding whether to
start a job. Standard network types do not implicitly require `VALIDATED`
or `TRUSTED`; explicit `NetworkRequest` capabilities remain in force. A job
with an override deadline can still start without a matching route. Check
Cellular, metered Wi-Fi and route changes on the target device.

For requests requiring both internet and validation, the `MeglerNetwork`
diagnostic records missing capabilities and transport mismatches once per
distinct combination. The host logs snapshot changes without network names.

Focused tests are `aurora/tests/network_snapshot_test.cpp`,
`network_native_test.c`, `network_host_test.cpp`, `network_connman_dbus_test.cpp` and
`network_java/NetworkConnectivityTest.java`, `network_java/WifiLinkTest.java`,
and `network_java/megler/NetworkBroadcastTest.java`.
The Java tests use test-only
network and handler substitutes; run against separately compiled framework
classes, not the shared DEX. Run the D-Bus test in a session bus, for example
with `dbus-run-session`.
