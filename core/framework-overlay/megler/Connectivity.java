// Megler: new in the overlay. The phone's network as an app's ConnectivityManager tells it, and the news of it.
//
// Why. ConnectivityManager said the phone was connected over Wi-Fi, always: the phone's network was not watched, and an app that
// asks before it goes out never learnt it was offline. Play Store on the HP Elite x3 with no network (package 778) went on
// to fetch; Google Play services' token came back NETWORK_ERROR, AccountManager said NetworkError as it should, Finsky's Volley
// took it for an AuthFailureError and its gRPC call for UNAUTHENTICATED, and it asked its user to sign in again where Android
// shows its "You're offline" page.
//
// Now the network is the shell's (megler_set_network: Windows' Internet connection profile, its connectivity level, kind and
// cost), which the core keeps (mg_network_read, Native.network), and ConnectivityManager answers from it as Android 9 and 14 do:
//   - no network: getActiveNetwork and getActiveNetworkInfo null, getAllNetworks empty, isActiveNetworkMetered true;
//   - a network: a Network with its netId (another for a network that comes after none or over another transport, as on
//     Android); NetworkCapabilities with INTERNET, NOT_RESTRICTED, TRUSTED, NOT_VPN, FOREGROUND, NOT_CONGESTED, NOT_SUSPENDED and
//     NOT_VCN_MANAGED, VALIDATED only where it reaches the Internet (CAPTIVE_PORTAL where a portal stands in the way),
//     NOT_METERED and NOT_ROAMING where it is not, and TRANSPORT_WIFI, TRANSPORT_CELLULAR or TRANSPORT_ETHERNET; its NetworkInfo
//     CONNECTED, of that type (a cellular one with the SIM's network type for its subtype);
//   - NetworkCallbacks: told when they are registered and from then on as the network changes, on their Handler or on the
//     connectivity thread (changed, which the Java driver calls on the main thread when the core's network became another):
//     onAvailable, then onCapabilitiesChanged, onLinkPropertiesChanged and onBlockedStatusChanged, when a network comes that
//     satisfies the callback's request; onCapabilitiesChanged when that network changes; onLost when it goes. A callback that
//     follows every network (registerNetworkCallback) hears the old one lost when another takes its place; one that follows the
//     default or the best one (registerDefaultNetworkCallback, requestNetwork, registerBestMatchingNetworkCallback) hears only
//     the new one available, as Android tells them;
//   - requestNetwork: a request the network there is does not satisfy is unavailable at once (onUnavailable), as before -- Megler
//     brings up no other network for it --; with no network it waits for one, and is unavailable when its timeout passes;
//   - CONNECTIVITY_ACTION when a network comes, goes or another takes its place -- to the receivers registered while the app
//     runs, and for an app that targets Android 6 or older to its manifest's as well, as Android 7 sends it --, and the Wi-Fi's
//     NETWORK_STATE_CHANGED_ACTION when the phone came onto Wi-Fi or left it (to a manifest's receivers below Android 8's
//     target); the sticky ones say what is there now (megler.Broadcasts);
//   - jobs that need a network wait for one that satisfies them (android.app.job.JobScheduler, told here).
// Where the shell says nothing -- the tests under qemu, a host that cannot tell -- the network is the one apps always had: the
// Internet over Wi-Fi, not metered.
//
// The log ("MeglerNet") says each change and who was told of it, and the first registrations of callbacks with who made them.
package megler;

import android.content.Intent;
import android.net.ConnectivityManager;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.NetworkInfo;
import android.net.NetworkRequest;
import android.os.Handler;
import java.util.ArrayList;

