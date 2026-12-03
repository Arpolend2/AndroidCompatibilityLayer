package megler;

import android.os.Handler;
import android.os.Looper;
import java.io.IOException;

/** Enabled by the native, identity-checked RuntimeManager Task entry, never by guest input. */
final class StandaloneBackgroundDelivery {
    private static native boolean enabled();
    private static native void complete(boolean success);
    private static native boolean requestAlarmWake(long earliest);
    private static boolean wakeHostUnavailable;

    static void alarmsChanged(long earliest) {
        try {
            if (enabled()) {
                long now = System.currentTimeMillis();
                if (earliest > now && earliest - now > PersistentAlarms.IMMINENT_WAKE_WINDOW_MILLIS)
                    android.util.Log.w("ACL", "ACL background: future alarm wake deferred; periodic fallback");
                return;
            }
            if (!requestAlarmWake(earliest) && earliest >= 0)
                android.util.Log.i("ACL", "ACL background: standalone alarm wake host unavailable");
        } catch (UnsatisfiedLinkError unavailable) {
            if (!wakeHostUnavailable) {
                wakeHostUnavailable = true;
                android.util.Log.i("ACL", "ACL background: native alarm wake host unavailable");
            }
        }
    }

    static void started() {
        boolean task;
        try { task = enabled(); }
        catch (UnsatisfiedLinkError unavailable) {
            android.util.Log.i("ACL", "ACL background: native task host unavailable");
            return;
        }
        if (!task) return;
        Handler main = new Handler(Looper.getMainLooper());
        Runnable delivery = new Runnable() {
            private boolean done;
            private void finish(boolean success) {
                done = true;
                complete(success);
            }
            @Override public void run() {
                if (done) return;
                try {
                    int pendingFcm = SharedMicrogClientStartup.pullPendingDeliveries();
                    if (SharedMicrogClientStartup.pendingDeliveryFailed()) { finish(false); return; }
                    // RuntimeManager may wake slightly early; keep imminent restored timers alive.
                    if (pendingFcm == 0 && !PersistentAlarms.hasImminentDeliveries(System.currentTimeMillis()) &&
                            !Broadcasts.hasBackgroundWork() && !Services.hasBackgroundWork()) {
                        finish(true);
                        return;
                    }
                    if (!main.postDelayed(this, 1000))
                        throw new IllegalStateException("Background task handler rejected continuation");
                } catch (IOException | RuntimeException failure) {
                    android.util.Log.e("ACL", "ACL background: task processing failed; pending retained", failure);
                    finish(false);
                }
            }
        };
        if (!main.post(delivery)) {
            android.util.Log.e("ACL", "ACL background: task handler rejected startup; pending retained");
            complete(false);
        }
    }
}
