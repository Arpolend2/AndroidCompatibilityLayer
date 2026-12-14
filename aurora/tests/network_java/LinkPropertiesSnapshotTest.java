import android.net.ConnectivityManager;
import android.net.LinkProperties;
import android.net.Network;
import android.net.RouteInfo;
import megler.NetworkNative;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;

public final class LinkPropertiesSnapshotTest {
    private static void check(boolean value, String detail) {
        if (!value) throw new AssertionError(detail);
    }

    public static void main(String[] args) throws Exception {
        NetworkNative.publish(2 | 4 | 32, 100);
        ConnectivityManager manager = new ConnectivityManager();
        Network active = manager.getActiveNetwork();
        LinkedBlockingQueue<LinkProperties> changes = new LinkedBlockingQueue<>();
        ConnectivityManager.NetworkCallback callback = new ConnectivityManager.NetworkCallback() {
            public void onLinkPropertiesChanged(Network n, LinkProperties p) {
                check(active.equals(n), "Link properties for a different network");
                changes.add(p);
            }
        };
        manager.registerDefaultNetworkCallback(callback);
        LinkProperties unknown = changes.poll(3, TimeUnit.SECONDS);
        check(unknown != null && unknown.getInterfaceName() == null && unknown.getMtu() == 0
                && unknown.getRoutes().isEmpty(), "Unknown link was presented as known");

        NetworkNative.link = new String[] {"wlan1", "1372", null, null, "192.0.2.42/24", "2001:db8::2/64",
                "192.0.2.53", "2001:4860:4860::8888"};
        LinkProperties published = changes.poll(3, TimeUnit.SECONDS);
        check(published != null && "wlan1".equals(published.getInterfaceName()) && published.getMtu() == 1372,
                "Interface or MTU missing");
        check(published.getDnsServers().size() == 2 && published.hasIpv4DnsServer() && published.hasIpv6DnsServer(),
                "Per-network DNS servers were not published");
        check(published.getLinkAddresses().size() == 2 && published.hasIpv4Address()
                && published.hasGlobalIpv6Address(), "Address families missing");
        check(!published.isProvisioned(), "Directly connected routes were treated as internet provisioning");
        check(published.isReachable(java.net.InetAddress.getByName("192.0.2.99"))
                && !published.isReachable(java.net.InetAddress.getByName("198.51.100.10")),
                "Reachability ignored directly connected prefixes or invented a default route");
        LinkProperties unreachable = new LinkProperties();
        unreachable.addRoute(new RouteInfo(new android.net.IpPrefix("203.0.113.0/24"),
                RouteInfo.RTN_UNREACHABLE));
        check(!unreachable.isReachable(java.net.InetAddress.getByName("203.0.113.7")),
                "Unreachable route was treated as reachable");
        LinkProperties routeFlags = new LinkProperties();
        routeFlags.addRoute(new RouteInfo(new android.net.IpPrefix("0.0.0.0/0"), RouteInfo.RTN_UNREACHABLE));
        routeFlags.addRoute(new RouteInfo(new android.net.IpPrefix("::/0"), RouteInfo.RTN_THROW));
        check(routeFlags.hasIpv4UnreachableDefaultRoute() && routeFlags.hasExcludeRoute()
                && !routeFlags.hasIpv6UnreachableDefaultRoute(),
                "Unreachable and throw routes were not classified");
        LinkProperties unreachableIpv6 = new LinkProperties();
        unreachableIpv6.addRoute(new RouteInfo(new android.net.IpPrefix("::/0"), RouteInfo.RTN_UNREACHABLE));
        check(unreachableIpv6.hasIpv6UnreachableDefaultRoute(),
                "IPv6 unreachable default route was not classified");
        LinkProperties noSourceAddress = new LinkProperties();
        noSourceAddress.addRoute(new RouteInfo(new android.net.IpPrefix("0.0.0.0/0")));
        check(!noSourceAddress.isReachable(java.net.InetAddress.getByName("198.51.100.10")),
                "IPv4 route without an IPv4 source address was treated as reachable");
        LinkProperties identical = new LinkProperties(published);
        check(published.isIdenticalAddresses(identical) && published.isIdenticalRoutes(identical)
                && published.isIdenticalInterfaceName(identical) && published.isIdenticalMtu(identical),
                "Link identity comparisons disagree for a copy");
        identical.setMtu(1400);
        check(!published.isIdenticalMtu(identical), "MTU identity comparison missed a change");
        check(published.getRoutes().size() == 2 && !published.hasIpv4DefaultRoute() && !published.hasIpv6DefaultRoute(),
                "Expected only directly connected routes");
        for (RouteInfo route : published.getRoutes())
            check(!route.hasGateway() && "wlan1".equals(route.getInterface()), "Direct route has an invented gateway");
        published.clear();
        check(changes.poll(700, TimeUnit.MILLISECONDS) == null, "Mutating a callback value changed the stored link");
        check(manager.getLinkProperties(active).getMtu() == 1372, "Synchronous lookup disagrees with callback");

        NetworkNative.link = new String[] {"wlan1", "1372", null, null, "192.0.2.42/24", "2001:db8::2/64", "192.0.2.54"};
        LinkProperties dnsChanged = changes.poll(3, TimeUnit.SECONDS);
        check(dnsChanged != null && dnsChanged.getDnsServers().size() == 1
                && dnsChanged.getDnsServers().get(0).getHostAddress().equals("192.0.2.54"),
                "A DNS-only link change was not published");
        LinkProperties dnsCopy = new LinkProperties(dnsChanged);
        dnsCopy.clear();
        check(dnsChanged.getDnsServers().size() == 1, "Copy mutation changed the stored DNS servers");
        java.net.InetAddress extraDns = java.net.InetAddress.getByName("203.0.113.53");
        check(dnsChanged.addDnsServer(extraDns) && !dnsChanged.addDnsServer(extraDns),
                "DNS insertion did not preserve uniqueness");
        check(dnsChanged.removeDnsServer(extraDns), "DNS removal failed");
        dnsChanged.setDnsServers(java.util.Collections.singleton(extraDns));
        check(dnsChanged.getDnsServers().size() == 1 && dnsChanged.getDnsServers().contains(extraDns),
                "Setting DNS servers did not replace the list");

        NetworkNative.link = new String[] {"wlan1", "1372", "192.0.2.1", "fe80::1", "192.0.2.42/24", "2001:db8::2/64",
                "192.0.2.54"};
        LinkProperties routed = changes.poll(3, TimeUnit.SECONDS);
        check(routed != null && routed.hasIpv4DefaultRoute() && routed.hasIpv6DefaultRoute() &&
                routed.getRoutes().size() == 4, "Explicit default routes were not published");
        check(routed.isReachable(java.net.InetAddress.getByName("198.51.100.10")),
                "The explicit default route did not make an address reachable");
        check(routed.isIpv4Provisioned() && !routed.isIpv6Provisioned() && routed.isProvisioned(),
                "Provisioning did not require a default route and matching DNS family");
        check(LinkProperties.compareProvisioning(null, routed) == LinkProperties.ProvisioningChange.GAINED_PROVISIONING
                && LinkProperties.compareProvisioning(routed, null) == LinkProperties.ProvisioningChange.LOST_PROVISIONING,
                "Provisioning transitions did not reflect the available route and DNS");
        routed.setDnsServers(java.util.Collections.singleton(
                java.net.InetAddress.getByName("2001:4860:4860::8888")));
        check(!routed.isIpv4Provisioned() && routed.isIPv6Provisioned() && routed.isProvisioned(),
                "IPv6 provisioning did not use the global address, default route, and IPv6 DNS");
        android.os.Parcel parcel = android.os.Parcel.obtain();
        routed.writeToParcel(parcel, 0);
        parcel.writeInt(1234);
        parcel.setDataPosition(0);
        LinkProperties restored = LinkProperties.CREATOR.createFromParcel(parcel);
        check(restored.isIdenticalInterfaceName(routed) && restored.isIdenticalMtu(routed)
                && restored.getLinkAddresses().equals(routed.getLinkAddresses())
                && restored.getRoutes().equals(routed.getRoutes()) && restored.isIdenticalDnses(routed)
                && parcel.readInt() == 1234, "Parcel round-trip lost or overread the link snapshot");
        parcel.recycle();

        NetworkNative.link = null;
        LinkProperties withdrawn = changes.poll(3, TimeUnit.SECONDS);
        check(withdrawn != null && withdrawn.getInterfaceName() == null && withdrawn.getRoutes().isEmpty(),
                "An ambiguous default retained stale interface details");
        manager.unregisterNetworkCallback(callback);
    }
}
