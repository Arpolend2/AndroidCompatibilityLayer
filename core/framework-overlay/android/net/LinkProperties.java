// Overlay of core/framework/src/android/net/LinkProperties.java (tools/build-framework.sh).
// The Aurora host identifies the default interface; the core uses the same
// guest names and addresses here as it does for getifaddrs and netlink.
// For a known Aurora interface DNS comes from the same host snapshot.
package android.net;

@SuppressWarnings({"unchecked", "rawtypes"})
public final class LinkProperties implements android.os.Parcelable {
    private String mIfaceName;
    private final java.util.ArrayList<LinkAddress> mLinkAddresses = new java.util.ArrayList<>();
    private final java.util.ArrayList<java.net.InetAddress> mDnses = new java.util.ArrayList<>();
    private final java.util.ArrayList<java.net.InetAddress> mValidatedPrivateDnses = new java.util.ArrayList<>();
    private final java.util.ArrayList<java.net.InetAddress> mPcscfs = new java.util.ArrayList<>();
    private final java.util.ArrayList<RouteInfo> mRoutes = new java.util.ArrayList<>();
    private final java.util.LinkedHashMap<String, LinkProperties> mStackedLinks = new java.util.LinkedHashMap<>();
    private boolean mUsePrivateDns;
    private String mPrivateDnsServerName;
    private String mDomains;
    private ProxyInfo mHttpProxy;
    private int mMtu;
    private String mTcpBufferSizes;
    private IpPrefix mNat64Prefix;
    private java.net.Inet4Address mDhcpServerAddress;
    private android.net.Uri mCaptivePortalApiUrl;
    private boolean mWakeOnLanSupported;
    private boolean mDnsExplicit;
    private static final java.util.concurrent.atomic.AtomicBoolean sReportedLink = new java.util.concurrent.atomic.AtomicBoolean();

