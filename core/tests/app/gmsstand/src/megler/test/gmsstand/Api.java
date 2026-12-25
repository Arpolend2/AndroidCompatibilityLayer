package megler.test.gmsstand;

import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.os.Binder;
import android.os.IBinder;
import android.os.Parcel;
import android.util.Log;

/**
 * The stand-in's bound API, its transactions by hand:
 *   1  the caller as this process sees it: its uid (Binder.getCallingUid), and this process's package and a number it chose
 *   2  a PendingIntent of the client's sent from here (the client hears its broadcast), and one of this process's given back
 */
public class Api extends Service {
    static final String TAG = "GmsStand";
    static final long TOKEN = new java.util.Random().nextLong();
    private final Binder binder = new Binder() {
        @Override protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) {
            switch (code) {
            case 1:
                reply.writeInt(Binder.getCallingUid());
                reply.writeString(getPackageName());
                reply.writeLong(TOKEN);
                return true;
            case 2: {
                PendingIntent theirs = data.readParcelable(PendingIntent.class.getClassLoader());
                Log.i(TAG, "the client's PendingIntent, made by " + (theirs == null ? null : theirs.getCreatorPackage()));
                try {
                    if (theirs != null) theirs.send(Api.this, 7, new Intent().putExtra("from", "the stand-in"));
                } catch (PendingIntent.CanceledException e) { Log.e(TAG, "the client's PendingIntent was canceled", e); }
                PendingIntent mine = PendingIntent.getBroadcast(Api.this, 0, new Intent("megler.test.gmsstand.PING").setPackage(getPackageName()), 0);
                reply.writeString(theirs == null ? null : theirs.getCreatorPackage());
                reply.writeParcelable(mine, 0);
                return true;
            }
            }
            return false;
        }
    };
    @Override public IBinder onBind(Intent intent) {
        Log.i(TAG, "bound for " + intent + " in " + getPackageName() + "'s own process");
        return binder;
    }
}
