package megler;

public final class NetworkNative {
    private NetworkNative() {}
    public static native int state();
    public static native long snapshot(); // Last network ID above the state bits.
    // Guest interface name, MTU, IPv4/IPv6 default gateways (null when absent), then CIDRs and bare DNS literals.
    public static native String[] linkInfo(int netId);
}
