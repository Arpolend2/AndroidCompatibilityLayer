package megler.test.playstore;

import android.app.Service;
import android.content.Intent;
import android.os.Binder;
import android.os.Bundle;
import android.os.IBinder;
import android.os.Looper;
import android.os.Parcel;
import android.os.RemoteException;
import android.util.Log;

import java.util.Arrays;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * The stand-in Play Store's licensing service: ILicensingService as the Play Store's own answers it
 * (com.google.android.finsky.services.LicensingService of Play Store 53.7, read for docs/PLAY-LICENSING.md) -- transaction 1
 * checkLicense(nonce, package, listener), 2 checkLicenseV2(package, listener, extras).
 *
 * On the calling thread it asks whose call this is, as the Play Store does before anything else: the packages of
 * Binder.getCallingUid must have the package the call names, else the answer is ERROR_NON_MATCHING_UID (0x103) for the
 * first version and an error for the second. It says whether it was called off the main thread: the Play Store's service
 * blocks its caller while its libraries load, which must not be the main thread. The answer, from a thread of its own as
 * the Play Store's comes from its network's: LICENSED, with signed data that names the nonce, the package and its version as
 * the package manager tells them -- a test's text, signed by no one -- and for the second version a token in LICENSE_DATA.
 */
public class Licensing extends Service {
    private static final String T = Main.T;
    private static final String SERVICE = "com.android.vending.licensing.ILicensingService";
    private static final String LISTENER = "com.android.vending.licensing.ILicenseResultListener";
    private static final String LISTENER_V2 = "com.android.vending.licensing.ILicenseV2ResultListener";
    private static final int LICENSED = 0, ERROR_NON_MATCHING_UID = 0x103, V2_ERROR = 4;

    private final ExecutorService network = Executors.newSingleThreadExecutor();

    @Override
    public IBinder onBind(Intent intent) {
        Log.i(T, "licensing bound action=" + intent.getAction());
        return binder;
    }

    private boolean callerOwns(String pkg) {
        String[] own = getPackageManager().getPackagesForUid(Binder.getCallingUid());
        return pkg != null && own != null && Arrays.asList(own).contains(pkg);
    }

    private final IBinder binder = new Binder() {
        @Override
        protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (code != 1 && code != 2) return super.onTransact(code, data, reply, flags);
            data.enforceInterface(SERVICE);
            final boolean offMain = Looper.myLooper() != Looper.getMainLooper();
            if (code == 1) {
                final long nonce = data.readLong();
                final String pkg = data.readString();
                final IBinder listener = data.readStrongBinder();
                final boolean owns = callerOwns(pkg);
                Log.i(T, "checkLicense package=" + pkg + " nonce=" + nonce + " caller-owns=" + owns + " off-main=" + offMain);
                network.execute(() -> {
                    try {
                        int version = getPackageManager().getPackageInfo(pkg, 0).versionCode;
                        Parcel p = Parcel.obtain();
                        p.writeInterfaceToken(LISTENER);
                        if (owns) {
                            p.writeInt(LICENSED);
                            p.writeString("0|" + nonce + "|" + pkg + "|" + version + "|store-user|1700000000000");
                            p.writeString("c3RvcmUtc2lnbmF0dXJl");
                        } else {
                            p.writeInt(ERROR_NON_MATCHING_UID);
                            p.writeString(null);
                            p.writeString(null);
                        }
                        listener.transact(1, p, null, IBinder.FLAG_ONEWAY);
                        p.recycle();
                    } catch (Exception e) {
                        Log.e(T, "licensing: the answer failed", e);
                    }
                });
                return true;
            }
            final String pkg = data.readString();
            final IBinder listener = data.readStrongBinder();
            final Bundle extras = data.readInt() != 0 ? Bundle.CREATOR.createFromParcel(data) : null;
            final boolean owns = callerOwns(pkg);
            Log.i(T, "checkLicenseV2 package=" + pkg + " extras=" + (extras != null ? extras.getString("source") : null) + " caller-owns=" + owns + " off-main=" + offMain);
            network.execute(() -> {
                try {
                    Parcel p = Parcel.obtain();
                    p.writeInterfaceToken(LISTENER_V2);
                    p.writeInt(owns ? LICENSED : V2_ERROR);
                    Bundle b = new Bundle();
                    if (owns) b.putString("LICENSE_DATA", "store-token-" + pkg);
                    p.writeInt(1);
                    b.writeToParcel(p, 0);
                    listener.transact(1, p, null, IBinder.FLAG_ONEWAY);
                    p.recycle();
                } catch (Exception e) {
                    Log.e(T, "licensing: the answer failed", e);
                }
            });
            return true;
        }
    };
}
