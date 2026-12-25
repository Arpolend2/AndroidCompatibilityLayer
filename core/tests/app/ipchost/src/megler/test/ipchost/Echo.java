package megler.test.ipchost;

import android.app.Service;
import android.content.Intent;
import android.os.Binder;
import android.os.Bundle;
import android.os.IBinder;
import android.os.Parcel;
import android.os.RemoteException;
import android.util.Log;

/**
 * The service the client binds from its own process (megler.test.ipcclient), its transactions by hand:
 *   1 echo        a string back as "echo:<it>", and the caller's uid as this process sees it (Binder.getCallingUid)
 *   2 listen      a binder of the client's kept; from a thread of this process, a call to it (1, "hello from the host")
 *                 and three one-way calls (2, 1..3), in order
 *   3 nested      a binder of the client's called inside this transaction (3, "nested"), its answer given back
 *   4 bundle      a Bundle back with a string, an int[] and this service's own binder in it
 *   5 process     this process's package and a number it chose at random as it started (Megler's Process.myPid is one
 *                 number for every app)
 *   6 exit        (one-way) this process ends 200 ms later
 */
public class Echo extends Service {
    private static final String TAG = "IpcHost", DESCRIPTOR = "megler.test.ipchost.IEcho";
    private static final long TOKEN = new java.util.Random().nextLong();
    private final Binder binder = new Binder() {
        @Override protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (code == INTERFACE_TRANSACTION) { reply.writeString(DESCRIPTOR); return true; }
            data.enforceInterface(DESCRIPTOR);
            switch (code) {
            case 1: {
                String s = data.readString();
                reply.writeNoException();
                reply.writeString("echo:" + s);
                reply.writeInt(Binder.getCallingUid());
                return true;
            }
            case 2: {
                final IBinder cb = data.readStrongBinder();
                reply.writeNoException();
                new Thread(() -> {
                    try {
                        Parcel d = Parcel.obtain(), r = Parcel.obtain();
                        d.writeString("hello from the host");
                        cb.transact(1, d, r, 0);
                        Log.i(TAG, "the client's callback answered: " + r.readString());
                        d.recycle(); r.recycle();
                        for (int k = 1; k <= 3; k++) {
                            Parcel o = Parcel.obtain();
                            o.writeInt(k);
                            cb.transact(2, o, null, FLAG_ONEWAY);
                            o.recycle();
                        }
                    } catch (RemoteException e) { Log.e(TAG, "calling the client back", e); }
                }, "ipchost-callback").start();
                return true;
            }
            case 3: {
                IBinder cb = data.readStrongBinder();
                Parcel d = Parcel.obtain(), r = Parcel.obtain();
                d.writeString("nested");
                cb.transact(3, d, r, 0);
                String got = r.readString();
                d.recycle(); r.recycle();
                reply.writeNoException();
                reply.writeString("inside:" + got);
                return true;
            }
            case 4: {
                Bundle b = new Bundle();
                b.putString("word", "bundled");
                b.putIntArray("numbers", new int[] { 4, 5, 6 });
                b.putBinder("service", this);
                reply.writeNoException();
                reply.writeBundle(b);
                return true;
            }
            case 5:
                reply.writeNoException();
                reply.writeString(getPackageName());
                reply.writeLong(TOKEN);
                return true;
            case 6:
                Log.i(TAG, "asked to end");
                new Thread(() -> { android.os.SystemClock.sleep(200); android.os.Process.killProcess(android.os.Process.myPid()); System.exit(0); }).start();
                return true;
            }
            return super.onTransact(code, data, reply, flags);
        }
    };

    @Override public IBinder onBind(Intent intent) {
        Log.i(TAG, "bound for " + intent);
        return binder;
    }
}
