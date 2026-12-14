import android.content.Intent;
import android.net.wifi.sharedconnectivity.app.HotspotNetwork;
import android.net.wifi.sharedconnectivity.app.HotspotNetworkConnectionStatus;
import android.net.wifi.sharedconnectivity.app.KnownNetwork;
import android.net.wifi.sharedconnectivity.app.KnownNetworkConnectionStatus;
import android.net.wifi.sharedconnectivity.app.NetworkProviderInfo;
import android.net.wifi.sharedconnectivity.app.SharedConnectivitySettingsState;
import android.net.wifi.sharedconnectivity.service.SharedConnectivityService;
import android.os.IBinder;
import android.os.Parcel;
import android.os.Parcelable;
import java.util.Collections;

public final class SharedConnectivityTest {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static <T extends Parcelable> void roundTrip(T value, Parcelable.Creator<T> creator) {
        Parcel p = Parcel.obtain();
        try {
            value.writeToParcel(p, 0);
            p.setDataPosition(0);
            check(value.equals(creator.createFromParcel(p)) && p.dataPosition() == p.dataSize(),
                    "parcel round trip for " + value.getClass().getSimpleName());
        } finally {
            p.recycle();
        }
    }

    public static void main(String[] args) throws Exception {
        NetworkProviderInfo device = new NetworkProviderInfo.Builder("Phone", "Aurora")
                .setBatteryPercentage(75).build();
        HotspotNetwork hotspot = new HotspotNetwork.Builder().setDeviceId(4).setNetworkProviderInfo(device)
                .setNetworkName("Mobile data").setHostNetworkType(HotspotNetwork.NETWORK_TYPE_CELLULAR)
                .setHotspotSsid("device-hotspot").addHotspotSecurityType(2).build();
        KnownNetwork known = new KnownNetwork.Builder().setNetworkSource(KnownNetwork.NETWORK_SOURCE_NEARBY_SELF)
                .setSsid("Home").setNetworkProviderInfo(device).addSecurityType(2).build();
        HotspotNetworkConnectionStatus hotspotStatus = new HotspotNetworkConnectionStatus.Builder()
                .setStatus(HotspotNetworkConnectionStatus.CONNECTION_STATUS_ENABLING_HOTSPOT).setHotspotNetwork(hotspot).build();
        KnownNetworkConnectionStatus knownStatus = new KnownNetworkConnectionStatus.Builder()
                .setStatus(KnownNetworkConnectionStatus.CONNECTION_STATUS_SAVED).setKnownNetwork(known).build();
        SharedConnectivitySettingsState settings = new SharedConnectivitySettingsState.Builder()
                .setInstantTetherEnabled(true).build();
        roundTrip(device, NetworkProviderInfo.CREATOR);
        roundTrip(hotspot, HotspotNetwork.CREATOR);
        roundTrip(known, KnownNetwork.CREATOR);
        roundTrip(hotspotStatus, HotspotNetworkConnectionStatus.CREATOR);
        roundTrip(knownStatus, KnownNetworkConnectionStatus.CREATOR);
        roundTrip(settings, SharedConnectivitySettingsState.CREATOR);

        SharedConnectivityService service = new SharedConnectivityService() {
            @Override public void onConnectHotspotNetwork(HotspotNetwork network) { throw new AssertionError("connected a hotspot"); }
            @Override public void onDisconnectHotspotNetwork(HotspotNetwork network) { throw new AssertionError("disconnected a hotspot"); }
            @Override public void onConnectKnownNetwork(KnownNetwork network) { throw new AssertionError("connected a known network"); }
            @Override public void onForgetKnownNetwork(KnownNetwork network) { throw new AssertionError("forgot a known network"); }
        };
        service.setHotspotNetworks(Collections.singletonList(hotspot));
        service.setKnownNetworks(Collections.singletonList(known));
        service.updateHotspotNetworkConnectionStatus(hotspotStatus);
        service.updateKnownNetworkConnectionStatus(knownStatus);
        service.setSettingsState(settings);
        check(!SharedConnectivityService.areHotspotNetworksEnabledForService(service)
                && !SharedConnectivityService.areKnownNetworksEnabledForService(service), "no configured shared connectivity backend");
        IBinder binder = service.onBind(new Intent());
        check("android.net.wifi.sharedconnectivity.service.ISharedConnectivityService".equals(binder.getInterfaceDescriptor()),
                "service binder has the interface descriptor");
        try {
            new KnownNetwork.Builder().setNetworkSource(KnownNetwork.NETWORK_SOURCE_NEARBY_SELF)
                    .setSsid("Unknown device").addSecurityType(2).build();
            throw new AssertionError("nearby networks require a provider");
        } catch (IllegalArgumentException expected) {}
    }
}
