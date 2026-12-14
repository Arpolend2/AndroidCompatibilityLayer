import android.net.ConnectivityManager;
import android.net.Network;
import android.os.Parcel;
import megler.NetworkNative;

public final class NetworkHandleTest {
    private static void check(boolean ok, String detail) {
        if (!ok) throw new AssertionError(detail);
    }

    private static void reject(long handle) {
        try {
            Network.fromNetworkHandle(handle);
            throw new AssertionError("Accepted invalid handle " + Long.toHexString(handle));
        } catch (IllegalArgumentException expected) {}
    }

    public static void main(String[] args) {
        NetworkNative.snapshot = 6; // Connected Wi-Fi on the host.
        ConnectivityManager manager = new ConnectivityManager();
        Network live = manager.getActiveNetwork();
        check(live != null && live.getNetworkHandle() == 0x64cafed00dL, "Default handle");
        Network roundTrip = Network.fromNetworkHandle(live.getNetworkHandle());
        check(roundTrip != live && roundTrip.equals(live) && roundTrip.hashCode() == live.hashCode(), "ID equality");
        check(manager.getNetworkInfo(roundTrip) != null && manager.getNetworkCapabilities(roundTrip) != null
                && manager.getLinkProperties(roundTrip) != null, "Reconstructed active network was not recognized");
        Network other = new Network(101);
        check(manager.getNetworkInfo(other) == null && manager.getNetworkCapabilities(other) == null
                && manager.getLinkProperties(other) == null, "Unknown network resolved to the default");
        NetworkNative.snapshot = 1; // Offline; a decoded value is not a live network.
        check(manager.getActiveNetwork() == null && manager.getNetworkCapabilities(roundTrip) == null, "Offline network exposed");
        Network copied = new Network(Network.fromNetworkHandle(0x65cafed00dL));
        check(copied.equals(other) && copied.getNetIdForResolv() == 101 && copied.getNetworkHandle() == 0x65cafed00dL,
                "Nondefault ID was not preserved");
        check(new Network(0).getNetworkHandle() == 0, "Unset network handle");
        reject(0);
        reject(100);
        reject(0x64cafed00cL);
        reject(0xcafed00dL);

        Parcel p = Parcel.obtain();
        other.writeToParcel(p, 0);
        p.writeInt(7);
        p.setDataPosition(0);
        check(Network.CREATOR.createFromParcel(p).equals(other) && p.readInt() == 7, "Parcel must hold exactly one ID");
        p.recycle();
    }
}
