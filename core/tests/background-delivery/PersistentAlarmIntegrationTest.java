import android.app.AlarmManager;
import android.app.PendingIntent;
import android.content.ComponentName;
import android.content.Intent;
import android.os.Handler;
import android.os.Looper;
import java.io.File;
import megler.Broadcasts;
import megler.ContextImpl;
import megler.PersistentAlarms;
import megler.PersistentDeliveryQueue;
import megler.StandaloneBackgroundDelivery;

public final class PersistentAlarmIntegrationTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    private static PendingIntent operation(int flags, String title) {
        Intent intent = new Intent("alarm").setComponent(new ComponentName("example.app", "example.app.Reminder"));
        if (title != null) intent.putExtra("title", title);
        return PendingIntent.getBroadcast(ContextImpl.app(), 9, intent, flags);
    }
    public static void main(String[] args) throws Exception {
        ContextImpl.directory = new File(args[1]);
        PersistentDeliveryQueue queue = new PersistentDeliveryQueue(new File(ContextImpl.directory,
                                                                              "acl-background-alarms.bin"));
        AlarmManager alarms = new AlarmManager();
        if ("write".equals(args[0])) {
            PendingIntent operation = operation(PendingIntent.FLAG_ONE_SHOT, "old");
            alarms.set(AlarmManager.RTC, System.currentTimeMillis() + 10000, operation);
            check(queue.all().size() == 1, "alarm not saved");
        } else if ("retry".equals(args[0])) {
            PersistentAlarms.restore();
            check(operation(PendingIntent.FLAG_NO_CREATE, null) != null, "restore did not recreate PendingIntent");
            Broadcasts.success = false;
            Broadcasts.receiver = () -> check(operation(PendingIntent.FLAG_NO_CREATE, null) == null,
                                               "one-shot still live during receiver");
            Handler.runNext(Looper.MAIN);
            check(new PersistentDeliveryQueue(new File(ContextImpl.directory, "acl-background-alarms.bin")).all().size() == 1,
                  "failed receiver lost alarm");
            Broadcasts.success = true;
            Handler.runNext(Looper.MAIN);
            check(new PersistentDeliveryQueue(new File(ContextImpl.directory, "acl-background-alarms.bin")).all().isEmpty(),
                  "successful retry did not acknowledge");
        } else if ("replace".equals(args[0])) {
            PersistentAlarms.restore();
            PendingIntent old = operation(PendingIntent.FLAG_NO_CREATE, null);
            check("updated".equals(old.meglerIntent().getStringExtra("title")), "updated extras did not survive restart");
            Broadcasts.receiver = () -> {
                PendingIntent next = operation(0, "new");
                check(next != old, "consumed one-shot reused");
                alarms.set(AlarmManager.RTC, System.currentTimeMillis() + 20000, next);
            };
            Handler.runNext(Looper.MAIN);
            old.cancel();
            check(new PersistentDeliveryQueue(new File(ContextImpl.directory, "acl-background-alarms.bin")).all().size() == 1,
                  "old completion/cancellation deleted new alarm");
        } else if ("update".equals(args[0])) {
            PersistentAlarms.restore();
            long due = queue.all().get(0).due;
            operation(PendingIntent.FLAG_UPDATE_CURRENT, "updated");
            PersistentDeliveryQueue refreshed = new PersistentDeliveryQueue(new File(ContextImpl.directory,
                                                                                    "acl-background-alarms.bin"));
            check(refreshed.all().get(0).due == due, "update changed deadline");
            check(operation(PendingIntent.FLAG_NO_CREATE, null).meglerIntent().getStringExtra("title").equals("updated"),
                  "update did not update live extras");
        } else if ("cancel".equals(args[0])) {
            PersistentAlarms.restore();
            operation(PendingIntent.FLAG_NO_CREATE, null).cancel();
            check(new PersistentDeliveryQueue(new File(ContextImpl.directory, "acl-background-alarms.bin")).all().isEmpty(),
                  "cancel did not remove persisted alarm");
        } else if ("nearest".equals(args[0])) {
            long now = System.currentTimeMillis();
            Intent intent = new Intent("wake").setComponent(new ComponentName("example.app", "example.app.Reminder"));
            PendingIntent later = PendingIntent.getBroadcast(ContextImpl.app(), 11, intent, 0);
            PendingIntent earlier = PendingIntent.getBroadcast(ContextImpl.app(), 12, intent, 0);
            alarms.set(AlarmManager.RTC, now + 60000, later);
            long laterDue = queue.all().get(0).due;
            check(StandaloneBackgroundDelivery.earliest == laterDue, "initial wake deadline missing");
            alarms.set(AlarmManager.RTC, now + 30000, earlier);
            check(StandaloneBackgroundDelivery.earliest < laterDue, "earlier alarm did not move wake");
            earlier.cancel();
            check(StandaloneBackgroundDelivery.earliest == laterDue, "cancel did not restore next wake");
            alarms.set(AlarmManager.RTC, now + 90000, later);
            check(StandaloneBackgroundDelivery.earliest == new PersistentDeliveryQueue(
                    new File(ContextImpl.directory, "acl-background-alarms.bin")).all().get(0).due &&
                  StandaloneBackgroundDelivery.earliest > laterDue, "replacement did not move wake later");
            later.cancel();
            check(StandaloneBackgroundDelivery.earliest == -1, "empty queue did not cancel wake");
        } else throw new AssertionError("Unknown mode");
        long earliest = -1;
        for (PersistentDeliveryQueue.Entry entry : new PersistentDeliveryQueue(
                new File(ContextImpl.directory, "acl-background-alarms.bin")).all())
            if (earliest < 0 || entry.due < earliest) earliest = entry.due;
        check(StandaloneBackgroundDelivery.earliest == earliest, "wake differs from durable queue");
        System.out.println("Persistent alarm integration: " + args[0] + " OK");
    }
}
