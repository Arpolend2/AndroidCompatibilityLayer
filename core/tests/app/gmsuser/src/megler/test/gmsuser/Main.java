package megler.test.gmsuser;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.ServiceConnection;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.IBinder;
import android.os.Parcel;
import android.os.SystemClock;
import android.util.Log;
import android.widget.TextView;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/**
 * Reaches the stand-in of Google Play services (gmsstand) in its own process, one step at a time ("GmsUser: <step>: ok"),
 * after a query of their provider on the main thread as the app starts ("GmsUser: main-thread query: ... in N ms"):
 *   bind       their API bound ("megler.test.gmsstand.API" in their package), and called: the caller it sees is this app,
 *              and it runs in their package's process
 *   pending    a PendingIntent of this app's handed to them and sent from there (its broadcast heard here), and one of
 *              theirs given back, made by their package
 *   start      a service of theirs started: it answers with a broadcast for this app
 *   broadcast  a broadcast to their receiver: it answers with one for this app
 *   provider   their provider: rows of every type, who asks (this app), a call's Bundle, an insert, an update, a delete and a
 *              type
 * and says "GmsUser: PASS", or "GmsUser: FAIL <why>".
 */
public class Main extends Activity {
    private static final String TAG = "GmsUser", GMS = "com.google.android.gms";
    private static final long TOKEN = new java.util.Random().nextLong();
    private final CountDownLatch pendingHeard = new CountDownLatch(1), started = new CountDownLatch(1), pong = new CountDownLatch(1);
    private volatile int pendingCode = -1, pongN = -1;
    private volatile long startedToken;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        TextView text = new TextView(this);
        text.setText("Play services user");
        setContentView(text);
        registerReceiver(new BroadcastReceiver() {
            @Override public void onReceive(Context c, Intent i) {
                Log.i(TAG, "heard " + i.getAction());
                if ("megler.test.gmsuser.PENDING".equals(i.getAction())) { pendingCode = "the stand-in".equals(i.getStringExtra("from")) ? 7 : 0; pendingHeard.countDown(); }
                else if ("megler.test.gmsstand.STARTED".equals(i.getAction())) { startedToken = i.getLongExtra("token", 0); started.countDown(); }
                else if ("megler.test.gmsstand.PONG".equals(i.getAction())) { pongN = i.getIntExtra("n", -1); pong.countDown(); }
            }
        }, filter("megler.test.gmsuser.PENDING", "megler.test.gmsstand.STARTED", "megler.test.gmsstand.PONG"));
        // Their provider asked on the main thread as the app starts, as apps do: answered where their process is there by
        // then (asked for at the app's start); not waited for longer than Android lets a main thread stand where it is not.
        long q0 = SystemClock.uptimeMillis();
        Cursor early = getContentResolver().query(Uri.parse("content://com.google.android.gms.standin.rows/early"), null, null, null, null);
        Log.i(TAG, "main-thread query: " + (early == null ? "null" : early.getCount() + " rows") + " in " + (SystemClock.uptimeMillis() - q0) + " ms");
        if (early != null) early.close();
        final long began = SystemClock.uptimeMillis();
        boolean asked = bindService(new Intent("megler.test.gmsstand.API").setPackage(GMS), new ServiceConnection() {
            boolean once;
            @Override public void onServiceConnected(ComponentName name, IBinder b) {
                Log.i(TAG, "connected to " + name.flattenToShortString() + " in " + (SystemClock.uptimeMillis() - began) + " ms: " + b);
                if (once) return;
                once = true;
                new Thread(() -> steps(b), "gmsuser-steps").start();
            }
            @Override public void onServiceDisconnected(ComponentName name) { Log.i(TAG, "disconnected from " + name.flattenToShortString()); }
        }, BIND_AUTO_CREATE);
        Log.i(TAG, "bindService: " + asked);
    }

    private static IntentFilter filter(String... actions) {
        IntentFilter f = new IntentFilter();
        for (String a : actions) f.addAction(a);
        return f;
    }

    private void fail(String why) { Log.e(TAG, "FAIL " + why); }

    private void steps(IBinder b) {
        try {
            Parcel d = Parcel.obtain(), r = Parcel.obtain();
            b.transact(1, d, r, 0);
            int uid = r.readInt();
            String pkg = r.readString();
            long token = r.readLong();
            d.recycle(); r.recycle();
            if (uid != android.os.Process.myUid() || !GMS.equals(pkg) || token == TOKEN) { fail("bind: uid " + uid + ", " + pkg + ", same token " + (token == TOKEN)); return; }
            Log.i(TAG, "bind: ok, their API sees this app's uid " + uid + " from their own process");

            PendingIntent mine = PendingIntent.getBroadcast(this, 0, new Intent("megler.test.gmsuser.PENDING").setPackage(getPackageName()), 0);
            d = Parcel.obtain(); r = Parcel.obtain();
            d.writeParcelable(mine, 0);
            b.transact(2, d, r, 0);
            String sawCreator = r.readString();
            PendingIntent theirs = r.readParcelable(PendingIntent.class.getClassLoader());
            d.recycle(); r.recycle();
            if (!pendingHeard.await(20, TimeUnit.SECONDS) || pendingCode != 7) { fail("pending: this app's PendingIntent not heard (" + pendingCode + ")"); return; }
            if (!getPackageName().equals(sawCreator) || theirs == null || !GMS.equals(theirs.getCreatorPackage())) {
                fail("pending: they saw " + sawCreator + ", theirs " + (theirs == null ? null : theirs.getCreatorPackage())); return;
            }
            Log.i(TAG, "pending: ok, sent from their process and heard here; theirs made by " + theirs.getCreatorPackage());

            startService(new Intent("megler.test.gmsstand.START").setPackage(GMS).putExtra("client", getPackageName()));
            if (!started.await(20, TimeUnit.SECONDS) || startedToken != token) { fail("start: " + started.getCount() + " " + startedToken); return; }
            Log.i(TAG, "start: ok, their service answered from their process");

            sendBroadcast(new Intent("megler.test.gmsstand.PING").setPackage(GMS).putExtra("client", getPackageName()).putExtra("n", 41));
            if (!pong.await(20, TimeUnit.SECONDS) || pongN != 42) { fail("broadcast: " + pongN); return; }
            Log.i(TAG, "broadcast: ok, their receiver answered");

            Uri rows = Uri.parse("content://com.google.android.gms.standin.rows/x");
            Cursor c = getContentResolver().query(rows, null, "sel", null, null);
            if (c == null || c.getCount() != 2 || !c.moveToFirst()) { fail("provider: " + c); return; }
            String name = c.getString(0), caller = c.getString(5);
            long n = c.getLong(1);
            double f = c.getDouble(2);
            byte[] blob = c.getBlob(3);
            boolean none = c.isNull(4);
            c.moveToNext();
            String second = c.getString(0) + "/" + c.getString(5);
            c.close();
            if (!"one".equals(name) || n != 1 || f != 1.5 || blob == null || blob.length != 3 || !none || !getPackageName().equals(caller) || !"two/sel".equals(second)) {
                fail("provider: " + name + " " + n + " " + f + " " + (blob == null ? null : blob.length) + " " + none + " " + caller + " " + second); return;
            }
            Bundle extras = new Bundle();
            extras.putInt("x", 5);
            Bundle answer = getContentResolver().call(rows, "m", "a", extras);
            ContentValues v = new ContentValues();
            v.put("n", 9);
            Uri made = getContentResolver().insert(rows, v);
            int updated = getContentResolver().update(rows, v, null, null), deleted = getContentResolver().delete(rows, null, null);
            String type = getContentResolver().getType(rows);
            if (answer == null || !"m".equals(answer.getString("method")) || answer.getInt("got") != 5 || !getPackageName().equals(answer.getString("caller"))
                    || made == null || !made.toString().endsWith("/x/9") || updated != 1 || deleted != 3 || !"vnd.android.cursor.dir/megler.rows".equals(type)) {
                fail("provider: call " + answer + ", insert " + made + ", update " + updated + ", delete " + deleted + ", type " + type); return;
            }
            Log.i(TAG, "provider: ok, rows of every type and the caller, a call, an insert, an update, a delete and a type");
            Log.i(TAG, "PASS");
        } catch (Throwable t) {
            Log.e(TAG, "FAIL " + t, t);
        }
    }
}
