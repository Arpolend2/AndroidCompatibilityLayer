package megler.test.isoproc;

import android.app.Application;
import android.app.Service;
import android.content.Intent;
import android.os.Binder;
import android.os.IBinder;
import android.os.Parcel;
import android.os.Process;
import android.util.Log;

/** The isolated service, a process of its own for each instance it is bound as; its binder answers what Main asks. */
public class Renderer extends Service {
    static final int BUMP = 1, PID = 2, NATIVE_PID = 3, ISOLATED = 4, THREAD = 5, EXIT = 6, HOLD = 7, THROW = 8, POST_EXIT = 9, STATM = 10, CRASH = 11;

    @Override
    public IBinder onBind(Intent i) {
        Log.i(Main.T, "renderer bound in " + Application.getProcessName() + " isolated=" + Process.isIsolated());
        return new Binder() {
            @Override
            protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) {
                switch (code) {
                case BUMP: reply.writeInt(Lib.bump()); return true;
                case PID: reply.writeInt(Process.myPid()); return true;
                case NATIVE_PID: reply.writeInt(Lib.pid()); return true;
                case ISOLATED: reply.writeInt(Process.isIsolated() ? 1 : 0); return true;
                case THREAD: reply.writeInt(Lib.threadOwn()); return true;
                case EXIT: Lib.exitSoon(data.readInt()); reply.writeInt(0); return true;
                case HOLD: reply.writeInt(Lib.hold()); return true;
                case STATM: reply.writeInt(Lib.statmKb()); return true;
                case CRASH: Lib.crashSoon(data.readInt()); reply.writeInt(0); return true;
                case THROW:
                    // A thread of this process that throws to its end: the process ends with it, as on Android.
                    new Thread(new Runnable() {
                        @Override public void run() { throw new IllegalStateException("isoproc: thrown to the thread's end"); }
                    }, "Thrower").start();
                    reply.writeInt(0);
                    return true;
                case POST_EXIT:
                    // A message of this process's code for the main thread, due after the process has ended: it is not run, as
                    // on Android it was in this process's own queue (Chrome's sandboxed process posted one and exited).
                    new android.os.Handler(android.os.Looper.getMainLooper()).postDelayed(new Runnable() {
                        @Override public void run() { Log.e(Main.T, "an ended process's message ran: bump=" + Lib.bump()); }
                    }, 1500);
                    Lib.exitSoon(0);
                    reply.writeInt(0);
                    return true;
                default: return false;
                }
            }
        };
    }
}
