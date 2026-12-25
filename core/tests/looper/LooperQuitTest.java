import android.os.Handler;
import android.os.Looper;
import android.os.Message;
import android.os.MessageQueue;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

public final class LooperQuitTest {
    private static void run(boolean safely, boolean futureOnly) throws Exception {
        FutureTask<String> result = new FutureTask<>(() -> {
            Looper.prepare();
            Looper looper = Looper.myLooper();
            Handler handler = new Handler(looper);
            StringBuilder ran = new StringBuilder();
            if (!futureOnly) {
                handler.post(() -> ran.append("posted"));
                handler.postAtFrontOfQueue(() -> ran.append("front,"));
            }
            handler.postDelayed(() -> ran.append("future"), 60000);
            if (safely) {
                looper.quitSafely();
                looper.quit();
            } else {
                looper.quit();
                looper.quitSafely();
            }
            if (handler.post(() -> ran.append("late"))) throw new AssertionError("post accepted after quit");
            Looper.loop();
            return ran.toString();
        });
        Thread worker = new Thread(result);
        worker.setDaemon(true);
        worker.start();
        String actual = result.get(5, TimeUnit.SECONDS);
        String expected = safely && !futureOnly ? "front,posted" : "";
        if (!expected.equals(actual)) throw new AssertionError("expected " + expected + ", got " + actual);
    }

    private static void testEnqueueWake() throws Exception {
        CountDownLatch ready = new CountDownLatch(1);
        CountDownLatch delivered = new CountDownLatch(1);
        AtomicReference<Looper> running = new AtomicReference<>();
        Thread worker = new Thread(() -> {
            Looper.prepare();
            Looper looper = Looper.myLooper();
            running.set(looper);
            new Handler(looper).postDelayed(() -> {}, 30000);
            ready.countDown();
            Looper.loop();
        });
        worker.setDaemon(true);
        worker.start();
        if (!ready.await(5, TimeUnit.SECONDS)) throw new AssertionError("no looper");
        Looper looper = running.get();
        Handler handler = new Handler(looper);
        try {
            long deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(5);
            while (worker.getState() != Thread.State.TIMED_WAITING && System.nanoTime() < deadline)
                Thread.sleep(1);
            synchronized (looper.getQueue()) {
                if (worker.getState() != Thread.State.TIMED_WAITING) throw new AssertionError("not waiting on the head");
                handler.postDelayed(() -> {}, 60000);
                if (worker.getState() != Thread.State.TIMED_WAITING) throw new AssertionError("posting behind the head woke the looper");
                handler.post(delivered::countDown);
            }
            if (!delivered.await(5, TimeUnit.SECONDS)) throw new AssertionError("posting a new head did not wake the looper");
        } finally {
            looper.quit();
            worker.join(5000);
        }
    }

    private static void testHandlerConstruction() throws Exception {
        try {
            new Handler((Looper) null);
            throw new AssertionError("explicit null Looper accepted");
        } catch (NullPointerException expected) {}
        try {
            new Handler();
            throw new AssertionError("accepted Handler without any Looper");
        } catch (NullPointerException expected) {}

        Constructor<Looper> constructor = Looper.class.getDeclaredConstructor(boolean.class);
        constructor.setAccessible(true);
        Looper original = constructor.newInstance(true);
        Looper other = constructor.newInstance(false);
        MessageQueue.class.getDeclaredConstructor(boolean.class);
        Field field = Handler.class.getDeclaredField("mQueue");
        field.setAccessible(true);
        Handler handler = Handler.createAsync(original);
        if (field.get(handler) != original.getQueue()) throw new AssertionError("wrong cached queue");
        Field looper = Handler.class.getDeclaredField("mLooper");
        looper.setAccessible(true);
        looper.set(handler, other);
        original.quit();
        Message message = handler.obtainMessage();
        if (handler.sendMessage(message) || !message.isAsynchronous())
            throw new AssertionError("send did not use the original queue and async mode");
        try {
            other.quit();
            throw new AssertionError("non-quittable reflected Looper quit");
        } catch (IllegalStateException expected) {}
    }

    private static void testHandlerOverride() throws Exception {
        Constructor<Looper> constructor = Looper.class.getDeclaredConstructor(boolean.class);
        constructor.setAccessible(true);
        Looper looper = constructor.newInstance(true);
        final int[] calls = {0};
        Handler handler = new Handler(looper, null, true) {
            @Override public boolean sendMessageAtTime(Message message, long uptime) {
                calls[0]++;
                return super.sendMessageAtTime(message, uptime);
            }
        };
        try {
            handler.postDelayed(() -> {}, 5);
            handler.postAtTime(() -> {}, new Object(), 100);
            handler.postDelayed(() -> {}, 3, 10);
            if (calls[0] != 3) throw new AssertionError("post did not call overridden sendMessageAtTime");
            Message front = handler.obtainMessage();
            handler.sendMessageAtFrontOfQueue(front);
            if (calls[0] != 3 || !front.isAsynchronous())
                throw new AssertionError("front-of-queue dispatch did not preserve async behavior");
        } finally {
            looper.quit();
        }
    }

    public static void main(String[] args) throws Exception {
        run(true, false);
        run(false, false);
        run(true, true);
        testEnqueueWake();
        testHandlerConstruction();
        testHandlerOverride();
    }
}
