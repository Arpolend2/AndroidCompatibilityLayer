import android.os.Process;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

public final class ThreadPriorityTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        AtomicInteger tid = new AtomicInteger(), found = new AtomicInteger(Integer.MIN_VALUE);
        CountDownLatch live = new CountDownLatch(1), inspect = new CountDownLatch(1);
        Thread child = new Thread(new ThreadGroup("priority-fixture"), () -> {
            tid.set(Process.myTid());
            live.countDown();
            try {
                if (inspect.await(5, TimeUnit.SECONDS)) found.set(Process.getThreadPriority(0));
            } catch (InterruptedException stopped) {
                Thread.currentThread().interrupt();
            }
        });
        child.start();
        try {
            check(live.await(5, TimeUnit.SECONDS), "fixture thread did not start");
            Process.setThreadPriority(0, -4);
            Process.setThreadPriority(tid.get(), 10);
            check(Process.getThreadPriority(tid.get()) == 10, "different live thread was not found");
            check(Process.getThreadPriority(Process.myTid()) == -4, "targeting a peer changed the calling thread");
        } finally {
            inspect.countDown();
            child.join(5000);
        }
        check(!child.isAlive() && found.get() == 10, "worker did not observe its own priority");
        int calls = megler.Native.calls;
        Process.setThreadPriority(tid.get(), 15);
        check(Process.getThreadPriority(tid.get()) == 0 && megler.Native.calls == calls,
              "terminated Java thread was passed to the native bridge");
    }
}
