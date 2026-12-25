package megler.test.procs;

import android.app.Service;
import android.content.Intent;
import android.os.Binder;
import android.os.IBinder;
import android.util.Log;

/** A service in the process ":far": it says its process as it is bound. */
public class FarService extends Service {
    @Override
    public IBinder onBind(Intent i) {
        Log.i("ProcsTest", "far-service " + App.report(this));
        // Bound on the main thread, it has its process's loader as the context class loader, and so has a thread it starts,
        // as on Android (Bilibili concept's ":ijkservice" loaded the app's own scope's class by it, issue #102).
        final ClassLoader own = FarService.class.getClassLoader();
        final String bound = Thread.currentThread().getContextClassLoader() == own ? "own" : "other";
        Thread t = new Thread(() -> Log.i("ProcsTest", "far-service context loader: " + bound + ", its thread's "
            + (Thread.currentThread().getContextClassLoader() == own ? "own" : "other")), "FarContext");
        t.start();
        return new Binder();
    }

    /* Started with "throw": a thread of its process's throws to its end, which ends that process, as on Android (Shown). */
    @Override
    public int onStartCommand(Intent i, int flags, int id) {
        if (i != null && i.getBooleanExtra("throw", false)) {
            final String process = android.app.Application.getProcessName();
            Log.i("ProcsTest", "far-service throws on a thread in " + process);
            new Thread(() -> { throw new IllegalStateException("procs: a thread of " + process + " throws on purpose"); }, "Thrower").start();
        }
        return START_NOT_STICKY;
    }
}
