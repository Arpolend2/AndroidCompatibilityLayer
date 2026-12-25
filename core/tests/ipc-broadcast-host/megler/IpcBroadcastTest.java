package megler;

import android.app.Application;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.Handler;
import android.os.Looper;
import java.lang.reflect.Field;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

public final class IpcBroadcastTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        CountDownLatch ready = new CountDownLatch(1);
        Thread main = new Thread(() -> {
            Looper.prepareMainLooper();
            ready.countDown();
            Looper.loop();
        });
        main.setDaemon(true);
        main.start();
        check(ready.await(5, TimeUnit.SECONDS), "main looper");

        Field appField = AppRunner.class.getDeclaredField("sApp");
        appField.setAccessible(true);
        Context context = new Application() {
            @Override public String getPackageName() { return Native.packageName(); }
        };
        appField.set(null, context);
        Field read = Manifest.class.getDeclaredField("sRead");
        read.setAccessible(true);
        read.setBoolean(null, true);

        Intent battery = Broadcasts.battery();
        check(battery.getIntExtra("level", -1) == 42 && battery.getIntExtra("voltage", -1) == 3800 &&
                "Li-ion".equals(battery.getStringExtra("technology")), "battery sticky values");

        AtomicInteger exported = new AtomicInteger(), blocked = new AtomicInteger();
        BroadcastReceiver publicReceiver = new BroadcastReceiver() {
            @Override public void onReceive(Context c, Intent i) { exported.incrementAndGet(); }
        };
        BroadcastReceiver privateReceiver = new BroadcastReceiver() {
            @Override public void onReceive(Context c, Intent i) { blocked.incrementAndGet(); }
        };
        BroadcastReceiver permissionReceiver = new BroadcastReceiver() {
            @Override public void onReceive(Context c, Intent i) { blocked.incrementAndGet(); }
        };
        BroadcastReceiver unknownReceiver = new BroadcastReceiver() {
            @Override public void onReceive(Context c, Intent i) { blocked.incrementAndGet(); }
        };
        IntentFilter filter = new IntentFilter("fixture.ipc");
        Broadcasts.register(context, publicReceiver, filter, null, null, Context.RECEIVER_EXPORTED);
        Broadcasts.register(context, privateReceiver, filter, null, null, Context.RECEIVER_NOT_EXPORTED);
        Broadcasts.register(context, permissionReceiver, filter, null, "fixture.permission", Context.RECEIVER_EXPORTED);
        Broadcasts.register(context, unknownReceiver, filter, null, null, 0);

        Broadcasts.sendFromIpc(new Intent("fixture.ipc").setPackage(Native.packageName()), null, null, false);
        CountDownLatch drained = new CountDownLatch(1);
        new Handler(Looper.getMainLooper()).post(drained::countDown);
        check(drained.await(5, TimeUnit.SECONDS), "delivery queue");
        check(exported.get() == 1 && blocked.get() == 0, "only unprotected exported receiver receives IPC");

        boolean rejected = false;
        try { Broadcasts.sendFromIpc(new Intent("fixture.ipc").setPackage("other"), null, null, false); }
        catch (SecurityException expected) { rejected = true; }
        check(rejected, "wrong target rejected");
        rejected = false;
        try { Broadcasts.sendFromIpc(new Intent("android.intent.action.BOOT_COMPLETED").setPackage(Native.packageName()), null, null, false); }
        catch (SecurityException expected) { rejected = true; }
        check(rejected, "protected broadcast rejected");

        Ipc.target = true;
        Intent outgoing = new Intent("fixture.ipc").setPackage("other");
        rejected = false;
        try { Broadcasts.send(context, outgoing, "fixture.permission"); }
        catch (UnsupportedOperationException expected) { rejected = true; }
        check(rejected && Ipc.delivered == 0, "permission-filtered IPC must not silently lose filters");
        rejected = false;
        try { Broadcasts.sendOrdered(context, outgoing, null, null, null, 0, null, null); }
        catch (UnsupportedOperationException expected) { rejected = true; }
        check(rejected && Ipc.delivered == 0, "ordered IPC must not be sent as unordered");
        System.out.println("IPC broadcast checks passed");
    }
}
