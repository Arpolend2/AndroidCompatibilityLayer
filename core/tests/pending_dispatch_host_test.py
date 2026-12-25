"""Exercise the merged local and IPC PendingIntent dispatch method."""

import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
source = (root / "core/framework-overlay/android/app/PendingIntent.java").read_text(encoding="utf-8")
method = source[source.index("    public int sendAndReturnResult("):
                source.index("    /** The thread an OnFinished")]
for old, new in (("android.os.Bundle", "Bundle"), ("android.os.Handler", "Handler"),
                 ("megler.LocationService", "LocationService"), ("megler.GooglePackages", "GooglePackages"),
                 ("megler.Native", "Native"), ("megler.Ipc", "Ipc")):
    method = method.replace(old, new)
prefix = r"""
public class PendingIntent {
    static class Bundle {}
    static class Handler { void post(Runnable r) { r.run(); } }
    static class Intent {
        int value;
        Intent(int value) { this.value = value; }
        Intent(Intent i) { value = i.value; }
        void fillIn(Intent i, int flags) { value += i.value; }
    }
    static class Context {
        int activities, broadcasts, services, value, count;
        Bundle options;
        void startActivity(Intent i, Bundle b) { activities++; value = i.value; options = b; }
        void startActivities(Intent[] i, Bundle b) {
            activities++; count = i.length; value = i[i.length - 1].value; options = b;
        }
        void sendBroadcast(Intent i) { broadcasts++; value = i.value; }
        void sendBroadcast(Intent i, String p) { sendBroadcast(i); }
        void startService(Intent i) { services++; value = i.value; }
    }
    static class CanceledException extends Exception {
        CanceledException() {}
        CanceledException(String message) { super(message); }
    }
    interface OnFinished { void onSendFinished(PendingIntent p, Intent i, int code, String data, Bundle extras); }
    static class LocationService { static void sent(PendingIntent p, Intent i) {} }
    static class GooglePackages { static final String GMS = "gms"; }
    static class Native { static String packageName() { return "app"; } }
    static class Ipc {
        static int sends, code, fill;
        static boolean accepted = true;
        static boolean sendRemote(Object binder, int c, Intent i) {
            sends++; code = c; fill = i == null ? 0 : i.value; return accepted;
        }
    }
    static class Finished { static final java.util.concurrent.Executor THREAD = Runnable::run; }
    static final int FLAG_ONE_SHOT = 1;
    Context mContext = new Context();
    Intent mIntent = new Intent(10);
    Intent[] mIntents;
    Bundle mOptions;
    boolean mCanceled, mConsumed;
    int mKind, mFlags;
    Object mRemote;
    String mRemoteCreator;
    void cancel() { mCanceled = true; }
"""
suffix = r"""
    static void check(boolean value, String message) { if (!value) throw new AssertionError(message); }
    public static void main(String[] args) throws Exception {
        PendingIntent p = new PendingIntent();
        p.mIntents = new Intent[] { new Intent(1), new Intent(10) };
        p.mOptions = new Bundle();
        final int[] finished = {0};
        p.sendAndReturnResult(p.mContext, 1, new Intent(3), (pi, i, c, d, b) -> finished[0] = i.value, new Handler(), null, null);
        check(p.mContext.activities == 1 && p.mContext.count == 2 && p.mContext.value == 13
              && p.mContext.options == p.mOptions && finished[0] == 13, "local activity stack");

        p = new PendingIntent(); p.mRemote = new Object(); p.mRemoteCreator = "other"; p.mKind = 1;
        p.sendAndReturnResult(p.mContext, 7, new Intent(4), null, null, null, null);
        check(Ipc.sends == 1 && Ipc.code == 7 && Ipc.fill == 4 && p.mContext.broadcasts == 0, "remote broadcast");
        Ipc.accepted = false;
        boolean failed = false;
        try { p.sendAndReturnResult(p.mContext, 0, null, null, null, null, null); }
        catch (CanceledException e) { failed = true; }
        check(failed, "remote failure must be surfaced");

        p = new PendingIntent(); p.mRemote = new Object(); p.mRemoteCreator = "gms";
        p.sendAndReturnResult(p.mContext, 0, null, null, null, null, null);
        check(p.mContext.activities == 1 && Ipc.sends == 2, "GMS activity must start locally");

        p = new PendingIntent(); p.mFlags = FLAG_ONE_SHOT; p.mKind = 2;
        p.sendAndReturnResult(p.mContext, 0, null, null, null, null, null);
        failed = false;
        try { p.sendAndReturnResult(p.mContext, 0, null, null, null, null, null); }
        catch (CanceledException e) { failed = true; }
        check(failed && p.mContext.services == 1, "one-shot local service");
        System.out.println("pending intent dispatch: passed");
    }
}
"""
(out / "PendingIntent.java").write_text(prefix + method + suffix, encoding="utf-8")
subprocess.run(["javac", "-d", str(out), str(out / "PendingIntent.java")], check=True)
subprocess.run(["java", "-cp", str(out), "PendingIntent"], check=True)
