package megler;

import android.app.Application;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.net.ConnectivityManager;
import android.net.NetworkInfo;
import android.net.wifi.WifiManager;
import android.os.Handler;
import android.os.Looper;
import android.os.Parcel;
import java.lang.reflect.Field;
import java.util.ArrayList;

public final class NetworkBroadcastTest {
    private static final String CONNECTIVITY = ConnectivityManager.CONNECTIVITY_ACTION;
    private static final String WIFI = WifiManager.NETWORK_STATE_CHANGED_ACTION;
    private static final ArrayList<Intent> manifest = new ArrayList<>();

    public static final class ManifestReceiver extends BroadcastReceiver {
        @Override public void onReceive(Context context, Intent intent) { manifest.add(intent); }
    }

    private static void require(boolean value, String detail) {
        if (!value) throw new AssertionError(detail);
    }

    private static NetworkInfo info(Intent intent) {
        return (NetworkInfo) intent.getParcelableExtra(ConnectivityManager.EXTRA_NETWORK_INFO);
    }

    private static void expect(Intent intent, String action, int type, boolean connected) {
        require(action.equals(intent.getAction()), "expected action " + action + ", got " + intent);
        NetworkInfo value = info(intent);
        require(value != null && value.getType() == type && value.isConnected() == connected,
                "wrong network info for " + action);
    }

    private static void drain(Looper looper, int count) {
        boolean[] sentinel = { false };
        new Handler(looper).post(() -> sentinel[0] = true);
        for (int i = 0; i < count; i++) {
            Handler.runNext(looper);
            require(!sentinel[0], "too few queued broadcasts");
        }
        Handler.runNext(looper);
        require(sentinel[0], "unexpected queued broadcast");
    }

    private static void tick(int state, int id) {
        NetworkNative.publish(state, id);
        Handler.runNext(Looper.TIMER);
    }

    private static void networkInfoParcel() {
        NetworkInfo created = new NetworkInfo(ConnectivityManager.TYPE_MOBILE, 13, "MOBILE", "LTE");
        require(created.getState() == NetworkInfo.State.UNKNOWN && !created.isAvailable(), "initial NetworkInfo state");
        created.setDetailedState(NetworkInfo.DetailedState.AUTHENTICATING, "reason", "extra");
        created.setIsAvailable(true);
        created.setRoaming(true);
        created.setFailover(true);
        Parcel p = Parcel.obtain();
        try {
            created.writeToParcel(p, 0);
            p.setDataPosition(0);
            NetworkInfo copy = NetworkInfo.CREATOR.createFromParcel(p);
            require(copy.isConnectedOrConnecting() && !copy.isConnected() &&
                    copy.getDetailedState() == NetworkInfo.DetailedState.AUTHENTICATING &&
                    copy.isAvailable() && copy.isRoaming() && copy.isFailover() &&
                    copy.getSubtype() == 13 && "LTE".equals(copy.getSubtypeName()) &&
                    "reason".equals(copy.getReason()) && "extra".equals(copy.getExtraInfo()) &&
                    p.dataAvail() == 0, "NetworkInfo parcel lost state");
        } finally { p.recycle(); }
    }

