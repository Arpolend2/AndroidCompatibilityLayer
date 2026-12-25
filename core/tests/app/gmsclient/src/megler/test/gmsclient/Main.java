package megler.test.gmsclient;

import android.app.Activity;
import android.content.ComponentName;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.Bundle;
import android.os.IBinder;
import android.os.Parcel;
import android.os.SystemClock;
import android.util.Log;
import android.widget.TextView;

/**
 * Binds Google Play services' advertising ID service as an app's AdvertisingIdClient does, and asks it for the ID (its
 * transaction 1, getId) and whether tracking is limited (2, isLimitAdTrackingEnabled); then stays, so that what their
 * services cost in this process can be read off the memory census.
 */
public class Main extends Activity {
    private static final String TAG = "GmsClientTest";
    private static final String DESCRIPTOR = "com.google.android.gms.ads.identifier.internal.IAdvertisingIdService";

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        TextView text = new TextView(this);
        text.setText("GMS client");
        setContentView(text);
        final long began = SystemClock.uptimeMillis();
        Intent i = new Intent("com.google.android.gms.ads.identifier.service.START").setPackage("com.google.android.gms");
        boolean bound = bindService(i, new ServiceConnection() {
            @Override public void onServiceConnected(ComponentName name, final IBinder binder) {
                Log.i(TAG, "bound " + name.flattenToShortString() + " in " + (SystemClock.uptimeMillis() - began) + " ms");
                new Thread(() -> ask(binder), "gmsclient-ask").start();
            }
            @Override public void onServiceDisconnected(ComponentName name) { Log.i(TAG, "disconnected " + name.flattenToShortString()); }
        }, BIND_AUTO_CREATE);
        Log.i(TAG, "bindService: " + bound);
    }

    private static void ask(IBinder binder) {
        Parcel data = Parcel.obtain(), reply = Parcel.obtain();
        try {
            long t0 = SystemClock.uptimeMillis();
            data.writeInterfaceToken(DESCRIPTOR);
            binder.transact(1, data, reply, 0);
            reply.readException();
            String id = reply.readString();
            Log.i(TAG, "getId: " + (id == null ? "null" : id.length() + " characters") + " in " + (SystemClock.uptimeMillis() - t0) + " ms");
            data.recycle(); reply.recycle();
            data = Parcel.obtain(); reply = Parcel.obtain();
            data.writeInterfaceToken(DESCRIPTOR);
            data.writeInt(1);
            binder.transact(2, data, reply, 0);
            reply.readException();
            Log.i(TAG, "isLimitAdTrackingEnabled: " + (reply.readInt() != 0));
        } catch (Throwable t) {
            Log.e(TAG, "asking the service", t);
        } finally {
            data.recycle(); reply.recycle();
        }
    }
}
