package android.net;

import android.os.Parcel;
import android.os.Parcelable;
import java.net.Inet6Address;
import java.net.InetAddress;
import java.net.UnknownHostException;
import java.util.Arrays;
import java.util.Comparator;

public final class IpPrefix implements Parcelable {
    private final byte[] address;
    private final int length;

    IpPrefix() { this(new byte[4], 0); }
    public IpPrefix(String prefix) { this(parseAddress(prefix), parseLength(prefix)); }
    public IpPrefix(InetAddress address, int length) { this(address.getAddress(), length); }
    public IpPrefix(byte[] address, int length) {
        if (address == null || (address.length != 4 && address.length != 16)
                || length < 0 || length > address.length * 8)
            throw new IllegalArgumentException("Invalid IP prefix");
        this.address = address.clone();
        this.length = length;
        int next = length / 8;
        if ((length % 8) != 0) this.address[next++] &= (byte) (0xff << (8 - length % 8));
        Arrays.fill(this.address, next, address.length, (byte) 0);
    }

    static int parseLength(String cidr) {
        if (cidr == null || cidr.indexOf('/') < 1)
            throw new IllegalArgumentException("Expected an IP address with a prefix length: " + cidr);
        return Integer.parseInt(cidr.substring(cidr.indexOf('/') + 1));
    }
    static InetAddress parseAddress(String cidr) {
        if (cidr == null || cidr.indexOf('/') < 1)
            throw new IllegalArgumentException("Expected an IP address with a prefix length: " + cidr);
        String literal = cidr.substring(0, cidr.indexOf('/'));
        if (literal.indexOf(':') >= 0 && literal.matches("[0-9a-fA-F:.]+")) {
            try {
                InetAddress parsed = InetAddress.getByName(literal); // A colon forces numeric parsing.
                byte[] result = parsed.getAddress();
                if (result.length == 16) return parsed;
                // Java unwraps an IPv4-mapped literal, but its prefix still uses 128-bit addressing.
                byte[] mapped = new byte[16];
                mapped[10] = mapped[11] = (byte) 0xff;
                System.arraycopy(result, 0, mapped, 12, 4);
                return addressOf(mapped);
            }
            catch (UnknownHostException e) { throw new IllegalArgumentException("Invalid IPv6 address: " + literal, e); }
        }
        String[] parts = literal.split("\\.", -1);
        if (parts.length != 4) throw new IllegalArgumentException("Invalid IPv4 address: " + literal);
        byte[] raw = new byte[4];
        for (int i = 0; i < raw.length; i++) {
            if (!parts[i].matches("0|[1-9][0-9]{0,2}"))
                throw new IllegalArgumentException("Invalid IPv4 address: " + literal);
            int octet = Integer.parseInt(parts[i]);
            if (octet > 255) throw new IllegalArgumentException("Invalid IPv4 address: " + literal);
            raw[i] = (byte) octet;
        }
        return addressOf(raw);
    }
    static InetAddress addressOf(byte[] raw) {
        if (raw == null) throw new IllegalArgumentException("Missing IP address");
        try {
            return raw.length == 16 ? Inet6Address.getByAddress(null, raw, -1) : InetAddress.getByAddress(raw);
        } catch (UnknownHostException e) {
            throw new IllegalArgumentException("Invalid IP address length: " + raw.length, e);
        }
    }

    public InetAddress getAddress() { return addressOf(address); }
    public byte[] getRawAddress() { return address.clone(); }
    public int getPrefixLength() { return length; }
    public boolean isIPv4() { return address.length == 4; }
    public boolean isIPv6() { return address.length == 16; }

    private boolean matches(byte[] other) {
        if (other.length != address.length) return false;
        int bytes = length / 8, tail = length % 8;
        for (int i = 0; i < bytes; i++)
            if (address[i] != other[i]) return false;
        return tail == 0 || ((address[bytes] ^ other[bytes]) & (0xff << (8 - tail))) == 0;
    }
    public boolean contains(InetAddress other) { return other != null && matches(other.getAddress()); }
    public boolean containsPrefix(IpPrefix other) { return other != null && length <= other.length && matches(other.address); }
    public static Comparator<IpPrefix> lengthComparator() {
        return (a, b) -> {
            int order = Integer.compare(a.address.length, b.address.length);
            if (order != 0) return order;
            order = Integer.compare(a.length, b.length);
            if (order != 0) return order;
            for (int i = 0; i < a.address.length; i++) {
                order = Integer.compare(a.address[i] & 0xff, b.address[i] & 0xff);
                if (order != 0) return order;
            }
            return 0;
        };
    }
    @Override public boolean equals(Object other) {
        if (!(other instanceof IpPrefix)) return false;
        IpPrefix prefix = (IpPrefix) other;
        return length == prefix.length && Arrays.equals(address, prefix.address);
    }
    @Override public int hashCode() { return 31 * Arrays.hashCode(address) + length; }
    @Override public String toString() { return getAddress().getHostAddress() + "/" + length; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) {
        dest.writeByteArray(address);
        dest.writeInt(length);
    }
    public static final Creator<IpPrefix> CREATOR = new Creator<IpPrefix>() {
        public IpPrefix createFromParcel(Parcel in) { return new IpPrefix(in.createByteArray(), in.readInt()); }
        public IpPrefix[] newArray(int size) { return new IpPrefix[size]; }
    };
}