public final class Connectivity {
    /** How far a network reaches: megler.h's MEGLER_NETWORK_NONE to _INTERNET, Windows' NetworkConnectivityLevel. */
    public static final int NONE = 0, LOCAL = 1, CONSTRAINED = 2, INTERNET = 3;
    /** What it goes over: MEGLER_NETWORK_WIFI, _CELLULAR, _ETHERNET. */
    public static final int WIFI = 0, CELLULAR = 1, ETHERNET = 2;
    /** What a callback follows, as Android's NetworkRequest.Type: every network that satisfies its request, the default network, the best one for a request (requestNetwork), the best one listened for. */
    public static final int LISTEN = 0, TRACK_DEFAULT = 1, REQUEST = 2, LISTEN_FOR_BEST = 3;
    private static final String TAG = "MeglerNet";
    private static final int MAX_SAID = 20;
    private static int sSaid;

    private Connectivity() {}

    /** The network at one moment, as Native.network gives it. */
    public static final class State {
        public final int access, transport, netId;
        public final boolean metered, roaming;

        State(int[] v) {
            boolean ok = v != null && v.length >= 5;
            access = ok ? v[0] : INTERNET;
            transport = ok ? v[1] : WIFI;
            metered = ok && v[2] != 0;
            roaming = ok && v[3] != 0;
            netId = ok ? v[4] : 100;
        }

        public boolean connected() { return access != NONE; }
        /** Connected, over Wi-Fi. */
        public boolean wifi() { return connected() && transport == WIFI; }
        /** Android's legacy type of the network (or of the one that went): TYPE_WIFI, TYPE_MOBILE or TYPE_ETHERNET. */
        public int type() { return transport == CELLULAR ? ConnectivityManager.TYPE_MOBILE : transport == ETHERNET ? ConnectivityManager.TYPE_ETHERNET : ConnectivityManager.TYPE_WIFI; }
        /** The network; null with none. */
        public Network network() { return connected() ? new Network(netId) : null; }
        /** Whether `n` is this network, which is there. */
        public boolean is(Network n) { return n != null && connected() && n.getNetId() == netId; }

