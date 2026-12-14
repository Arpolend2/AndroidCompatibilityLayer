// Overlay of core/framework/src/android/net/LinkProperties.java (tools/build-framework.sh).
// The Aurora host identifies the default interface; the core uses the same
// guest names and addresses here as it does for getifaddrs and netlink.
// For a known Aurora interface DNS comes from the same host snapshot.
package android.net;
public final class LinkProperties implements android.os.Parcelable {
    private String interfaceName;
    private int mtu;
    private final java.util.ArrayList<LinkAddress> addresses = new java.util.ArrayList<>();
    private final java.util.ArrayList<RouteInfo> routes = new java.util.ArrayList<>();
    private java.util.ArrayList<java.net.InetAddress> dnsServers;
    private static final java.util.concurrent.atomic.AtomicBoolean sReportedLink = new java.util.concurrent.atomic.AtomicBoolean();

    static LinkProperties forNetwork(long snapshot) {
        LinkProperties properties = new LinkProperties();
        if (((int) snapshot & 3) == 3) {
            properties.interfaceName = "en0";
            properties.mtu = 1500;
        } else {
            String[] link = megler.NetworkNative.linkInfo((int) (snapshot >>> 32));
            if (link != null) {
                properties.interfaceName = link[0];
                properties.mtu = Integer.parseInt(link[1]);
                properties.dnsServers = new java.util.ArrayList<>();
                if (link[2] != null) properties.addRoute(new RouteInfo(new IpPrefix("0.0.0.0/0"),
                        IpPrefix.parseAddress(link[2] + "/0"), properties.interfaceName));
                if (link[3] != null) properties.addRoute(new RouteInfo(new IpPrefix("::/0"),
                        IpPrefix.parseAddress(link[3] + "/0"), properties.interfaceName));
                for (int i = 4; i < link.length; i++) {
                    String value = link[i];
                    if (value == null || value.isEmpty()) continue;
                    if (value.indexOf('/') >= 0) properties.addLinkAddress(new LinkAddress(value));
                    else {
                        try { properties.addDnsServer(java.net.InetAddress.getByName(value)); }
                        catch (java.net.UnknownHostException e) {
                            android.util.Log.w("Megler", "ACL network: invalid address in active DNS snapshot");
                        }
                    }
                }
                properties.ensureDirectlyConnectedRoutes();
                if (sReportedLink.compareAndSet(false, true))
                    android.util.Log.i("Megler", "ACL network: reported active interface addresses and MTU");
            }
        }
        return properties;
    }
    boolean hasSameLink(LinkProperties other) {
        return other != null && mtu == other.mtu && java.util.Objects.equals(interfaceName, other.interfaceName)
                && addresses.size() == other.addresses.size() && addresses.containsAll(other.addresses)
                && routes.size() == other.routes.size() && routes.containsAll(other.routes)
                && java.util.Objects.equals(dnsServers, other.dnsServers);
    }
    public String getInterfaceName() { return interfaceName; }
    public java.util.List<java.net.InetAddress> getDnsServers() {
        if (dnsServers != null) return new java.util.ArrayList<>(dnsServers);
        return parseDnsServers(megler.Native.dnsServers());
    }
    private static java.util.ArrayList<java.net.InetAddress> parseDnsServers(String[] servers) {
        java.util.ArrayList<java.net.InetAddress> list = new java.util.ArrayList<>();
        if (servers != null)
            for (String s : servers) {
                // (A literal address: no lookup is made for it.)
                try { list.add(java.net.InetAddress.getByName(s)); } catch (java.net.UnknownHostException e) {}
            }
        return list;
    }
    private boolean hasDnsServer(Class<?> kind) { for (java.net.InetAddress a : getDnsServers()) if (kind.isInstance(a)) return true; return false; }
    public String getDomains() { return null; }
    public java.util.List<LinkAddress> getLinkAddresses() { return java.util.Collections.unmodifiableList(new java.util.ArrayList<>(addresses)); }
    public boolean isPrivateDnsActive() { return false; } public String getPrivateDnsServerName() { return null; }
    public ProxyInfo getHttpProxy() { return null; } public int getMtu() { return mtu; }
    public int describeContents() { return 0; }
    @Override public void writeToParcel(android.os.Parcel out, int flags) {
        out.writeString(interfaceName);
        out.writeInt(mtu);
        out.writeInt(addresses.size());
        for (LinkAddress address : addresses) address.writeToParcel(out, flags);
        out.writeInt(routes.size());
        for (RouteInfo route : routes) route.writeToParcel(out, flags);
        out.writeInt(dnsServers == null ? -1 : dnsServers.size());
        if (dnsServers != null) for (java.net.InetAddress server : dnsServers) {
            out.writeByteArray(server.getAddress());
            out.writeInt(server instanceof java.net.Inet6Address ? ((java.net.Inet6Address) server).getScopeId() : 0);
        }
    }
    public static final android.os.Parcelable.Creator<LinkProperties> CREATOR =
            new android.os.Parcelable.Creator<LinkProperties>() {
        @Override public LinkProperties createFromParcel(android.os.Parcel in) {
            LinkProperties result = new LinkProperties();
            result.interfaceName = in.readString();
            result.mtu = in.readInt();
            for (int n = readCount(in, false); n > 0; n--) result.addLinkAddress(LinkAddress.CREATOR.createFromParcel(in));
            for (int n = readCount(in, false); n > 0; n--) result.addRoute(RouteInfo.CREATOR.createFromParcel(in));
            int dnsCount = readCount(in, true);
            if (dnsCount >= 0) {
                result.dnsServers = new java.util.ArrayList<>();
                for (int i = 0; i < dnsCount; i++) {
                    byte[] address = in.createByteArray();
                    if (address == null || (address.length != 4 && address.length != 16) || in.dataAvail() < 4)
                        throw new android.os.BadParcelableException("Invalid DNS address");
                    int scope = in.readInt();
                    try {
                        result.addDnsServer(address.length == 16 ? java.net.Inet6Address.getByAddress(null, address, scope)
                                : java.net.InetAddress.getByAddress(address));
                    } catch (java.net.UnknownHostException e) {
                        throw new android.os.BadParcelableException("Invalid DNS address");
                    }
                }
            }
            return result;
        }
        @Override public LinkProperties[] newArray(int size) { return new LinkProperties[size]; }
    };
    private static int readCount(android.os.Parcel in, boolean nullable) {
        if (in.dataAvail() < 4) throw new android.os.BadParcelableException("Missing link list size");
        int count = in.readInt();
        if (count < (nullable ? -1 : 0) || count > in.dataAvail() / 4)
            throw new android.os.BadParcelableException("Invalid link list size");
        return count;
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public LinkProperties() {}
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public LinkProperties(android.net.LinkProperties p0) { this(p0, false); }
    public LinkProperties(android.net.LinkProperties p0, boolean p1) {
        if (p0 != null) {
            interfaceName = p0.interfaceName;
            mtu = p0.mtu;
            addresses.addAll(p0.addresses);
            routes.addAll(p0.routes);
            dnsServers = p0.dnsServers == null ? null : new java.util.ArrayList<>(p0.dnsServers);
        }
    }
    public static ProvisioningChange compareProvisioning(LinkProperties before, LinkProperties after) {
        boolean was = before != null && before.isProvisioned();
        boolean now = after != null && after.isProvisioned();
        if (was) return now ? ProvisioningChange.STILL_PROVISIONED : ProvisioningChange.LOST_PROVISIONING;
        return now ? ProvisioningChange.GAINED_PROVISIONING : ProvisioningChange.STILL_NOT_PROVISIONED;
    }
    public static boolean isValidMtu(int p0, boolean p1) { return false; }
    public boolean addDnsServer(java.net.InetAddress p0) {
        if (p0 == null) return false;
        if (dnsServers == null) dnsServers = new java.util.ArrayList<>(getDnsServers());
        if (dnsServers.contains(p0)) return false;
        dnsServers.add(p0);
        return true;
    }
    public boolean addLinkAddress(android.net.LinkAddress p0) {
        if (p0 == null || p0.getAddress() == null) return false;
        for (int i = 0; i < addresses.size(); i++) {
            LinkAddress old = addresses.get(i);
            if (!old.isSameAddressAs(p0)) continue;
            if (old.equals(p0)) return false;
            addresses.set(i, p0);
            return true;
        }
        addresses.add(p0);
        return true;
    }
    public boolean addPcscfServer(java.net.InetAddress p0) { return false; }
    public boolean addRoute(android.net.RouteInfo p0) {
        if (p0 == null) return false;
        if (p0.getInterface() != null && !p0.getInterface().equals(interfaceName))
            throw new IllegalArgumentException("Route belongs to a different interface");
        RouteInfo route = routeWithInterface(p0);
        for (int i = 0; i < routes.size(); i++) {
            RouteInfo old = routes.get(i);
            if (!old.getRouteKey().equals(route.getRouteKey())) continue;
            if (old.equals(route)) return false;
            routes.set(i, route);
            return true;
        }
        routes.add(route);
        return true;
    }
    private RouteInfo routeWithInterface(RouteInfo route) {
        if (java.util.Objects.equals(route.getInterface(), interfaceName)) return route;
        return new RouteInfo(route.getDestination(), route.getGateway(), interfaceName, route.getType(), route.getMtu());
    }
    public boolean addStackedLink(android.net.LinkProperties p0) { return false; }
    public boolean addValidatedPrivateDnsServer(java.net.InetAddress p0) { return false; }
    public void clear() {
        interfaceName = null;
        mtu = 0;
        addresses.clear();
        routes.clear();
        dnsServers = null;
        meglerFill = null;
    }
    public void ensureDirectlyConnectedRoutes() {
        for (LinkAddress address : addresses) {
            if (address.getPrefixLength() == 0) continue;
            addRoute(new RouteInfo(address, null, interfaceName));
        }
    }
    public java.util.List<java.net.InetAddress> getAddresses() {
        java.util.ArrayList<java.net.InetAddress> list = new java.util.ArrayList<>();
        for (LinkAddress address : addresses) list.add(address.getAddress());
        return java.util.Collections.unmodifiableList(list);
    }
    public java.util.List<java.net.InetAddress> getAllAddresses() { return getAddresses(); }
    public java.util.List<String> getAllInterfaceNames() {
        return interfaceName == null ? java.util.Collections.emptyList() : java.util.Collections.singletonList(interfaceName);
    }
    public java.util.List<LinkAddress> getAllLinkAddresses() { return getLinkAddresses(); }
    public java.util.List<RouteInfo> getAllRoutes() { return getRoutes(); }
    public android.net.Uri getCaptivePortalApiUrl() { return (android.net.Uri) megler.Fill.get(meglerFill, "CaptivePortalApiUrl"); }
    public java.net.Inet4Address getDhcpServerAddress() { return (java.net.Inet4Address) megler.Fill.get(meglerFill, "DhcpServerAddress"); }
    public android.net.IpPrefix getNat64Prefix() { return (android.net.IpPrefix) megler.Fill.get(meglerFill, "Nat64Prefix"); }
    public java.util.List getPcscfServers() { return (megler.Fill.get(meglerFill, "PcscfServers") != null ? (java.util.List) megler.Fill.get(meglerFill, "PcscfServers") : new java.util.ArrayList()); }
    public java.util.List<RouteInfo> getRoutes() { return java.util.Collections.unmodifiableList(new java.util.ArrayList<>(routes)); }
    public java.util.List getStackedLinks() { return new java.util.ArrayList(); }
    public java.lang.String getTcpBufferSizes() { return (java.lang.String) megler.Fill.get(meglerFill, "TcpBufferSizes"); }
    public java.util.List getValidatedPrivateDnsServers() { return (megler.Fill.get(meglerFill, "ValidatedPrivateDnsServers") != null ? (java.util.List) megler.Fill.get(meglerFill, "ValidatedPrivateDnsServers") : new java.util.ArrayList()); }
    public boolean hasExcludeRoute() {
        for (RouteInfo route : routes) if (route.getType() == RouteInfo.RTN_THROW) return true;
        return false;
    }
    public boolean hasGlobalIPv6Address() { return hasGlobalIpv6Address(); }
    public boolean hasGlobalIpv6Address() {
        for (LinkAddress address : addresses) if (address.isIpv6() && address.isGlobalPreferred()) return true;
        return false;
    }
    public boolean hasIPv4Address() { return hasIpv4Address(); }
    public boolean hasIPv4DefaultRoute() { return hasIpv4DefaultRoute(); }
    public boolean hasIPv4DnsServer() { return hasDnsServer(java.net.Inet4Address.class); }
    public boolean hasIPv6DefaultRoute() { return hasIpv6DefaultRoute(); }
    public boolean hasIPv6DnsServer() { return hasDnsServer(java.net.Inet6Address.class); }
    public boolean hasIpv4Address() {
        for (LinkAddress address : addresses) if (address.isIpv4()) return true;
        return false;
    }
    public boolean hasIpv4DefaultRoute() {
        for (RouteInfo route : routes) if (route.isIPv4Default()) return true;
        return false;
    }
    public boolean hasIpv4DnsServer() { return hasDnsServer(java.net.Inet4Address.class); }
    public boolean hasIpv4PcscfServer() { return false; }
    public boolean hasIpv4UnreachableDefaultRoute() {
        for (RouteInfo route : routes) if (route.isIPv4UnreachableDefault()) return true;
        return false;
    }
    public boolean hasIpv6DefaultRoute() {
        for (RouteInfo route : routes) if (route.isIPv6Default()) return true;
        return false;
    }
    public boolean hasIpv6DnsServer() { return hasDnsServer(java.net.Inet6Address.class); }
    public boolean hasIpv6PcscfServer() { return false; }
    public boolean hasIpv6UnreachableDefaultRoute() {
        for (RouteInfo route : routes) if (route.isIPv6UnreachableDefault()) return true;
        return false;
    }
    public boolean isIPv6Provisioned() { return isIpv6Provisioned(); }
    public boolean isIdenticalAddresses(android.net.LinkProperties p0) {
        return p0 != null && addresses.size() == p0.addresses.size() && getAddresses().containsAll(p0.getAddresses());
    }
    public boolean isIdenticalCaptivePortalApiUrl(android.net.LinkProperties p0) { return false; }
    public boolean isIdenticalCaptivePortalData(android.net.LinkProperties p0) { return false; }
    public boolean isIdenticalDhcpServerAddress(android.net.LinkProperties p0) { return false; }
    public boolean isIdenticalDnses(android.net.LinkProperties p0) {
        return p0 != null && getDnsServers().equals(p0.getDnsServers());
    }
    public boolean isIdenticalHttpProxy(android.net.LinkProperties p0) { return false; }
    public boolean isIdenticalInterfaceName(android.net.LinkProperties p0) {
        return p0 != null && java.util.Objects.equals(interfaceName, p0.interfaceName);
    }
    public boolean isIdenticalMtu(android.net.LinkProperties p0) { return p0 != null && mtu == p0.mtu; }
    public boolean isIdenticalNat64Prefix(android.net.LinkProperties p0) { return false; }
    public boolean isIdenticalPcscfs(android.net.LinkProperties p0) { return false; }
    public boolean isIdenticalPrivateDns(android.net.LinkProperties p0) { return false; }
    public boolean isIdenticalRoutes(android.net.LinkProperties p0) {
        return p0 != null && routes.size() == p0.routes.size() && routes.containsAll(p0.routes);
    }
    public boolean isIdenticalStackedLinks(android.net.LinkProperties p0) { return false; }
    public boolean isIdenticalTcpBufferSizes(android.net.LinkProperties p0) { return false; }
    public boolean isIdenticalValidatedPrivateDnses(android.net.LinkProperties p0) { return false; }
    public boolean isIdenticalWakeOnLan(android.net.LinkProperties p0) { return false; }
    public boolean isIpv4Provisioned() { return hasIpv4Address() && hasIpv4DefaultRoute() && hasIpv4DnsServer(); }
    public boolean isIpv6Provisioned() { return hasGlobalIpv6Address() && hasIpv6DefaultRoute() && hasIpv6DnsServer(); }
    public boolean isProvisioned() { return isIpv4Provisioned() || isIpv6Provisioned(); }
    public boolean isReachable(java.net.InetAddress p0) {
        if (RouteInfo.selectBestRoute(routes, p0) == null) return false;
        if (p0 instanceof java.net.Inet4Address) return hasIpv4Address();
        if (hasGlobalIpv6Address()) return true;
        if (p0.isLinkLocalAddress())
            for (LinkAddress address : addresses) if (address.isIpv6()) return true;
        return false;
    }
    public boolean isWakeOnLanSupported() { return (megler.Fill.get(meglerFill, "WakeOnLanSupported") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "WakeOnLanSupported") : false); }
    public boolean removeDnsServer(java.net.InetAddress p0) {
        if (dnsServers == null) dnsServers = new java.util.ArrayList<>(getDnsServers());
        return dnsServers.remove(p0);
    }
    public boolean removeLinkAddress(android.net.LinkAddress p0) {
        return addresses.removeIf(address -> address.isSameAddressAs(p0));
    }
    public boolean removePcscfServer(java.net.InetAddress p0) { return false; }
    public boolean removeRoute(android.net.RouteInfo p0) { return routes.remove(p0); }
    public boolean removeStackedLink(java.lang.String p0) { return false; }
    public boolean removeValidatedPrivateDnsServer(java.net.InetAddress p0) { return false; }
    public void setCaptivePortalApiUrl(android.net.Uri p0) { meglerFill = megler.Fill.put(meglerFill, "CaptivePortalApiUrl", p0); }
    public void setDhcpServerAddress(java.net.Inet4Address p0) { meglerFill = megler.Fill.put(meglerFill, "DhcpServerAddress", p0); }
    public void setDnsServers(java.util.Collection<java.net.InetAddress> p0) {
        dnsServers = new java.util.ArrayList<>();
        if (p0 != null) for (java.net.InetAddress server : p0) addDnsServer(server);
    }
    public void setDomains(java.lang.String p0) {}
    public void setHttpProxy(android.net.ProxyInfo p0) {}
    public void setInterfaceName(java.lang.String p0) {
        interfaceName = p0;
        for (int i = 0; i < routes.size(); i++) routes.set(i, routeWithInterface(routes.get(i)));
    }
    public void setLinkAddresses(java.util.Collection<LinkAddress> p0) {
        addresses.clear();
        if (p0 != null) for (LinkAddress address : p0) addLinkAddress(address);
    }
    public void setMtu(int p0) { mtu = p0; }
    public void setNat64Prefix(android.net.IpPrefix p0) { meglerFill = megler.Fill.put(meglerFill, "Nat64Prefix", p0); }
    public void setPcscfServers(java.util.Collection p0) { meglerFill = megler.Fill.put(meglerFill, "PcscfServers", p0); }
    public void setPrivateDnsServerName(java.lang.String p0) {}
    public void setTcpBufferSizes(java.lang.String p0) { meglerFill = megler.Fill.put(meglerFill, "TcpBufferSizes", p0); }
    public void setUsePrivateDns(boolean p0) {}
    public void setValidatedPrivateDnsServers(java.util.Collection p0) { meglerFill = megler.Fill.put(meglerFill, "ValidatedPrivateDnsServers", p0); }
    public void setWakeOnLanSupported(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "WakeOnLanSupported", Boolean.valueOf(p0)); }
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public enum ProvisioningChange {
        GAINED_PROVISIONING, LOST_PROVISIONING, STILL_NOT_PROVISIONED, STILL_PROVISIONED;
    }
    // ---- end of generated nested classes
}
