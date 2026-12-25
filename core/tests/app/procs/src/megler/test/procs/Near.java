package megler.test.procs;

import android.app.Service;
import android.content.Intent;
import android.os.Binder;
import android.os.IBinder;
import android.util.Log;

/** A service in the package's own process: it says its process as it is bound. */
public class Near extends Service {
    @Override
    public IBinder onBind(Intent i) {
        Log.i("ProcsTest", "near-service " + App.report(this));
        return new Binder();
    }

    /* Started with "throw": a thread of its process's throws to its end, which ends that process, as on Android (Shown). */
    @Override
    public int onStartCommand(Intent i, int flags, int id) {
        if (i != null && i.getBooleanExtra("throw", false)) {
            final String process = android.app.Application.getProcessName();
            Log.i("ProcsTest", "near-service throws on a thread in " + process);
            new Thread(() -> { throw new IllegalStateException("procs: a thread of " + process + " throws on purpose"); }, "Thrower").start();
        }
        return START_NOT_STICKY;
    }
}
