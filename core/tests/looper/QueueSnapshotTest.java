import android.os.Handler;
import android.os.Looper;
import android.os.MessageQueue;
import android.os.SystemClock;

public final class QueueSnapshotTest {
    private static final class Callback implements Runnable {
        @Override public void run() { throw new AssertionError("snapshot ran a callback"); }
        @Override public String toString() { throw new AssertionError("snapshot formatted a callback"); }
    }

    public static void main(String[] args) {
        Looper.prepare();
        Looper looper = Looper.myLooper();
        Handler handler = new Handler(looper);
        MessageQueue queue = looper.getQueue();
        long later = SystemClock.uptimeMillis() + 60000;
        handler.postAtTime(new Callback(), 0);
        handler.sendEmptyMessageAtTime(0x10, later);
        handler.sendEmptyMessageAtTime(0x20, later);
        String report = queue.meglerPending(2);
        if (!report.startsWith("3 message(s): ") || !report.contains("QueueSnapshotTest$Callback, due ")
            || !report.contains("ms ago") || !report.contains("what 0x10, due in ") || report.contains("0x20"))
            throw new AssertionError(report);
        if (!queue.meglerPending(0).equals("3 message(s)")) throw new AssertionError("count-only snapshot");
        handler.removeCallbacksAndMessages(null);
        if (!queue.meglerPending(8).equals("0 message(s)")) throw new AssertionError("removed messages remain in snapshot");
    }
}
