import android.app.AlarmManager;
import android.app.PendingIntent;
import android.os.Handler;
import android.os.Looper;
import java.util.concurrent.RejectedExecutionException;

public final class AlarmBackgroundTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    public static void main(String[] args) {
        AlarmManager alarms = new AlarmManager();
        PendingIntent[] intent = new PendingIntent[1];
        intent[0] = new PendingIntent(() -> {
            alarms.cancel(intent[0]);
            check(AlarmManager.hasPendingAlarms(), "delivery lost when its PendingIntent was cancelled");
        });
        alarms.set(AlarmManager.RTC, 0, intent[0]);
        Handler.runNext(Looper.MAIN);
        check(!AlarmManager.hasPendingAlarms(), "finished PendingIntent remains active");

        AlarmManager.OnAlarmListener[] listener = new AlarmManager.OnAlarmListener[1];
        listener[0] = () -> {
            alarms.cancel(listener[0]);
            check(AlarmManager.hasPendingAlarms(), "running listener lost when cancelled");
        };
        alarms.set(AlarmManager.RTC, 0, "test", listener[0], null);
        Handler.runNext(Looper.TIMER);
        check(AlarmManager.hasPendingAlarms(), "queued listener not active");
        Handler.runNext(Looper.MAIN);
        check(!AlarmManager.hasPendingAlarms(), "finished listener remains active");

        alarms.set(AlarmManager.RTC, 0, "rejected", () -> {}, null);
        Handler.reject = true;
        try {
            Handler.runNext(Looper.TIMER);
            throw new AssertionError("rejected listener was not reported");
        } catch (RejectedExecutionException expected) {
            check(!AlarmManager.hasPendingAlarms(), "rejected listener remains active");
        } finally {
            Handler.reject = false;
        }
        System.out.println("Alarm background lifecycle checks passed");
    }
}
