package megler.test.lvlclient;

import android.app.Activity;
import android.content.ComponentName;
import android.content.Context;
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

import java.lang.reflect.Method;
import java.security.SecureRandom;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;

/**
 * An app's side of Google Play licensing, as the License Verification Library (com.google.android.vending.licensing) speaks
 * it: the service of com.android.vending bound under com.android.vending.licensing.ILicensingService, checkLicense(nonce,
 * package, listener) one way, and the listener's verifyLicense(responseCode, signedData, signature); and the second version
 * PairIP's check asks (checkLicenseV2(package, listener, extras), answered with a code and a Bundle).
 *
 * Without a Play Store among the phone's apps the bind fails. With one, the test plays the Play Store's side of Megler's
 * files (core/tests/mg_java_tests.c, run_lvlclient): the connection must not come before the Play Store says its service
 * is bound; each answer it writes must reach the listener exactly as written; and a check made after the Play Store let
 * the visit go is a new visit, which this run leaves unanswered for the stand-in Play Store's run (run_lvlstore).
 *
 * First, a step of Megler's Binder: calls passed on from other apps' processes, each its own thread's caller.
 */
public class Main extends Activity {
    private static final String T = "LvlClientTest";
    private static final String ACTION = "com.android.vending.licensing.ILicensingService";
    private static final String LISTENER = "com.android.vending.licensing.ILicenseResultListener";
    private static final String LISTENER_V2 = "com.android.vending.licensing.ILicenseV2ResultListener";

    private int ok, failed;
    private String detail = "";
    private volatile IBinder service;
    /* What was heard, in order: "connected <component>", "verify <code> data=<signedData> sig=<signature>",
       "verify2 <code> LICENSE_DATA=<its value>". */
    private final BlockingQueue<String> heard = new LinkedBlockingQueue<>();
    private final SecureRandom random = new SecureRandom();

