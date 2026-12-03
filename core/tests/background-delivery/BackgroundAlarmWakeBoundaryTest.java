package megler;

import android.app.PendingIntent;
import android.content.ComponentName;
import android.content.Intent;
import java.io.File;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

public final class BackgroundAlarmWakeBoundaryTest {
    public static void main(String[] args) throws Exception {
        ContextImpl.directory = new File(args[0]);
        PendingIntent operation = PendingIntent.getBroadcast(ContextImpl.app(), 91,
            new Intent("boundary").setComponent(new ComponentName("example.app", "example.app.Reminder")), 0);
        PersistentAlarms.Record record = PersistentAlarms.save(operation, 30000, 0);
        if (PersistentAlarms.hasDueDeliveries())
            throw new AssertionError("Future alarm reported as due");
        if (!PersistentAlarms.hasImminentDeliveries(record.due - 5000))
            throw new AssertionError("Early native wake would finish before restored timer");
        if (PersistentAlarms.hasImminentDeliveries(record.due - 5001))
            throw new AssertionError("Distant alarm keeps idle task alive");
        PersistentAlarms.cancel(operation);
        if (PersistentAlarms.hasImminentDeliveries(record.due))
            throw new AssertionError("Cancelled alarm keeps task alive");
        PendingIntent later = PendingIntent.getBroadcast(ContextImpl.app(), 92,
            new Intent(operation.meglerIntent()), 0);
        PendingIntent replacement = PendingIntent.getBroadcast(ContextImpl.app(), 93,
            new Intent(operation.meglerIntent()), 0);
        PendingIntent first = PendingIntent.getBroadcast(ContextImpl.app(), 94,
            new Intent(operation.meglerIntent()), 0);
        PersistentAlarms.Record completed = PersistentAlarms.save(first, 30000, 0);
        PersistentAlarms.save(later, 60000, 0);
        CountDownLatch entered = new CountDownLatch(1), release = new CountDownLatch(1);
        CountDownLatch saved = new CountDownLatch(1);
        AtomicReference<Exception> failure = new AtomicReference<>();
        Thread completer = new Thread(() -> {
            try { PersistentAlarms.complete(completed); }
            catch (Exception error) { failure.set(error); }
        });
        StandaloneBackgroundDelivery.beforeChange = () -> {
            if (Thread.currentThread() != completer) return;
            entered.countDown();
            try {
                if (!release.await(3, TimeUnit.SECONDS))
                    throw new IllegalStateException("Wake callback coordination timed out");
            } catch (InterruptedException error) { throw new IllegalStateException(error); }
        };
        completer.start();
        if (!entered.await(2, TimeUnit.SECONDS)) throw new AssertionError("Completion callback did not start");
        Thread creator = new Thread(() -> {
            try { PersistentAlarms.save(replacement, 20000, 0); }
            catch (Exception error) { failure.set(error); }
            finally { saved.countDown(); }
        });
        creator.start();
        long timeout = System.nanoTime() + TimeUnit.SECONDS.toNanos(2);
        while (creator.getState() != Thread.State.BLOCKED && saved.getCount() != 0 &&
               System.nanoTime() < timeout) Thread.sleep(1);
        release.countDown();
        completer.join(2000);
        creator.join(2000);
        StandaloneBackgroundDelivery.beforeChange = null;
        if (completer.isAlive() || creator.isAlive() || failure.get() != null)
            throw new AssertionError("Concurrent alarm completion/save failed", failure.get());
        long earliest = Long.MAX_VALUE;
        for (PersistentDeliveryQueue.Entry entry : new PersistentDeliveryQueue(
                new File(ContextImpl.directory, "acl-background-alarms.bin")).all())
            earliest = Math.min(earliest, entry.due);
        if (StandaloneBackgroundDelivery.earliest != earliest)
            throw new AssertionError("Older completion callback replaced a newer earlier wake");
        System.out.println("Background alarm early-wake boundary OK");
    }
}