    public static void main(String[] args) throws Exception {
        networkInfoParcel();
        String pkg = "megler.test.network";
        Native.setPackageName(pkg);
        AppRunner.app = new Application() { @Override public String getPackageName() { return pkg; } };
        Field read = Manifest.class.getDeclaredField("sRead");
        read.setAccessible(true);
        read.setBoolean(null, true);
        Manifest.packageName = pkg;
        Manifest.targetSdk = 34;
        Manifest.Component component = new Manifest.Component();
        component.kind = "receiver";
        component.name = ManifestReceiver.class.getName();
        Manifest.Filter filters = new Manifest.Filter();
        filters.actions.add(CONNECTIVITY);
        filters.actions.add(WIFI);
        component.filters.add(filters);
        Manifest.receivers.add(component);

        NetworkNative.publish(1, 100);
        Broadcasts.startNetworkUpdates(new Handler(Looper.TIMER));
        Looper dynamic = new Looper();
        ArrayList<Intent> events = new ArrayList<>();
        BroadcastReceiver receiver = new BroadcastReceiver() {
            @Override public void onReceive(Context context, Intent intent) { events.add(intent); }
        };
        IntentFilter filter = new IntentFilter(CONNECTIVITY);
        filter.addAction(WIFI);
        Intent sticky = Broadcasts.register(AppRunner.app, receiver, filter, new Handler(dynamic));
        expect(sticky, CONNECTIVITY, ConnectivityManager.TYPE_NONE, false);
        info(sticky).setDetailedState(NetworkInfo.DetailedState.CONNECTED, null, null);
        drain(dynamic, 2);
        expect(events.get(0), CONNECTIVITY, ConnectivityManager.TYPE_NONE, false);
        expect(events.get(1), WIFI, ConnectivityManager.TYPE_WIFI, false);
        events.clear();

        tick(2 | 4 | 32, 101);
        drain(dynamic, 2);
        drain(Looper.MAIN, 0);
        expect(events.get(0), CONNECTIVITY, ConnectivityManager.TYPE_WIFI, true);
        expect(events.get(1), WIFI, ConnectivityManager.TYPE_WIFI, true);
        require(events.get(0).getIntExtra(ConnectivityManager.EXTRA_INET_CONDITION, -1) == 0,
                "unvalidated Wi-Fi reported Internet");
        events.clear();

        tick(2 | 4 | 32 | 64, 101);
        drain(dynamic, 0);
        require(Broadcasts.connectivity().getIntExtra(ConnectivityManager.EXTRA_INET_CONDITION, -1) == 100,
                "sticky state did not update after validation");
        tick(0, 101);
        drain(dynamic, 0);

        Manifest.targetSdk = 24;
        tick(2 | 8 | 32 | 64 | 2048, 102);
        drain(dynamic, 3);
        drain(Looper.MAIN, 1);
        expect(events.get(0), CONNECTIVITY, ConnectivityManager.TYPE_WIFI, false);
        expect(events.get(1), CONNECTIVITY, ConnectivityManager.TYPE_MOBILE, true);
        require(info(events.get(1)).isRoaming(), "host-reported roaming not reflected in NetworkInfo");
        expect(events.get(2), WIFI, ConnectivityManager.TYPE_WIFI, false);
        require(events.get(0).getBooleanExtra(ConnectivityManager.EXTRA_IS_FAILOVER, false)
                && info(events.get(0)).isFailover() && !info(events.get(1)).isFailover()
                && !events.get(0).hasExtra(ConnectivityManager.EXTRA_NO_CONNECTIVITY) &&
                ((NetworkInfo) events.get(0).getParcelableExtra(ConnectivityManager.EXTRA_OTHER_NETWORK_INFO)).isConnected(),
                "replacement did not report failover");
        info(events.get(2)).setDetailedState(NetworkInfo.DetailedState.CONNECTED, null, null);
        expect(manifest.get(0), WIFI, ConnectivityManager.TYPE_WIFI, false);
        events.clear();

        Manifest.targetSdk = 23;
        tick(1, 102);
        Broadcasts.unregister(receiver);
        drain(dynamic, 1);
        drain(Looper.MAIN, 1);
        require(events.isEmpty(), "unregistered receiver heard a queued broadcast");
        expect(manifest.get(1), CONNECTIVITY, ConnectivityManager.TYPE_MOBILE, false);
        require(manifest.get(1).getBooleanExtra(ConnectivityManager.EXTRA_NO_CONNECTIVITY, false),
                "lost default link did not report no connectivity");
        require(info(manifest.get(1)).isRoaming() && !info(manifest.get(1)).isFailover(), "lost link metadata");
        expect(Broadcasts.connectivity(), CONNECTIVITY, ConnectivityManager.TYPE_MOBILE, false);
        require(!Broadcasts.hasBackgroundWork(), "network delivery left background work pending");
        System.out.println("Network broadcasts: sticky, failover, validation, unregister and manifest SDK rules");
    }
}
