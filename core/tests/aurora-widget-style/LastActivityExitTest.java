package megler;

import android.app.Activity;
import android.os.Handler;
import android.os.Looper;
import android.os.Message;
import android.os.MessageQueue;
import android.os.SystemClock;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.List;

public final class LastActivityExitTest {
    private static Field field(Class<?> owner, String name) throws ReflectiveOperationException {
        Field field = owner.getDeclaredField(name);
        field.setAccessible(true);
        return field;
    }

    @SuppressWarnings("unchecked")
    public static void main(String[] args) throws Exception {
        Native.testUptimeNanos = 10_000_000_000L;
        Looper.prepareMainLooper();
        Handler handler = new Handler(Looper.getMainLooper());
        field(AppRunner.class, "sHandler").set(null, handler);
        List<Activity> stack = (List<Activity>) field(AppRunner.class, "sStack").get(null);

        Activity splash = new Activity();
        Activity nextActivity = new Activity();
        stack.add(splash);
        splash.finish();
        handler.postDelayed(() -> stack.add(nextActivity), 100);
        drainReady();
        check(stack.isEmpty() && Native.exits == 0, "the guest exited when the splash finished");
        advance(100);
        check(AppRunner.top() == nextActivity && Native.exits == 0, "the delayed activity did not replace the splash");
        advance(900);
        check(Native.exits == 0, "the old exit deadline closed the replacement");

        nextActivity.finish();
        drainReady();
        advance(999);
        check(Native.exits == 0, "the guest ignored the reopening grace interval");
        advance(1);
        check(Native.exits == 1, "an empty stack never requested exit");

        Activity last = new Activity();
        stack.add(last);
        Field fromBack = field(AppRunner.class, "sDispatchingBack");
        fromBack.setBoolean(null, true);
        last.finish();
        fromBack.setBoolean(null, false);
        drainReady();
        check(stack.isEmpty() && Native.exits == 2, "Back incorrectly waited for the grace interval");
    }

    private static void advance(int millis) throws Exception {
        Native.testUptimeNanos += millis * 1_000_000L;
        drainReady();
    }

    private static void drainReady() throws Exception {
        Field head = field(MessageQueue.class, "head");
        Method next = MessageQueue.class.getDeclaredMethod("next", boolean.class);
        next.setAccessible(true);
        MessageQueue queue = Looper.myQueue();
        for (;;) {
            Message message = (Message) head.get(queue);
            if (message == null || message.getWhen() > SystemClock.uptimeMillis()) return;
            message = (Message) next.invoke(queue, false);
            message.getTarget().dispatchMessage(message);
        }
    }

    private static void check(boolean condition, String reason) {
        if (!condition) throw new AssertionError(reason);
    }
}