    /* LVL's ResultListener, as its stub reads the call. */
    private final IBinder listener = new Binder() {
        @Override
        protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (code != 1) return super.onTransact(code, data, reply, flags);
            data.enforceInterface(LISTENER);
            int answer = data.readInt();
            String signedData = data.readString(), signature = data.readString();
            heard.add("verify " + answer + " data=" + signedData + " sig=" + signature);
            return true;
        }
    };

    /* PairIP's listener of the second version. */
    private final IBinder listenerV2 = new Binder() {
        @Override
        protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (code != 1) return super.onTransact(code, data, reply, flags);
            data.enforceInterface(LISTENER_V2);
            int answer = data.readInt();
            Bundle b = data.readInt() != 0 ? Bundle.CREATOR.createFromParcel(data) : null;
            heard.add("verify2 " + answer + " LICENSE_DATA=" + (b != null ? b.getString("LICENSE_DATA") : null));
            return true;
        }
    };

    private final ServiceConnection connection = new ServiceConnection() {
        @Override
        public void onServiceConnected(ComponentName name, IBinder b) {
            service = b;
            heard.add("connected " + name.flattenToString());
        }
        @Override public void onServiceDisconnected(ComponentName name) { heard.add("disconnected"); }
    };

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Log.i(T, "onCreate");
        TextView v = new TextView(this);
        v.setText("Licence client");
        setContentView(v);
        new Thread(this::steps, "steps").start();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        Log.i(T, "onDestroy");
    }

    private interface Step { boolean run() throws Exception; }

    private void step(String name, Step s) {
        boolean good;
        detail = "";
        try {
            good = s.run();
        } catch (Throwable e) {
            Log.e(T, name + " threw", e);
            good = false;
        }
        if (good) ok++;
        else failed++;
        Log.i(T, name + (good ? " ok" : " FAILED " + detail));
    }

    /** What is heard until something that begins with `last`, within `seconds`: all of it, joined with ";". */
    private String until(String last, int seconds) throws InterruptedException {
        long until = SystemClock.elapsedRealtime() + seconds * 1000L;
        StringBuilder all = new StringBuilder();
        for (;;) {
            long left = until - SystemClock.elapsedRealtime();
            String s = left > 0 ? heard.poll(left, TimeUnit.MILLISECONDS) : null;
            if (s == null) return all + (all.length() > 0 ? ";" : "") + "(nothing like \"" + last + "\")";
            all.append(all.length() > 0 ? ";" : "").append(s);
            if (s.startsWith(last)) return all.toString();
        }
    }

    /** checkLicense, as LVL's proxy writes it. */
    private void check(long nonce) throws RemoteException {
        Parcel p = Parcel.obtain();
        try {
            p.writeInterfaceToken(ACTION);
            p.writeLong(nonce);
            p.writeString(getPackageName());
            p.writeStrongBinder(listener);
            service.transact(1, p, null, IBinder.FLAG_ONEWAY);
        } finally {
            p.recycle();
        }
    }

    /** checkLicenseV2, as PairIP's proxy writes it: the package, the listener, and a Bundle of extras. */
    private void checkV2() throws RemoteException {
        Parcel p = Parcel.obtain();
        try {
            p.writeInterfaceToken(ACTION);
            p.writeString(getPackageName());
            p.writeStrongBinder(listenerV2);
            Bundle extras = new Bundle();
            extras.putString("source", "test");
            p.writeInt(1);
            extras.writeToParcel(p, 0);
            service.transact(2, p, null, IBinder.FLAG_ONEWAY);
        } finally {
            p.recycle();
        }
    }

    /** A nonce as LVL makes one, said in the log for the test to find in what Megler wrote. */
    private long nonce(int check) {
        long n = random.nextLong();
        Log.i(T, "check " + check + " nonce=" + n);
        return n;
    }

    private void steps() {
        /*
         * Two calls passed on at once, on two threads, as the Play Store's process passes a split install request on its
         * main thread and a licence check on a thread of its own: each thread is told its own caller, clears and restores it
         * alone, and the rest of the process is told its own uid throughout.
         */
        step("relayed-uid-per-thread", () -> {
            final Method relay = Binder.class.getMethod("meglerCallingUid", int.class);
            final int own = Binder.getCallingUid();
            final CountDownLatch set = new CountDownLatch(2), read = new CountDownLatch(2);
            final int[] seen = new int[5];
            Thread a = new Thread(() -> {
                try {
                    relay.invoke(null, 10101);
                    set.countDown();
                    set.await();
                    seen[0] = Binder.getCallingUid();
                    long token = Binder.clearCallingIdentity();
                    seen[1] = Binder.getCallingUid();
                    Binder.restoreCallingIdentity(token);
                    seen[2] = Binder.getCallingUid();
                    read.countDown();
                    read.await();
                    relay.invoke(null, -1);
                } catch (Exception e) {
                    Log.e(T, "thread a", e);
                }
            });
            Thread b = new Thread(() -> {
                try {
                    set.await(1, TimeUnit.SECONDS);
                    relay.invoke(null, 10202);
                    set.countDown();
                    set.await();
                    seen[3] = Binder.getCallingUid();
                    read.countDown();
                    read.await();
                    relay.invoke(null, -1);
                } catch (Exception e) {
                    Log.e(T, "thread b", e);
                }
            });
            a.start();
            b.start();
            set.await(10, TimeUnit.SECONDS);
            seen[4] = Binder.getCallingUid();
            a.join(10000);
            b.join(10000);
            detail = "own=" + own + " a=" + seen[0] + "/" + seen[1] + "/" + seen[2] + " b=" + seen[3] + " main=" + seen[4] + " after=" + Binder.getCallingUid();
            return seen[0] == 10101 && seen[1] == own && seen[2] == 10101 && seen[3] == 10202 && seen[4] == own && Binder.getCallingUid() == own;
        });
        /* The bind LVL makes: the Play Store's package under the licensing service's action. */
        final boolean bound = bindService(new Intent(ACTION).setPackage("com.android.vending"), connection, Context.BIND_AUTO_CREATE);
        Log.i(T, "bound=" + bound);
        if (!bound) {
            /* No Play Store among the phone's apps: the bind fails, at once, and nothing connects. */
            step("no-store", () -> {
                String got = until("connected", 3);
                detail = got;
                return got.startsWith("(nothing");
            });
        } else {
            /* Not connected before the Play Store says its service is bound (which the test says when this step is over). */
            step("bind-waits", () -> {
                String got = until("connected", 2);
                detail = got;
                return got.startsWith("(nothing");
            });
            /* Told the service's name as the Play Store's manifest has it (the stand-in Play Store's class, here). */
            step("connected", () -> {
                String got = until("connected", 60);
                detail = got;
                return got.equals("connected com.android.vending/megler.test.playstore.Licensing") && service != null;
            });
            /* LICENSED, the signed data and its signature reaching the listener as the Play Store's service gave them. */
            step("licensed", () -> {
                long n = nonce(1);
                check(n);
                String got = until("verify", 60);
                detail = got;
                return got.equals("verify 0 data=0|" + n + "|megler.test.lvlclient|1|test-user|1700000000000 sig=c2lnbmF0dXJl");
            });
            /* NOT_LICENSED, which the Play Store gives with no data: nulls, not empty texts. */
            step("not-licensed", () -> {
                check(nonce(2));
                String got = until("verify", 60);
                detail = got;
                return got.equals("verify 1 data=null sig=null");
            });
            /* The second version: its code and its Bundle. (The test lets the visit go with this answer.) */
            step("v2", () -> {
                checkV2();
                String got = until("verify2", 60);
                detail = got;
                return got.equals("verify2 0 LICENSE_DATA=token-megler.test.lvlclient");
            });
            /*
             * Checks made after the Play Store let the visit go: a new visit, the Play Store asked for again; which this run's
             * test does not answer, so that nothing comes in LVL's ten seconds -- the stand-in Play Store answers them in its
             * own run.
             */
            step("new-visit", () -> {
                check(nonce(4));
                checkV2();
                String got = until("verify", 12);
                detail = got;
                return got.startsWith("(nothing");
            });
            unbindService(connection);
        }
        Log.i(T, "done ok=" + ok + " failed=" + failed);
    }
}
