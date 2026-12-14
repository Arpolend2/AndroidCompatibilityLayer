package android.net;

import android.os.Parcel;
import android.os.Parcelable;
import java.net.InetAddress;
import java.util.Collection;
import java.util.Objects;

public final class RouteInfo implements Parcelable {
    public static final int RTN_UNICAST = 1, RTN_UNREACHABLE = 7, RTN_THROW = 9;
    private static final java.util.concurrent.atomic.AtomicBoolean sReportedRoute = new java.util.concurrent.atomic.AtomicBoolean();
    private final IpPrefix destination;
    private final InetAddress gateway;
    private final String iface;
    private final int type, mtu;

    public RouteInfo(IpPrefix destination, InetAddress gateway, String iface, int type, int mtu) {
        if (type != RTN_UNICAST && type != RTN_UNREACHABLE && type != RTN_THROW)
            throw new IllegalArgumentException("Unsupported route type: " + type);
        if (destination == null) {
            if (gateway == null) throw new IllegalArgumentException("Missing route destination and gateway");
            destination = new IpPrefix(new byte[gateway.getAddress().length], 0);
        }
        int familyLength = destination.isIPv4() ? 4 : 16;
        if (gateway == null) gateway = IpPrefix.addressOf(new byte[familyLength]);
        if (gateway.getAddress().length != familyLength)
            throw new IllegalArgumentException("Gateway and destination have different address families");
        this.destination = destination;
        this.gateway = gateway;
        this.iface = iface;
        this.type = type;
        this.mtu = mtu;
    }
    public RouteInfo(IpPrefix dest, InetAddress gateway, String iface, int type) { this(dest, gateway, iface, type, 0); }
    public RouteInfo(IpPrefix dest, InetAddress gateway, String iface) { this(dest, gateway, iface, RTN_UNICAST); }
    public RouteInfo(IpPrefix dest, InetAddress gateway) { this(dest, gateway, null); }
    public RouteInfo(IpPrefix dest, int type) { this(dest, null, null, type); }
    public RouteInfo(IpPrefix dest) { this(dest, RTN_UNICAST); }
    public RouteInfo(LinkAddress dest, InetAddress gateway, String iface) {
        this(dest == null ? null : new IpPrefix(dest.getAddress(), dest.getPrefixLength()), gateway, iface);
    }
    public RouteInfo(LinkAddress dest, InetAddress gateway) { this(dest, gateway, null); }
    public RouteInfo(LinkAddress dest) { this(dest, null); }
    public RouteInfo(InetAddress gateway) { this((IpPrefix) null, gateway, null); }
    RouteInfo() { this(new IpPrefix()); }

    public IpPrefix getDestination() { return destination; }
    public LinkAddress getDestinationLinkAddress() {
        return new LinkAddress(destination.getAddress(), destination.getPrefixLength());
    }
    public InetAddress getGateway() { return gateway; }
    public String getInterface() { return iface; }
    public int getType() { return type; }
    public int getMtu() { return mtu; }
    public boolean hasGateway() { return !gateway.isAnyLocalAddress(); }
    public boolean matches(InetAddress address) { return destination.contains(address); }
    public boolean isHostRoute() { return destination.getPrefixLength() == (destination.isIPv4() ? 32 : 128); }
    public boolean isDefaultRoute() { return type == RTN_UNICAST && destination.getPrefixLength() == 0; }
    public boolean isIPv4Default() { return isDefaultRoute() && destination.isIPv4(); }
    public boolean isIPv6Default() { return isDefaultRoute() && destination.isIPv6(); }
    private boolean isUnreachableDefault() { return type == RTN_UNREACHABLE && destination.getPrefixLength() == 0; }
    public boolean isIPv4UnreachableDefault() { return isUnreachableDefault() && destination.isIPv4(); }
    public boolean isIPv6UnreachableDefault() { return isUnreachableDefault() && destination.isIPv6(); }

    public static RouteInfo makeHostRoute(InetAddress host, String iface) { return makeHostRoute(host, null, iface); }
    public static RouteInfo makeHostRoute(InetAddress host, InetAddress gateway, String iface) {
        return host == null ? null : new RouteInfo(new IpPrefix(host, host.getAddress().length * 8), gateway, iface);
    }
    public static RouteInfo selectBestRoute(Collection<RouteInfo> routes, InetAddress dest) {
        if (routes == null || dest == null) return null;
        RouteInfo best = null;
        for (RouteInfo route : routes)
            if (route != null && route.matches(dest) &&
                    (best == null || route.destination.getPrefixLength() > best.destination.getPrefixLength()))
                best = route;
        if (best == null || best.type != RTN_UNICAST) return null;
        if (sReportedRoute.compareAndSet(false, true))
            android.util.Log.i("Megler", "ACL network: selected a longest-prefix route");
        return best;
    }

    public RouteKey getRouteKey() { return new RouteKey(destination, gateway, iface); }
    public static class RouteKey {
        private final IpPrefix destination;
        private final InetAddress gateway;
        private final String iface;
        protected RouteKey() { this(null, null, null); }
        private RouteKey(IpPrefix destination, InetAddress gateway, String iface) {
            this.destination = destination;
            this.gateway = gateway;
            this.iface = iface;
        }
        @Override public boolean equals(Object other) {
            if (!(other instanceof RouteKey)) return false;
            RouteKey key = (RouteKey) other;
            return Objects.equals(destination, key.destination) && Objects.equals(gateway, key.gateway)
                    && Objects.equals(iface, key.iface);
        }
        @Override public int hashCode() { return Objects.hash(destination, gateway, iface); }
    }
    @Override public boolean equals(Object other) {
        if (!(other instanceof RouteInfo)) return false;
        RouteInfo route = (RouteInfo) other;
        return type == route.type && mtu == route.mtu && destination.equals(route.destination)
                && gateway.equals(route.gateway) && Objects.equals(iface, route.iface);
    }
    @Override public int hashCode() { return Objects.hash(destination, gateway, iface, type, mtu); }
    @Override public String toString() {
        String via = type == RTN_UNICAST ? " -> " + gateway.getHostAddress() : type == RTN_THROW ? " throw" : " unreachable";
        return destination + via + (iface == null ? "" : " " + iface) + " mtu " + mtu;
    }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) {
        destination.writeToParcel(dest, flags);
        dest.writeByteArray(gateway.getAddress());
        dest.writeString(iface);
        dest.writeInt(type);
        dest.writeInt(mtu);
    }
    public static final Creator<RouteInfo> CREATOR = new Creator<RouteInfo>() {
        public RouteInfo createFromParcel(Parcel in) {
            return new RouteInfo(IpPrefix.CREATOR.createFromParcel(in), IpPrefix.addressOf(in.createByteArray()),
                    in.readString(), in.readInt(), in.readInt());
        }
        public RouteInfo[] newArray(int size) { return new RouteInfo[size]; }
    };
}