        /** Its capabilities, as Android gives a phone's network of the kind; null with none. */
        public NetworkCapabilities capabilities() {
            if (!connected()) return null;
            NetworkCapabilities c = new NetworkCapabilities();   /* NOT_RESTRICTED, TRUSTED, NOT_VPN */
            c.addCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET).addCapability(NetworkCapabilities.NET_CAPABILITY_FOREGROUND)
             .addCapability(NetworkCapabilities.NET_CAPABILITY_NOT_CONGESTED).addCapability(NetworkCapabilities.NET_CAPABILITY_NOT_SUSPENDED)
             .addCapability(NetworkCapabilities.NET_CAPABILITY_NOT_VCN_MANAGED);
            if (access == INTERNET) c.addCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED);
            if (access == CONSTRAINED) c.addCapability(NetworkCapabilities.NET_CAPABILITY_CAPTIVE_PORTAL);
            if (!metered) c.addCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED);
            if (!roaming) c.addCapability(NetworkCapabilities.NET_CAPABILITY_NOT_ROAMING);
            if (transport == CELLULAR) {
                /* (Android's own estimate of an LTE network's, carrier configuration's default) */
                c.addTransportType(NetworkCapabilities.TRANSPORT_CELLULAR).setLinkDownstreamBandwidthKbps(30000).setLinkUpstreamBandwidthKbps(15000);
            } else if (transport == ETHERNET) {
                c.addTransportType(NetworkCapabilities.TRANSPORT_ETHERNET).setLinkDownstreamBandwidthKbps(100000).setLinkUpstreamBandwidthKbps(100000);
            } else {
                c.addTransportType(NetworkCapabilities.TRANSPORT_WIFI).setLinkDownstreamBandwidthKbps(100000).setLinkUpstreamBandwidthKbps(50000).setSignalStrength(-50);
            }
            return c;
        }

        /**
         * Its LinkProperties, as Android's of a phone's network of the kind; null with none: the host's interface for the kind --
         * Megler's names, those java.net.NetworkInterface and the netlink answers give (wlan0, eth0, rmnet0: mg_netdb.c) --, else
         * the first other one up with an IPv4 address; its addresses with their prefixes, a route to each one's subnet and the
         * default routes; its MTU; the phone's name servers (Native.dnsServers). WebRTC binds only the addresses these give, and
         * matches the interface by name against the netlink's list (issue #86).
         */
        public LinkProperties linkProperties() {
            if (!connected()) return null;
            LinkProperties p = new LinkProperties();
            String kind = transport == CELLULAR ? "rmnet" : transport == ETHERNET ? "eth" : "wlan";
            java.net.NetworkInterface chosen = null, other = null;
            try {
                java.util.Enumeration<java.net.NetworkInterface> all = java.net.NetworkInterface.getNetworkInterfaces();
                while (all != null && all.hasMoreElements()) {
                    java.net.NetworkInterface ni = all.nextElement();
                    if (ni.isLoopback() || !ni.isUp()) continue;
                    boolean v4 = false;
                    for (java.net.InterfaceAddress a : ni.getInterfaceAddresses()) v4 |= a.getAddress() instanceof java.net.Inet4Address;
                    if (!v4) continue;
                    if (chosen == null && ni.getName().startsWith(kind)) chosen = ni;
                    if (other == null) other = ni;
                }
            } catch (java.net.SocketException | RuntimeException e) {
                android.util.Log.w(TAG, "the network's interfaces could not be listed: " + e);
            }
            java.net.NetworkInterface ni = chosen != null ? chosen : other;
            if (ni != null) {
                String name = ni.getName();
                p.setInterfaceName(name);
                boolean v4 = false, v6 = false;
                for (java.net.InterfaceAddress a : ni.getInterfaceAddresses()) {
                    java.net.InetAddress at = a.getAddress();
                    int length = a.getNetworkPrefixLength();
                    if (at == null || length < 0 || length > (at instanceof java.net.Inet4Address ? 32 : 128)) continue;
                    try {
                        p.addLinkAddress(new android.net.LinkAddress(at, length));
                        p.addRoute(new android.net.RouteInfo(new android.net.IpPrefix(at, length), null, name));
                    } catch (IllegalArgumentException e) { continue; }
                    if (at instanceof java.net.Inet4Address) v4 = true;
                    else if (!at.isLinkLocalAddress()) v6 = true;
                }
                if (v4) p.addRoute(new android.net.RouteInfo(new android.net.IpPrefix(new byte[4], 0), null, name));
                if (v6) p.addRoute(new android.net.RouteInfo(new android.net.IpPrefix(new byte[16], 0), null, name));
                try { int mtu = ni.getMTU(); if (mtu > 0) p.setMtu(mtu); } catch (java.net.SocketException e) { }
            } else {
                p.setInterfaceName(kind + "0");
            }
            String[] servers = null;
            try { servers = Native.dnsServers(); } catch (Throwable t) { }
            if (servers != null)
                for (String s : servers) {
                    // (A literal address: no lookup is made for it.)
                    try { p.addDnsServer(java.net.InetAddress.getByName(s)); } catch (java.net.UnknownHostException e) { }
                }
            return p;
        }

        /** Its NetworkInfo, connected; null with none. */
        public NetworkInfo info() { return connected() ? Connectivity.info(type(), true, roaming) : null; }

        boolean sameAs(State o) {
            return o != null && o.access == access && o.transport == transport && o.metered == metered && o.roaming == roaming && o.netId == netId;
        }

        @Override public String toString() {
            String over = transport == CELLULAR ? "cellular" : transport == ETHERNET ? "Ethernet" : "Wi-Fi";
            if (!connected()) return "no network (the " + over + " one, netId " + netId + ", gone)";
            String reach = access == INTERNET ? "the Internet" : access == CONSTRAINED ? "a captive portal" : "the local network alone";
            return "netId " + netId + ", " + over + ", " + reach + (metered ? ", metered" : "") + (roaming ? ", roaming" : "");
        }
    }

    /** The network now (the core's: any thread). */
    public static State now() {
        int[] v = null;
        try { v = Native.network(); } catch (Throwable t) { }
        return new State(v);
    }

    /** A NetworkInfo of that type as Android 9's gives one, connected or not; a mobile one says the SIM's network type. */
    static NetworkInfo info(int type, boolean connected, boolean roaming) {
        int subtype = 0;
        if (type == ConnectivityManager.TYPE_MOBILE && connected) {
            try { subtype = Integer.parseInt(Native.cellular().split("\t", -1)[3]); } catch (Throwable t) { }
        }
        String name = type == ConnectivityManager.TYPE_MOBILE ? "MOBILE" : type == ConnectivityManager.TYPE_ETHERNET ? "ETHERNET" : "WIFI";
        NetworkInfo n = new NetworkInfo(type, subtype, name, type == ConnectivityManager.TYPE_MOBILE && connected ? subtypeName(subtype) : "");
        n.setDetailedState(connected ? NetworkInfo.DetailedState.CONNECTED : NetworkInfo.DetailedState.DISCONNECTED, null, null);
        n.setIsAvailable(true);
        n.setRoaming(connected && roaming);
        return n;
    }

    /** TelephonyManager's name of a network type, as Android's NetworkInfo of a mobile network has it. */
    private static String subtypeName(int t) {
        switch (t) {
            case 1: return "GPRS"; case 2: return "EDGE"; case 3: return "UMTS"; case 8: return "HSDPA"; case 9: return "HSUPA"; case 10: return "HSPA";
            case 13: return "LTE"; case 15: return "HSPAP"; case 20: return "NR"; default: return "UNKNOWN";
        }
    }

    /**
     * ConnectivityManager.getNetworkInfo(type), as Android 9 answers on a phone: the network of that type, connected, where it is
     * the one there is; else, for Wi-Fi and the mobile network, which a phone always has, one of that type not connected; for
     * Ethernet, which a phone has not, null, as for any other type.
     */
    public static NetworkInfo infoOfType(int type) {
        State s = now();
        if (s.connected() && s.type() == type) return s.info();
        if (type == ConnectivityManager.TYPE_WIFI || type == ConnectivityManager.TYPE_MOBILE) return info(type, false, false);
        return null;
    }

    /** CONNECTIVITY_ACTION as Android sends it for the network now: its NetworkInfo; with none, the one that went, disconnected, and no connectivity. */
    public static Intent intent() { return intent(now()); }

    private static Intent intent(State s) {
        NetworkInfo info = s.connected() ? s.info() : info(s.type(), false, false);
        Intent b = new Intent(ConnectivityManager.CONNECTIVITY_ACTION);
        b.putExtra(ConnectivityManager.EXTRA_NETWORK_INFO, info);
        b.putExtra(ConnectivityManager.EXTRA_NETWORK_TYPE, info.getType());
        if (!s.connected()) b.putExtra(ConnectivityManager.EXTRA_NO_CONNECTIVITY, true);
        b.putExtra(ConnectivityManager.EXTRA_INET_CONDITION, s.access == INTERNET ? 100 : 0);
        return b;
    }

    // ---- the callbacks

    /** A callback registered: what it follows, where it hears, and the network it was last told of (null: none, or lost). */
    private static final class Registration {
        final ConnectivityManager.NetworkCallback callback;
        final NetworkRequest request;
        final int kind;
        final Handler handler;
        State told;
        Runnable timeout;

        Registration(ConnectivityManager.NetworkCallback callback, NetworkRequest request, int kind, Handler handler) {
            this.callback = callback;
            this.request = request;
            this.kind = kind;
            this.handler = handler;
        }
    }

    private static final ArrayList<Registration> sRegistrations = new ArrayList<>();
    private static Handler sThread;

    /**
     * As Android: callbacks come on the connectivity thread unless the app gives a handler (the main thread may be busy for a
     * long while at start-up, and WorkManager gives up on a constraint whose callback is a second late).
     */
    public static synchronized Handler connectivityThread() {
        if (sThread == null) {
            android.os.HandlerThread t = new android.os.HandlerThread("ConnectivityThread");
            t.start();
            sThread = new Handler(t.getLooper());
        }
        return sThread;
    }

    /** Whether the callback follows `s`: a network there, and one its request asks for (the default network: any). */
    private static boolean satisfies(Registration g, State s) {
        if (!s.connected()) return false;
        return g.request == null || g.kind == TRACK_DEFAULT || g.request.canBeSatisfiedBy(s.capabilities());
    }

    private static boolean registered(Registration g) {
        synchronized (sRegistrations) { return sRegistrations.contains(g); }
    }

    /**
     * A callback registered (ConnectivityManager's register* and requestNetwork): told of the network now if it follows it, and
     * of every change from now on. `timeoutMs` > 0: a request with no network to satisfy it is unavailable when it passes.
     */
    public static void register(NetworkRequest request, ConnectivityManager.NetworkCallback callback, Handler handler, int kind, int timeoutMs) {
        if (callback == null) throw new IllegalArgumentException("null NetworkCallback");
        final Registration g = new Registration(callback, request, kind, handler != null ? handler : connectivityThread());
        State now = now();
        String said;
        synchronized (sRegistrations) {
            /* Registered again: the registration before is given up (Android refuses the second, "NetworkCallback was already registered"). */
            for (int i = sRegistrations.size() - 1; i >= 0; i--) {
                Registration old = sRegistrations.get(i);
                if (old.callback != callback) continue;
                if (old.timeout != null) old.handler.removeCallbacks(old.timeout);
                sRegistrations.remove(i);
            }
            if (satisfies(g, now)) {
                sRegistrations.add(g);
                g.told = now;
                postAvailable(g, now);
                said = "told it is available";
            } else if (kind == REQUEST && now.connected()) {
                /* The network there is does not satisfy it, and Megler brings up no other: unavailable, as before. */
                g.handler.post(callback::onUnavailable);
                said = "unavailable: the network there is does not satisfy it";
            } else {
                sRegistrations.add(g);
                if (kind == REQUEST && timeoutMs > 0) {
                    g.timeout = () -> timedOut(g);
                    g.handler.postDelayed(g.timeout, timeoutMs);
                }
                said = "waits for a network that satisfies it";
            }
        }
        if (sSaid < MAX_SAID) {
            sSaid++;
            android.util.Log.i(TAG, (kind == TRACK_DEFAULT ? "default network" : kind == REQUEST ? "request" : kind == LISTEN_FOR_BEST ? "best network" : "network")
                               + " callback " + callback.getClass().getName() + (request != null && kind != TRACK_DEFAULT ? " " + request : "") + " registered, " + now + ": " + said);
        }
    }

    /** A request's timeout passed with no network to satisfy it: unavailable, and no longer registered (on its handler's thread). */
    private static void timedOut(Registration g) {
        synchronized (sRegistrations) {
            if (!sRegistrations.contains(g) || g.told != null) return;
            sRegistrations.remove(g);
        }
        g.callback.onUnavailable();
    }

    /** ConnectivityManager.unregisterNetworkCallback: told nothing more, and what was on its way to it is dropped. */
    public static void unregister(ConnectivityManager.NetworkCallback callback) {
        synchronized (sRegistrations) {
            for (int i = sRegistrations.size() - 1; i >= 0; i--) {
                Registration g = sRegistrations.get(i);
                if (g.callback != callback) continue;
                if (g.timeout != null) g.handler.removeCallbacks(g.timeout);
                sRegistrations.remove(i);
            }
        }
    }

    /* Each under sRegistrations' lock, so that what one callback is told comes in the order it was decided. */
    private static void postAvailable(final Registration g, State s) {
        final Network n = s.network();
        final NetworkCapabilities c = s.capabilities();
        final LinkProperties p = s.linkProperties();
        g.handler.post(() -> {
            if (!registered(g)) return;
            g.callback.onAvailable(n);
            g.callback.onCapabilitiesChanged(n, c);
            g.callback.onLinkPropertiesChanged(n, p);
            g.callback.onBlockedStatusChanged(n, false);
        });
    }

    private static void postCapabilities(final Registration g, State s) {
        final Network n = s.network();
        final NetworkCapabilities c = s.capabilities();
        g.handler.post(() -> { if (registered(g)) g.callback.onCapabilitiesChanged(n, c); });
    }

    private static void postLost(final Registration g, State s) {
        final Network n = new Network(s.netId);
        g.handler.post(() -> { if (registered(g)) g.callback.onLost(n); });
    }

    /**
     * The core's network became another (the Java driver, on the main thread: mg_java.c's network_news); `before` is the one the
     * app was told of last, as Native.network gives one. Each callback is told what changed for it, CONNECTIVITY_ACTION is sent
     * where a network came, went or another took its place, and the jobs that wait for a network are looked at again.
     */
    public static void changed(int[] before) {
        State was = new State(before), now = now();
        int available = 0, lost = 0, capabilities = 0;
        synchronized (sRegistrations) {
            for (Registration g : new ArrayList<>(sRegistrations)) {
                State told = g.told;
                if (!satisfies(g, now)) {
                    if (told == null) continue;
                    g.told = null;
                    postLost(g, told);
                    lost++;
                } else if (told == null || told.netId != now.netId) {
                    /* Another network: one that follows every network hears the old one go; the default's and a request's, that another took its place. */
                    if (told != null && g.kind == LISTEN) { postLost(g, told); lost++; }
                    g.told = now;
                    if (g.timeout != null) { g.handler.removeCallbacks(g.timeout); g.timeout = null; }
                    postAvailable(g, now);
                    available++;
                } else if (!told.sameAs(now)) {
                    g.told = now;
                    postCapabilities(g, now);
                    capabilities++;
                }
            }
        }
        boolean sent = broadcast(was, now);
        android.util.Log.i(TAG, "the network is now " + now + " (it was " + was + "): " + available + " callback(s) told it is available, " + lost + " that one was lost, "
                           + capabilities + " its capabilities" + (sent ? "; CONNECTIVITY_ACTION sent" : ""));
        try { android.app.job.JobScheduler.Impl.networkChanged(); } catch (Throwable t) { android.util.Log.w(TAG, "the jobs that wait for a network were not looked at again", t); }
    }

    /** CONNECTIVITY_ACTION (and the Wi-Fi's NETWORK_STATE_CHANGED_ACTION) for the change from `was` to `now`; whether one was sent. */
    private static boolean broadcast(State was, State now) {
        boolean sent = false;
        if (!(was.connected() && now.connected() && was.netId == now.netId)) {
            if (was.connected()) {
                /* The network that went, disconnected; and when no other took its place, no connectivity. */
                Intent gone = intent(new State(new int[] { NONE, was.transport, was.metered ? 1 : 0, was.roaming ? 1 : 0, was.netId }));
                if (now.connected()) {
                    gone.removeExtra(ConnectivityManager.EXTRA_NO_CONNECTIVITY);
                    gone.putExtra(ConnectivityManager.EXTRA_OTHER_NETWORK_INFO, now.info());
                    gone.putExtra(ConnectivityManager.EXTRA_IS_FAILOVER, true);
                }
                Broadcasts.sendSystem(gone, 24);
                sent = true;
            }
            if (now.connected()) {
                Broadcasts.sendSystem(intent(now), 24);
                sent = true;
            }
        }
        if (was.wifi() != now.wifi()) {
            Intent w = new Intent(android.net.wifi.WifiManager.NETWORK_STATE_CHANGED_ACTION);
            w.putExtra(android.net.wifi.WifiManager.EXTRA_NETWORK_INFO, info(ConnectivityManager.TYPE_WIFI, now.wifi(), false));
            Broadcasts.sendSystem(w, 26);
        }
        return sent;
    }
}
