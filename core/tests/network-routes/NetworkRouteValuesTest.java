import android.net.IpPrefix;
import android.net.LinkAddress;
import android.net.RouteInfo;
import android.os.Parcel;
import android.os.Parcelable;
import java.net.InetAddress;
import java.util.Arrays;

public final class NetworkRouteValuesTest {
    private static void check(boolean value, String detail) {
        if (!value) throw new AssertionError(detail);
    }

    private static void reject(Runnable op) {
        try {
            op.run();
            throw new AssertionError("Invalid address or route accepted");
        } catch (IllegalArgumentException expected) {}
    }

    private static <T extends Parcelable> T roundTrip(T value, Parcelable.Creator<T> creator) {
        Parcel p = Parcel.obtain();
        value.writeToParcel(p, 0);
        p.writeInt(7);
        p.setDataPosition(0);
        T copy = creator.createFromParcel(p);
        check(p.readInt() == 7, "Creator consumed the next field");
        p.recycle();
        return copy;
    }

    public static void main(String[] args) throws Exception {
        byte[] raw = {(byte) 192, 0, 2, (byte) 191};
        IpPrefix v4 = new IpPrefix(raw, 25);
        raw[3] = 0;
        v4.getRawAddress()[3] = 0;
        check(v4.equals(new IpPrefix("192.0.2.128/25")), "Masking or aliasing of IPv4 bytes");
        check(!v4.contains(InetAddress.getByName("192.0.2.127"))
                && v4.contains(InetAddress.getByName("192.0.2.128"))
                && v4.containsPrefix(new IpPrefix("192.0.2.192/26"))
                && !v4.containsPrefix(new IpPrefix("192.0.2.0/24")), "IPv4 partial-byte boundary");
        IpPrefix v6 = new IpPrefix("2001:db8:0:1:ff00::/65");
        check(v6.contains(InetAddress.getByName("2001:db8:0:1:ffff::1"))
                && !v6.contains(InetAddress.getByName("2001:db8:0:1:7fff::1"))
                && !v6.contains(v4.getAddress()), "IPv6 partial-byte or family boundary");
        check(v6.equals(roundTrip(v6, IpPrefix.CREATOR)), "IPv6 prefix parcel");
        IpPrefix mapped = new IpPrefix("::ffff:192.0.2.7/120");
        check(mapped.isIPv6() && mapped.equals(roundTrip(mapped, IpPrefix.CREATOR)), "IPv4-mapped prefix remains IPv6");
        reject(() -> new IpPrefix("localhost/24"));
        reject(() -> new IpPrefix("192.0.02.1/24"));
        reject(() -> new IpPrefix("192.0.2.1/33"));

        InetAddress local = InetAddress.getByName("192.0.2.130");
        LinkAddress link = new LinkAddress(local, 25, 0x20, 0, 17, 40);
        check(link.getAddress().equals(local) && !link.isPreferred() && link.getDeprecationTime() == 17,
                "Link address must keep host bits and nonpreferred flags");
        LinkAddress plain = new LinkAddress("192.0.2.130/25");
        check(link.isSameAddressAs(plain) && !link.equals(plain) && plain.isGlobalPreferred(), "Link address identity");
        check(!new LinkAddress("fd00::1/64").isGlobalPreferred() && !new LinkAddress("fe80::1/64").isGlobalPreferred(),
                "Local IPv6 addresses cannot be globally preferred");
        check(link.equals(roundTrip(link, LinkAddress.CREATOR)), "Link address parcel");
        reject(() -> new LinkAddress("ff02::1/64"));
        reject(() -> new LinkAddress(local, 25, 0, 0, 41, 40));

        InetAddress gateway = InetAddress.getByName("192.0.2.1");
        RouteInfo fallback = new RouteInfo((IpPrefix) null, gateway, "wlan0");
        RouteInfo direct = new RouteInfo(v4, null, "wlan0", RouteInfo.RTN_UNICAST, 1400);
        RouteInfo excluded = new RouteInfo(new IpPrefix("192.0.2.192/26"), RouteInfo.RTN_UNREACHABLE);
        check(fallback.isIPv4Default() && fallback.hasGateway() && !direct.hasGateway()
                && direct.getMtu() == 1400, "Default, connected route, and MTU");
        check(RouteInfo.selectBestRoute(Arrays.asList(fallback, direct, excluded), local) == direct
                && RouteInfo.selectBestRoute(Arrays.asList(fallback, direct, excluded),
                        InetAddress.getByName("192.0.2.210")) == null, "Longest prefix and unreachable precedence");
        check(direct.equals(roundTrip(direct, RouteInfo.CREATOR)), "Route parcel");
        reject(() -> new RouteInfo(v6, gateway));
    }
}