    static LinkProperties forNetwork(long snapshot) {
        LinkProperties properties = new LinkProperties();
        if (((int) snapshot & 3) == 3) {
            properties.mIfaceName = "en0";
            properties.mMtu = 1500;
        } else {
            String[] link = megler.NetworkNative.linkInfo((int) (snapshot >>> 32));
            if (link != null) {
                properties.mIfaceName = link[0];
                properties.mMtu = Integer.parseInt(link[1]);
                properties.mDnsExplicit = true;
                if (link[2] != null) properties.addRoute(new RouteInfo(new IpPrefix("0.0.0.0/0"),
                        IpPrefix.parseAddress(link[2] + "/0"), properties.mIfaceName));
                if (link[3] != null) properties.addRoute(new RouteInfo(new IpPrefix("::/0"),
                        IpPrefix.parseAddress(link[3] + "/0"), properties.mIfaceName));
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
        return other != null && mMtu == other.mMtu && java.util.Objects.equals(mIfaceName, other.mIfaceName)
                && sameSet(mLinkAddresses, other.mLinkAddresses) && sameSet(mRoutes, other.mRoutes)
                && mDnsExplicit == other.mDnsExplicit && (!mDnsExplicit || mDnses.equals(other.mDnses));
    }

    public LinkProperties() {}
    public LinkProperties(LinkProperties source) { this(source, false); }
    public LinkProperties(LinkProperties source, boolean parcelSensitiveFields) {
        if (source == null) return;
        mIfaceName = source.mIfaceName;
        mLinkAddresses.addAll(source.mLinkAddresses);
        mDnses.addAll(source.mDnses);
        mDnsExplicit = source.mDnsExplicit;
        mValidatedPrivateDnses.addAll(source.mValidatedPrivateDnses);
        mPcscfs.addAll(source.mPcscfs);
        mRoutes.addAll(source.mRoutes);
        for (LinkProperties l : source.mStackedLinks.values()) addStackedLink(l);
        mUsePrivateDns = source.mUsePrivateDns;
        mPrivateDnsServerName = source.mPrivateDnsServerName;
        mDomains = source.mDomains;
        mHttpProxy = source.mHttpProxy;
        mMtu = source.mMtu;
        mTcpBufferSizes = source.mTcpBufferSizes;
        mNat64Prefix = source.mNat64Prefix;
        mDhcpServerAddress = source.mDhcpServerAddress;
        mCaptivePortalApiUrl = source.mCaptivePortalApiUrl;
        mWakeOnLanSupported = source.mWakeOnLanSupported;
    }

    // ---- the interface
    public String getInterfaceName() { return mIfaceName; }
    public void setInterfaceName(String name) {
        mIfaceName = name;
        java.util.ArrayList<RouteInfo> routes = new java.util.ArrayList<>(mRoutes);
        mRoutes.clear();
        for (RouteInfo r : routes) mRoutes.add(routeWithInterface(r));
    }
    public java.util.List<String> getAllInterfaceNames() {
        java.util.ArrayList<String> l = new java.util.ArrayList<>();
        if (mIfaceName != null) l.add(mIfaceName);
        for (LinkProperties s : mStackedLinks.values()) l.addAll(s.getAllInterfaceNames());
        return l;
    }
    public int getMtu() { return mMtu; }
    public void setMtu(int mtu) { mMtu = mtu; }
    public static boolean isValidMtu(int mtu, boolean ipv6) { return mtu == 0 || (mtu >= (ipv6 ? 1280 : 68) && mtu <= 10000); }
    public String getTcpBufferSizes() { return mTcpBufferSizes; }
    public void setTcpBufferSizes(String sizes) { mTcpBufferSizes = sizes; }
    public ProxyInfo getHttpProxy() { return mHttpProxy; }
    public void setHttpProxy(ProxyInfo proxy) { mHttpProxy = proxy; }
    public boolean isWakeOnLanSupported() { return mWakeOnLanSupported; }
    public void setWakeOnLanSupported(boolean on) { mWakeOnLanSupported = on; }

    // ---- addresses
    public java.util.List<LinkAddress> getLinkAddresses() { return java.util.Collections.unmodifiableList(new java.util.ArrayList<>(mLinkAddresses)); }
    public java.util.List<java.net.InetAddress> getAddresses() {
        java.util.ArrayList<java.net.InetAddress> l = new java.util.ArrayList<>();
        for (LinkAddress a : mLinkAddresses) l.add(a.getAddress());
        return java.util.Collections.unmodifiableList(l);
    }
    public java.util.List<java.net.InetAddress> getAllAddresses() {
        java.util.ArrayList<java.net.InetAddress> l = new java.util.ArrayList<>(getAddresses());
        for (LinkProperties s : mStackedLinks.values()) l.addAll(s.getAllAddresses());
        return l;
    }
    public java.util.List<LinkAddress> getAllLinkAddresses() {
        java.util.ArrayList<LinkAddress> l = new java.util.ArrayList<>(mLinkAddresses);
        for (LinkProperties s : mStackedLinks.values()) l.addAll(s.getAllLinkAddresses());
        return l;
    }
    private int indexOf(LinkAddress a) {
        for (int i = 0; i < mLinkAddresses.size(); i++) if (mLinkAddresses.get(i).isSameAddressAs(a)) return i;
        return -1;
    }
    public boolean addLinkAddress(LinkAddress a) {
        if (a == null || a.getAddress() == null) return false;
        int i = indexOf(a);
        if (i < 0) { mLinkAddresses.add(a); return true; }
        if (mLinkAddresses.get(i).equals(a)) return false;
        mLinkAddresses.set(i, a);
        return true;
    }
    public boolean removeLinkAddress(LinkAddress a) {
        int i = a == null ? -1 : indexOf(a);
        if (i < 0) return false;
        mLinkAddresses.remove(i);
        return true;
    }
    public void setLinkAddresses(java.util.Collection addresses) {
        mLinkAddresses.clear();
        if (addresses != null) for (Object a : addresses) addLinkAddress((LinkAddress) a);
    }
    private boolean hasAddress(Class<?> kind, boolean global) {
        for (LinkAddress a : mLinkAddresses)
            if (kind.isInstance(a.getAddress()) && (!global || a.isGlobalPreferred()) && !a.getAddress().isLoopbackAddress()) return true;
        return false;
    }
    public boolean hasIpv4Address() { return hasAddress(java.net.Inet4Address.class, false); }
    public boolean hasIPv4Address() { return hasIpv4Address(); }
    public boolean hasGlobalIpv6Address() { return hasAddress(java.net.Inet6Address.class, true); }
    public boolean hasGlobalIPv6Address() { return hasGlobalIpv6Address(); }

    // ---- name servers
    public java.util.List<java.net.InetAddress> getDnsServers() {
        if (mDnsExplicit) return java.util.Collections.unmodifiableList(new java.util.ArrayList<>(mDnses));
        java.util.ArrayList<java.net.InetAddress> result = new java.util.ArrayList<>();
        String[] servers = megler.Native.dnsServers();
        if (servers != null) for (String server : servers) {
            try { result.add(java.net.InetAddress.getByName(server)); }
            catch (java.net.UnknownHostException ignored) {}
        }
        return result;
    }
    private void makeDnsExplicit() {
        if (!mDnsExplicit) { mDnses.addAll(getDnsServers()); mDnsExplicit = true; }
    }
    public boolean addDnsServer(java.net.InetAddress a) { if (a == null) return false; makeDnsExplicit(); if (mDnses.contains(a)) return false; mDnses.add(a); return true; }
    public boolean removeDnsServer(java.net.InetAddress a) { makeDnsExplicit(); return mDnses.remove(a); }
    public void setDnsServers(java.util.Collection servers) {
        mDnses.clear();
        mDnsExplicit = true;
        if (servers != null) for (Object a : servers) addDnsServer((java.net.InetAddress) a);
    }
    private boolean hasDnsServer(Class<?> kind) { for (java.net.InetAddress a : getDnsServers()) if (kind.isInstance(a)) return true; return false; }
    public boolean hasIpv4DnsServer() { return hasIpv4Address() && hasDnsServer(java.net.Inet4Address.class); }
    public boolean hasIPv4DnsServer() { return hasIpv4DnsServer(); }
    public boolean hasIpv6DnsServer() { return hasGlobalIpv6Address() && hasDnsServer(java.net.Inet6Address.class); }
    public boolean hasIPv6DnsServer() { return hasIpv6DnsServer(); }
    public java.util.List getValidatedPrivateDnsServers() { return java.util.Collections.unmodifiableList(new java.util.ArrayList<>(mValidatedPrivateDnses)); }
    public boolean addValidatedPrivateDnsServer(java.net.InetAddress a) { if (a == null || mValidatedPrivateDnses.contains(a)) return false; mValidatedPrivateDnses.add(a); return true; }
    public boolean removeValidatedPrivateDnsServer(java.net.InetAddress a) { return mValidatedPrivateDnses.remove(a); }
    public void setValidatedPrivateDnsServers(java.util.Collection servers) {
        mValidatedPrivateDnses.clear();
        if (servers != null) for (Object a : servers) addValidatedPrivateDnsServer((java.net.InetAddress) a);
    }
    public boolean isPrivateDnsActive() { return mUsePrivateDns; }
    public void setUsePrivateDns(boolean on) { mUsePrivateDns = on; }
    public String getPrivateDnsServerName() { return mPrivateDnsServerName; }
    public void setPrivateDnsServerName(String name) { mPrivateDnsServerName = name; }
    public String getDomains() { return mDomains; }
    public void setDomains(String domains) { mDomains = domains; }
    public java.util.List getPcscfServers() { return java.util.Collections.unmodifiableList(new java.util.ArrayList<>(mPcscfs)); }
    public boolean addPcscfServer(java.net.InetAddress a) { if (a == null || mPcscfs.contains(a)) return false; mPcscfs.add(a); return true; }
    public boolean removePcscfServer(java.net.InetAddress a) { return mPcscfs.remove(a); }
    public void setPcscfServers(java.util.Collection servers) {
        mPcscfs.clear();
        if (servers != null) for (Object a : servers) addPcscfServer((java.net.InetAddress) a);
    }
    public boolean hasIpv4PcscfServer() { for (java.net.InetAddress a : mPcscfs) if (a instanceof java.net.Inet4Address) return true; return false; }
    public boolean hasIpv6PcscfServer() { for (java.net.InetAddress a : mPcscfs) if (a instanceof java.net.Inet6Address) return true; return false; }

    // ---- routes
    private RouteInfo routeWithInterface(RouteInfo r) {
        if (java.util.Objects.equals(r.getInterface(), mIfaceName)) return r;
        return new RouteInfo(r.getDestination(), r.getGateway(), mIfaceName, r.getType(), r.getMtu());
    }
    public java.util.List<RouteInfo> getRoutes() { return java.util.Collections.unmodifiableList(new java.util.ArrayList<>(mRoutes)); }
    public java.util.List<RouteInfo> getAllRoutes() {
        java.util.ArrayList<RouteInfo> l = new java.util.ArrayList<>(mRoutes);
        for (LinkProperties s : mStackedLinks.values()) l.addAll(s.getAllRoutes());
        return l;
    }
    public boolean addRoute(RouteInfo r) {
        if (r == null) return false;
        if (r.getInterface() != null && !r.getInterface().equals(mIfaceName))
            throw new IllegalArgumentException("Route added with non-matching interface: " + r.getInterface() + " vs. " + mIfaceName);
        r = routeWithInterface(r);
        for (int i = 0; i < mRoutes.size(); i++) {
            RouteInfo had = mRoutes.get(i);
            if (had.getRouteKey().equals(r.getRouteKey())) {
                if (had.equals(r)) return false;
                mRoutes.set(i, r);
                return true;
            }
        }
        mRoutes.add(r);
        return true;
    }
    public boolean removeRoute(RouteInfo r) { return r != null && mRoutes.remove(routeWithInterface(r)); }
    public void ensureDirectlyConnectedRoutes() {
        for (LinkAddress a : mLinkAddresses)
            if (a.getPrefixLength() != 0) addRoute(new RouteInfo(a, null, mIfaceName));
    }
    private boolean hasRoute(boolean v4, int type) {
        for (RouteInfo r : mRoutes) if (r.getDestination().isIPv4() == v4 && r.getDestination().getPrefixLength() == 0 && r.getType() == type) return true;
        return false;
    }
    public boolean hasIpv4DefaultRoute() { return hasRoute(true, RouteInfo.RTN_UNICAST); }
    public boolean hasIPv4DefaultRoute() { return hasIpv4DefaultRoute(); }
    public boolean hasIpv6DefaultRoute() { return hasRoute(false, RouteInfo.RTN_UNICAST); }
    public boolean hasIPv6DefaultRoute() { return hasIpv6DefaultRoute(); }
    public boolean hasIpv4UnreachableDefaultRoute() { return hasRoute(true, RouteInfo.RTN_UNREACHABLE); }
    public boolean hasIpv6UnreachableDefaultRoute() { return hasRoute(false, RouteInfo.RTN_UNREACHABLE); }
    public boolean hasExcludeRoute() { for (RouteInfo r : mRoutes) if (r.getType() == RouteInfo.RTN_THROW) return true; return false; }
    public boolean isReachable(java.net.InetAddress ip) {
        RouteInfo best = RouteInfo.selectBestRoute(getAllRoutes(), ip);
        if (best == null) return false;
        if (ip instanceof java.net.Inet4Address) return hasIpv4Address();
        return hasGlobalIpv6Address() || (ip.isLinkLocalAddress() && hasAddress(java.net.Inet6Address.class, false));
    }

    // ---- provisioning: an address, a default route and a name server of the family, as Android counts it
    public boolean isIpv4Provisioned() { return hasIpv4Address() && hasIpv4DefaultRoute() && hasIpv4DnsServer(); }
    public boolean isIPv6Provisioned() { return isIpv6Provisioned(); }
    public boolean isIpv6Provisioned() { return hasGlobalIpv6Address() && hasIpv6DefaultRoute() && hasIpv6DnsServer(); }
    public boolean isProvisioned() { return isIpv4Provisioned() || isIpv6Provisioned(); }
    public static ProvisioningChange compareProvisioning(LinkProperties before, LinkProperties after) {
        boolean was = before != null && before.isProvisioned(), is = after != null && after.isProvisioned();
        if (was && is) return ProvisioningChange.STILL_PROVISIONED;
        if (was) return ProvisioningChange.LOST_PROVISIONING;
        return is ? ProvisioningChange.GAINED_PROVISIONING : ProvisioningChange.STILL_NOT_PROVISIONED;
    }

    // ---- stacked links
    public boolean addStackedLink(LinkProperties link) {
        if (link == null || link.getInterfaceName() == null) return false;
        mStackedLinks.put(link.getInterfaceName(), new LinkProperties(link));
        return true;
    }
    public boolean removeStackedLink(String iface) { return iface != null && mStackedLinks.remove(iface) != null; }
    public java.util.List getStackedLinks() {
        java.util.ArrayList<LinkProperties> l = new java.util.ArrayList<>();
        for (LinkProperties s : mStackedLinks.values()) l.add(new LinkProperties(s));
        return java.util.Collections.unmodifiableList(l);
    }

    // ---- the rest Android 11 to 14 added
    public IpPrefix getNat64Prefix() { return mNat64Prefix; }
    public void setNat64Prefix(IpPrefix prefix) { mNat64Prefix = prefix; }
    public java.net.Inet4Address getDhcpServerAddress() { return mDhcpServerAddress; }
    public void setDhcpServerAddress(java.net.Inet4Address a) { mDhcpServerAddress = a; }
    public android.net.Uri getCaptivePortalApiUrl() { return mCaptivePortalApiUrl; }
    public void setCaptivePortalApiUrl(android.net.Uri url) { mCaptivePortalApiUrl = url; }

    public void clear() {
        mIfaceName = null;
        mLinkAddresses.clear();
        mDnses.clear();
        mDnsExplicit = false;
        mValidatedPrivateDnses.clear();
        mPcscfs.clear();
        mRoutes.clear();
        mStackedLinks.clear();
        mUsePrivateDns = false;
        mPrivateDnsServerName = null;
        mDomains = null;
        mHttpProxy = null;
        mMtu = 0;
        mTcpBufferSizes = null;
        mNat64Prefix = null;
        mDhcpServerAddress = null;
        mCaptivePortalApiUrl = null;
        mWakeOnLanSupported = false;
    }

    // ---- comparisons
    private static <T> boolean sameSet(java.util.Collection<T> a, java.util.Collection<T> b) {
        return a.size() == b.size() && new java.util.HashSet<>(a).equals(new java.util.HashSet<>(b));
    }
    public boolean isIdenticalInterfaceName(LinkProperties t) { return t != null && java.util.Objects.equals(mIfaceName, t.mIfaceName); }
    public boolean isIdenticalAddresses(LinkProperties t) { return t != null && sameSet(getAddresses(), t.getAddresses()); }
    public boolean isIdenticalDnses(LinkProperties t) { return t != null && java.util.Objects.equals(mDomains, t.mDomains) && sameSet(getDnsServers(), t.getDnsServers()); }
    public boolean isIdenticalPrivateDns(LinkProperties t) { return t != null && mUsePrivateDns == t.mUsePrivateDns && java.util.Objects.equals(mPrivateDnsServerName, t.mPrivateDnsServerName); }
    public boolean isIdenticalValidatedPrivateDnses(LinkProperties t) { return t != null && sameSet(mValidatedPrivateDnses, t.mValidatedPrivateDnses); }
    public boolean isIdenticalPcscfs(LinkProperties t) { return t != null && sameSet(mPcscfs, t.mPcscfs); }
    public boolean isIdenticalRoutes(LinkProperties t) { return t != null && sameSet(mRoutes, t.mRoutes); }
    public boolean isIdenticalHttpProxy(LinkProperties t) { return t != null && java.util.Objects.equals(mHttpProxy, t.mHttpProxy); }
    public boolean isIdenticalStackedLinks(LinkProperties t) { return t != null && mStackedLinks.keySet().equals(t.mStackedLinks.keySet()) && new java.util.ArrayList<>(mStackedLinks.values()).equals(new java.util.ArrayList<>(t.mStackedLinks.values())); }
    public boolean isIdenticalMtu(LinkProperties t) { return t != null && mMtu == t.mMtu; }
    public boolean isIdenticalTcpBufferSizes(LinkProperties t) { return t != null && java.util.Objects.equals(mTcpBufferSizes, t.mTcpBufferSizes); }
    public boolean isIdenticalNat64Prefix(LinkProperties t) { return t != null && java.util.Objects.equals(mNat64Prefix, t.mNat64Prefix); }
    public boolean isIdenticalDhcpServerAddress(LinkProperties t) { return t != null && java.util.Objects.equals(mDhcpServerAddress, t.mDhcpServerAddress); }
    public boolean isIdenticalCaptivePortalApiUrl(LinkProperties t) { return t != null && java.util.Objects.equals(mCaptivePortalApiUrl, t.mCaptivePortalApiUrl); }
    public boolean isIdenticalCaptivePortalData(LinkProperties t) { return t != null; }
    public boolean isIdenticalWakeOnLan(LinkProperties t) { return t != null && mWakeOnLanSupported == t.mWakeOnLanSupported; }
    @Override public boolean equals(Object o) {
        if (this == o) return true;
        if (!(o instanceof LinkProperties)) return false;
        LinkProperties t = (LinkProperties) o;
        return isIdenticalInterfaceName(t) && sameSet(mLinkAddresses, t.mLinkAddresses) && isIdenticalDnses(t) && isIdenticalPrivateDns(t)
            && isIdenticalValidatedPrivateDnses(t) && isIdenticalPcscfs(t) && isIdenticalRoutes(t) && isIdenticalHttpProxy(t)
            && isIdenticalStackedLinks(t) && isIdenticalMtu(t) && isIdenticalTcpBufferSizes(t) && isIdenticalNat64Prefix(t)
            && isIdenticalDhcpServerAddress(t) && isIdenticalCaptivePortalApiUrl(t) && isIdenticalWakeOnLan(t);
    }
    @Override public int hashCode() {
        return java.util.Objects.hashCode(mIfaceName) * 31 + new java.util.HashSet<>(mLinkAddresses).hashCode() * 37 + new java.util.HashSet<>(getDnsServers()).hashCode() * 41
            + new java.util.HashSet<>(mRoutes).hashCode() * 43 + mMtu * 51 + java.util.Objects.hashCode(mDomains);
    }
    @Override public String toString() {
        StringBuilder b = new StringBuilder("{");
        if (mIfaceName != null) b.append("InterfaceName: ").append(mIfaceName).append(' ');
        b.append("LinkAddresses: ").append(mLinkAddresses).append(' ');
        b.append("DnsAddresses: [");
        java.util.List<java.net.InetAddress> dns = getDnsServers();
        for (int i = 0; i < dns.size(); i++) b.append(i > 0 ? "," : "").append(dns.get(i).getHostAddress());
        b.append("] ");
        if (mDomains != null) b.append("Domains: ").append(mDomains).append(' ');
        if (mMtu != 0) b.append("MTU: ").append(mMtu).append(' ');
        b.append("Routes: ").append(mRoutes);
        if (mHttpProxy != null) b.append(" HttpProxy: ").append(mHttpProxy);
        if (!mStackedLinks.isEmpty()) b.append(" Stacked: ").append(mStackedLinks.values());
        return b.append('}').toString();
    }
    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel out, int flags) {
        out.writeString(mIfaceName);
        out.writeInt(mMtu);
        out.writeInt(mLinkAddresses.size());
        for (LinkAddress address : mLinkAddresses) address.writeToParcel(out, flags);
        out.writeInt(mRoutes.size());
        for (RouteInfo route : mRoutes) route.writeToParcel(out, flags);
        if (mDnsExplicit) writeAddresses(out, mDnses); else out.writeInt(-1);
        writeAddresses(out, mValidatedPrivateDnses);
        writeAddresses(out, mPcscfs);
        out.writeInt(mStackedLinks.size());
        for (LinkProperties link : mStackedLinks.values()) link.writeToParcel(out, flags);
        out.writeInt(mUsePrivateDns ? 1 : 0);
        out.writeString(mPrivateDnsServerName);
        out.writeString(mDomains);
        out.writeInt(mHttpProxy == null ? 0 : mHttpProxy.isPacProxy() ? 2 : 1);
        if (mHttpProxy != null) {
            if (mHttpProxy.isPacProxy()) {
                Uri pac = mHttpProxy.getPacFileUrl();
                out.writeString(pac == null ? null : pac.toString());
                out.writeInt(mHttpProxy.getPort());
            } else {
                out.writeString(mHttpProxy.getHost());
                out.writeInt(mHttpProxy.getPort());
                out.writeString(mHttpProxy.getExclusionListAsString());
            }
        }
        out.writeString(mTcpBufferSizes);
        out.writeInt(mNat64Prefix == null ? 0 : 1);
        if (mNat64Prefix != null) mNat64Prefix.writeToParcel(out, flags);
        writeAddresses(out, mDhcpServerAddress == null ? java.util.Collections.emptyList()
                : java.util.Collections.singletonList(mDhcpServerAddress));
        out.writeString(mCaptivePortalApiUrl == null ? null : mCaptivePortalApiUrl.toString());
        out.writeInt(mWakeOnLanSupported ? 1 : 0);
    }

    private static void writeAddresses(android.os.Parcel out, java.util.List<? extends java.net.InetAddress> addresses) {
        out.writeInt(addresses.size());
        for (java.net.InetAddress address : addresses) {
            out.writeByteArray(address.getAddress());
            out.writeInt(address instanceof java.net.Inet6Address ? ((java.net.Inet6Address) address).getScopeId() : 0);
        }
    }

    private static int readCount(android.os.Parcel in, boolean nullable) {
        if (in.dataAvail() < 4) throw new android.os.BadParcelableException("Missing link list size");
        int count = in.readInt();
        if (count < (nullable ? -1 : 0) || count > in.dataAvail() / 4)
            throw new android.os.BadParcelableException("Invalid link list size");
        return count;
    }

    private static java.util.ArrayList<java.net.InetAddress> readAddresses(android.os.Parcel in, int count) {
        java.util.ArrayList<java.net.InetAddress> addresses = new java.util.ArrayList<>();
        for (int i = 0; i < count; i++) {
            byte[] address = in.createByteArray();
            if (address == null || (address.length != 4 && address.length != 16) || in.dataAvail() < 4)
                throw new android.os.BadParcelableException("Invalid address");
            int scope = in.readInt();
            try {
                addresses.add(address.length == 16 ? java.net.Inet6Address.getByAddress(null, address, scope)
                        : java.net.InetAddress.getByAddress(address));
            } catch (java.net.UnknownHostException e) {
                throw new android.os.BadParcelableException("Invalid address");
            }
        }
        return addresses;
    }

    public static final android.os.Parcelable.Creator<LinkProperties> CREATOR =
            new android.os.Parcelable.Creator<LinkProperties>() {
        public LinkProperties createFromParcel(android.os.Parcel in) {
            LinkProperties result = new LinkProperties();
            result.mIfaceName = in.readString();
            result.mMtu = in.readInt();
            for (int n = readCount(in, false); n > 0; n--) result.addLinkAddress(LinkAddress.CREATOR.createFromParcel(in));
            for (int n = readCount(in, false); n > 0; n--) result.addRoute(RouteInfo.CREATOR.createFromParcel(in));
            int dnsCount = readCount(in, true);
            if (dnsCount >= 0) {
                result.mDnsExplicit = true;
                result.mDnses.addAll(readAddresses(in, dnsCount));
            }
            result.mValidatedPrivateDnses.addAll(readAddresses(in, readCount(in, false)));
            result.mPcscfs.addAll(readAddresses(in, readCount(in, false)));
            for (int n = readCount(in, false); n > 0; n--) result.addStackedLink(createFromParcel(in));
            result.mUsePrivateDns = in.readInt() != 0;
            result.mPrivateDnsServerName = in.readString();
            result.mDomains = in.readString();
            int proxyType = in.readInt();
            if (proxyType == 1) result.mHttpProxy = new ProxyInfo(in.readString(), in.readInt(), in.readString());
            else if (proxyType == 2) {
                String pac = in.readString();
                result.mHttpProxy = new ProxyInfo(pac == null ? null : Uri.parse(pac), in.readInt());
            } else if (proxyType != 0) throw new android.os.BadParcelableException("Invalid proxy type");
            result.mTcpBufferSizes = in.readString();
            if (in.readInt() != 0) result.mNat64Prefix = IpPrefix.CREATOR.createFromParcel(in);
            java.util.ArrayList<java.net.InetAddress> dhcp = readAddresses(in, readCount(in, false));
            if (dhcp.size() > 1 || (!dhcp.isEmpty() && !(dhcp.get(0) instanceof java.net.Inet4Address)))
                throw new android.os.BadParcelableException("Invalid DHCP address");
            if (!dhcp.isEmpty()) result.mDhcpServerAddress = (java.net.Inet4Address) dhcp.get(0);
            String captivePortal = in.readString();
            result.mCaptivePortalApiUrl = captivePortal == null ? null : Uri.parse(captivePortal);
            result.mWakeOnLanSupported = in.readInt() != 0;
            return result;
        }
        public LinkProperties[] newArray(int size) { return new LinkProperties[size]; }
    };

    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public enum ProvisioningChange {
        GAINED_PROVISIONING, LOST_PROVISIONING, STILL_NOT_PROVISIONED, STILL_PROVISIONED;
    }
    // ---- end of generated nested classes
}
