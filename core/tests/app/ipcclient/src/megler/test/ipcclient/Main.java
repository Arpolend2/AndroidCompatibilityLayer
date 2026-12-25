package megler.test.ipcclient;

import android.app.Activity;
import android.content.ComponentName;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.Binder;
import android.os.Bundle;
import android.os.IBinder;
import android.os.Parcel;
import android.os.RemoteException;
import android.os.SystemClock;
import android.util.Log;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/**
 * Binds megler.test.ipchost's service from this process and checks, one step at a time ("IpcClient: <step>: ok"):
 *   echo       a call and its answer; the host sees this app's uid as its caller
 *   big        200 KB each way, in many pieces
 *   calls      1000 calls of a few bytes, timed
 *   callback   a binder of this process's handed over; the host calls it from a thread of its own, then three one-way
 *              calls, which come in order
 *   nested     the host calls this process back inside the call this process makes
 *   bundle     a Bundle back with the service's own binder in it: the same proxy object as the service's
 *   process    the service runs in megler.test.ipchost's process, not this one
 *   death      the host ended: the binder's death recipient told, onServiceDisconnected, and a call after fails
 * and says "IpcClient: PASS", or "IpcClient: FAIL <why>".
 */
public class Main extends Activity {
    private static final String TAG = "IpcClient", DESCRIPTOR = "megler.test.ipchost.IEcho";
    private static final long TOKEN = new java.util.Random().nextLong();
    private final CountDownLatch disconnected = new CountDownLatch(1);
    private volatile IBinder service;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        TextView text = new TextView(this);
        text.setText("IPC client");
        setContentView(text);
        final long began = SystemClock.uptimeMillis();
        boolean asked = bindService(new Intent().setComponent(new ComponentName("megler.test.ipchost", "megler.test.ipchost.Echo")),
            new ServiceConnection() {
                @Override public void onServiceConnected(ComponentName name, IBinder b) {
                    Log.i(TAG, "connected to " + name.flattenToShortString() + " in " + (SystemClock.uptimeMillis() - began) + " ms: " + b);
                    if (service != null) return;
                    service = b;
                    new Thread(() -> steps(b), "ipcclient-steps").start();
                }
                @Override public void onServiceDisconnected(ComponentName name) {
                    Log.i(TAG, "disconnected from " + name.flattenToShortString());
                    disconnected.countDown();
                }
            }, BIND_AUTO_CREATE);
        Log.i(TAG, "bindService: " + asked);
    }

    private static Parcel ask() { Parcel p = Parcel.obtain(); p.writeInterfaceToken(DESCRIPTOR); return p; }

    private static String echo(IBinder b, String s, int[] uid) throws RemoteException {
        Parcel d = ask(), r = Parcel.obtain();
        try {
            d.writeString(s);
            b.transact(1, d, r, 0);
            r.readException();
            String got = r.readString();
            if (uid != null) uid[0] = r.readInt();
            return got;
        } finally { d.recycle(); r.recycle(); }
    }

    private void fail(String why) { Log.e(TAG, "FAIL " + why); }

    private void steps(IBinder b) {
        try {
            int[] uid = new int[1];
            String e = echo(b, "hi", uid);
            if (!"echo:hi".equals(e) || uid[0] != android.os.Process.myUid()) { fail("echo: " + e + " uid " + uid[0] + " (mine " + android.os.Process.myUid() + ")"); return; }
            Log.i(TAG, "echo: ok, the host sees uid " + uid[0]);
            if (!"megler.test.ipchost.IEcho".equals(b.getInterfaceDescriptor())) { fail("descriptor " + b.getInterfaceDescriptor()); return; }

            StringBuilder big = new StringBuilder();
            while (big.length() < 100000) big.append("abcdefghij0123456789");
            String bigEcho = echo(b, big.toString(), null);
            if (!("echo:" + big).equals(bigEcho)) { fail("big: " + (bigEcho == null ? "null" : bigEcho.length() + " characters")); return; }
            Log.i(TAG, "big: ok, " + big.length() * 2 + " bytes each way");

            long t0 = System.nanoTime();
            for (int k = 0; k < 1000; k++) if (!("echo:" + k).equals(echo(b, Integer.toString(k), null))) { fail("calls: " + k); return; }
            Log.i(TAG, "calls: ok, 1000 in " + (System.nanoTime() - t0) / 1000000 + " ms, " + (System.nanoTime() - t0) / 1000 / 1000 + " us each");

            final CountDownLatch called = new CountDownLatch(4);
            final ArrayList<Integer> oneway = new ArrayList<>();
            final String[] heard = new String[1];
            final Thread[] nestedOn = new Thread[1];
            Binder cb = new Binder() {
                @Override protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) {
                    if (code == 1) { heard[0] = data.readString(); reply.writeString("heard"); called.countDown(); return true; }
                    if (code == 2) { synchronized (oneway) { oneway.add(data.readInt()); } called.countDown(); return true; }
                    if (code == 3) { nestedOn[0] = Thread.currentThread(); reply.writeString("back:" + data.readString()); return true; }
                    return false;
                }
            };
            Parcel d = ask(), r = Parcel.obtain();
            d.writeStrongBinder(cb);
            b.transact(2, d, r, 0);
            r.readException();
            d.recycle(); r.recycle();
            if (!called.await(20, TimeUnit.SECONDS)) { fail("callback: " + called.getCount() + " calls missing, heard " + heard[0] + ", one-way " + oneway); return; }
            if (!"hello from the host".equals(heard[0]) || !oneway.equals(java.util.Arrays.asList(1, 2, 3))) { fail("callback: heard " + heard[0] + ", one-way " + oneway); return; }
            Log.i(TAG, "callback: ok, heard \"" + heard[0] + "\", one-way calls " + oneway);

            d = ask(); r = Parcel.obtain();
            d.writeStrongBinder(cb);
            b.transact(3, d, r, 0);
            r.readException();
            String nested = r.readString();
            d.recycle(); r.recycle();
            if (!"inside:back:nested".equals(nested) || nestedOn[0] != Thread.currentThread()) {
                fail("nested: " + nested + " on " + (nestedOn[0] == null ? "none" : nestedOn[0].getName())); return;
            }
            Log.i(TAG, "nested: ok, the call back ran on the calling thread");

            d = ask(); r = Parcel.obtain();
            b.transact(4, d, r, 0);
            r.readException();
            Bundle bundle = r.readBundle(getClassLoader());
            d.recycle(); r.recycle();
            IBinder again = bundle == null ? null : bundle.getBinder("service");
            int[] numbers = bundle == null ? null : bundle.getIntArray("numbers");
            if (bundle == null || !"bundled".equals(bundle.getString("word")) || numbers == null || numbers.length != 3 || numbers[2] != 6 || again != b) {
                fail("bundle: " + bundle + " binder " + again + " (the service's " + b + ")"); return;
            }
            Log.i(TAG, "bundle: ok, the service's binder came back as the same proxy");

            d = ask(); r = Parcel.obtain();
            b.transact(5, d, r, 0);
            r.readException();
            String hostPackage = r.readString();
            long token = r.readLong();
            d.recycle(); r.recycle();
            if (!"megler.test.ipchost".equals(hostPackage) || token == TOKEN) { fail("process: " + hostPackage + ", the same token " + (token == TOKEN)); return; }
            Log.i(TAG, "process: ok, the service runs in " + hostPackage + "'s process");

            final CountDownLatch died = new CountDownLatch(1);
            b.linkToDeath(died::countDown, 0);
            d = ask();
            b.transact(6, d, null, IBinder.FLAG_ONEWAY);
            d.recycle();
            if (!died.await(15, TimeUnit.SECONDS) || !disconnected.await(15, TimeUnit.SECONDS)) {
                fail("death: recipient " + (died.getCount() == 0) + ", disconnected " + (disconnected.getCount() == 0)); return;
            }
            boolean failed = false;
            try { echo(b, "late", null); } catch (RemoteException x) { failed = true; }
            if (!failed || b.isBinderAlive()) { fail("death: a call after the end went through"); return; }
            Log.i(TAG, "death: ok, the host ended: recipient told, disconnected, a call after fails");
            Log.i(TAG, "PASS");
        } catch (Throwable t) {
            Log.e(TAG, "FAIL " + t, t);
        }
    }
}
