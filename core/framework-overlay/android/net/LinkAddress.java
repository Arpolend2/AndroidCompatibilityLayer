package android.net;

import android.os.Parcel;
import android.os.Parcelable;
import java.net.Inet4Address;
import java.net.Inet6Address;
import java.net.InetAddress;
import java.net.InterfaceAddress;
import java.util.Objects;

public class LinkAddress implements Parcelable {
    public static final long LIFETIME_PERMANENT = Long.MAX_VALUE;
    public static final long LIFETIME_UNKNOWN = -1;
    private static final int OPTIMISTIC = 0x04, DADFAILED = 0x08, DEPRECATED = 0x20, TENTATIVE = 0x40;
    private static final int GLOBAL = 0, SITE = 200, LINK = 253, HOST = 254;
    private final InetAddress address;
    private final int length, flags, scope;
    private final long deprecation, expiration;

    public LinkAddress() {
        address = null;
        length = flags = scope = 0;
        deprecation = expiration = LIFETIME_UNKNOWN;
    }
    public LinkAddress(InetAddress address, int length, int flags, int scope, long deprecation, long expiration) {
        if (address == null || address.isMulticastAddress() || length < 0 || length > address.getAddress().length * 8
                || deprecation < LIFETIME_UNKNOWN || expiration < LIFETIME_UNKNOWN
                || (deprecation == LIFETIME_UNKNOWN) != (expiration == LIFETIME_UNKNOWN) || deprecation > expiration)
            throw new IllegalArgumentException("Invalid link address, prefix, or lifetime");
        this.address = address;
        this.length = length;
        this.flags = flags;
        this.scope = scope;
        this.deprecation = deprecation;
        this.expiration = expiration;
    }
    public LinkAddress(InetAddress address, int length, int flags, int scope) {
        this(address, length, flags, scope, LIFETIME_UNKNOWN, LIFETIME_UNKNOWN);
    }
    public LinkAddress(InetAddress address, int length) { this(address, length, 0, scopeForUnicastAddress(address)); }
    public LinkAddress(InterfaceAddress address) { this(address.getAddress(), address.getNetworkPrefixLength()); }
    public LinkAddress(String address) { this(IpPrefix.parseAddress(address), IpPrefix.parseLength(address)); }
    public LinkAddress(String address, int flags, int scope) {
        this(IpPrefix.parseAddress(address), IpPrefix.parseLength(address), flags, scope);
    }

    static int scopeForUnicastAddress(InetAddress address) {
        if (address == null) throw new IllegalArgumentException("Missing link address");
        if (address.isAnyLocalAddress()) return HOST;
        if (address.isLoopbackAddress() || address.isLinkLocalAddress()) return LINK;
        return address instanceof Inet6Address && address.isSiteLocalAddress() ? SITE : GLOBAL;
    }
    public InetAddress getAddress() { return address; }
    public int getPrefixLength() { return length; }
    public int getNetworkPrefixLength() { return length; }
    public int getFlags() { return flags; }
    public int getScope() { return scope; }
    public long getDeprecationTime() { return deprecation; }
    public long getExpirationTime() { return expiration; }
    public boolean isIPv6() { return isIpv6(); }
    public boolean isIpv4() { return address instanceof Inet4Address; }
    public boolean isIpv6() { return address instanceof Inet6Address; }
    public boolean isPreferred() {
        return address != null && (flags & (DADFAILED | DEPRECATED)) == 0
                && ((flags & TENTATIVE) == 0 || (flags & OPTIMISTIC) != 0);
    }
    public boolean isGlobalPreferred() {
        return scope == GLOBAL && isPreferred() && !(isIpv6() && (address.getAddress()[0] & 0xfe) == 0xfc);
    }
    public boolean isSameAddressAs(LinkAddress other) {
        return other != null && length == other.length && Objects.equals(address, other.address);
    }
    @Override public boolean equals(Object other) {
        if (!(other instanceof LinkAddress)) return false;
        LinkAddress link = (LinkAddress) other;
        return isSameAddressAs(link) && flags == link.flags && scope == link.scope
                && deprecation == link.deprecation && expiration == link.expiration;
    }
    @Override public int hashCode() { return Objects.hash(address, length, flags, scope, deprecation, expiration); }
    @Override public String toString() { return (address == null ? "null" : address.getHostAddress()) + "/" + length; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int parcelFlags) {
        dest.writeByteArray(address == null ? null : address.getAddress());
        dest.writeInt(length);
        dest.writeInt(flags);
        dest.writeInt(scope);
        dest.writeLong(deprecation);
        dest.writeLong(expiration);
    }
    public static final Creator<LinkAddress> CREATOR = new Creator<LinkAddress>() {
        public LinkAddress createFromParcel(Parcel in) {
            byte[] raw = in.createByteArray();
            int length = in.readInt(), flags = in.readInt(), scope = in.readInt();
            long deprecation = in.readLong(), expiration = in.readLong();
            if (raw == null && length == 0 && flags == 0 && scope == 0
                    && deprecation == LIFETIME_UNKNOWN && expiration == LIFETIME_UNKNOWN) return new LinkAddress();
            return new LinkAddress(IpPrefix.addressOf(raw), length, flags, scope, deprecation, expiration);
        }
        public LinkAddress[] newArray(int size) { return new LinkAddress[size]; }
    };
}
