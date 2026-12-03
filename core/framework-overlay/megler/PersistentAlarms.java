package megler;

import android.app.PendingIntent;
import android.content.Intent;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.IOException;

public final class PersistentAlarms {
    private static PersistentDeliveryQueue queue;
    static final long IMMINENT_WAKE_WINDOW_MILLIS = 5000;

    public static final class Record {
        public final String key;
        public final long revision, due, interval;
        private Record(PersistentDeliveryQueue.Entry entry) {
            key = entry.key; revision = entry.revision; due = entry.due; interval = entry.interval;
        }
        private Record(String key, long revision, long due, long interval) {
            this.key = key; this.revision = revision; this.due = due; this.interval = interval;
        }
    }

    private PersistentAlarms() {}
    static boolean hasDueDeliveries() throws IOException { return !queue().due(System.currentTimeMillis()).isEmpty(); }
    static boolean hasImminentDeliveries(long now) throws IOException {
        long cutoff = now > Long.MAX_VALUE - IMMINENT_WAKE_WINDOW_MILLIS
            ? Long.MAX_VALUE : now + IMMINENT_WAKE_WINDOW_MILLIS;
        return !queue().due(cutoff).isEmpty();
    }

    private static synchronized void refreshWake() throws IOException {
        long earliest = -1;
        for (PersistentDeliveryQueue.Entry entry : queue().all())
            if (earliest < 0 || entry.due < earliest) earliest = entry.due;
        StandaloneBackgroundDelivery.alarmsChanged(earliest);
    }

    private static synchronized PersistentDeliveryQueue queue() {
        if (queue == null) queue = new PersistentDeliveryQueue(new File(ContextImpl.app().getFilesDir(),
                                                                        "acl-background-alarms.bin"));
        return queue;
    }

    private static String key(PendingIntent operation) throws IOException {
        return PersistentIntent.key(operation.isBroadcast() ? 1 : operation.isService() ? 2 : 0,
                                    operation.meglerRequestCode(), operation.getCreatorPackage(), operation.meglerIntent());
    }

    public static synchronized Record save(PendingIntent operation, long delay, long interval) {
        if (SharedMicrogIdentity.isWorker()) return null;
        try {
            Intent intent = operation.meglerIntent();
            String key = key(operation);
            if (operation.meglerIsCanceled()) {
                queue().cancel(key);
                refreshWake();
                return null;
            }
            if ((!operation.isBroadcast() && !operation.isService()) ||
                    !Native.packageName().equals(operation.getCreatorPackage()) ||
                    intent.getComponent() == null ||
                    !Native.packageName().equals(intent.getComponent().getPackageName()) ||
                    (intent.getPackage() != null && !Native.packageName().equals(intent.getPackage()))) {
                queue().cancel(key);
                refreshWake();
                android.util.Log.w("ACL", "ACL background: alarm is process-local (unsupported target)");
                return null;
            }
            byte[] intentBytes;
            try { intentBytes = PersistentIntent.encode(intent); }
            catch (IOException unsupported) {
                queue().cancel(key);
                refreshWake();
                android.util.Log.w("ACL", "ACL background: alarm is process-local (unsupported payload)");
                return null;
            }
            long now = System.currentTimeMillis();
            if (delay < 0 || delay > Long.MAX_VALUE - now)
                throw new IOException("Alarm deadline overflow");
            if ((operation.meglerFlags() & PendingIntent.FLAG_ONE_SHOT) != 0) interval = 0;
            long due = now + delay;
            interval = Math.max(0, interval);
            long revision = queue().put(key, due, interval, descriptor(operation, intentBytes));
            operation.meglerSetAlarmRevision(revision);
            refreshWake();
            android.util.Log.i("ACL", "ACL background: alarm persisted");
            return new Record(key, revision, due, interval);
        } catch (IOException failure) {
            android.util.Log.e("ACL", "ACL background: alarm persistence failed", failure);
            throw new IllegalStateException("Cannot persist background alarm", failure);
        }
    }

    private static byte[] descriptor(PendingIntent operation, byte[] intent) throws IOException {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        DataOutputStream output = new DataOutputStream(bytes);
        output.writeInt(operation.isBroadcast() ? 1 : 2);
        output.writeInt(operation.meglerRequestCode());
        output.writeInt(operation.meglerFlags());
        output.writeUTF(operation.getCreatorPackage());
        output.writeInt(intent.length);
        output.write(intent);
        return bytes.toByteArray();
    }

    public static synchronized void update(PendingIntent operation) {
        if (SharedMicrogIdentity.isWorker()) return;
        try {
            String key = key(operation);
            for (PersistentDeliveryQueue.Entry entry : queue().all()) {
                if (!entry.key.equals(key)) continue;
                byte[] payload;
                try { payload = PersistentIntent.encode(operation.meglerIntent()); }
                catch (IOException unsupported) {
                    queue().cancel(key);
                    refreshWake();
                    android.util.Log.w("ACL", "ACL background: alarm is process-local (unsupported payload)");
                    android.app.AlarmManager.meglerUpdated(operation,
                        Math.max(0, entry.due - System.currentTimeMillis()), entry.interval, null);
                    return;
                }
                long revision = queue().put(key, entry.due, entry.interval, descriptor(operation, payload));
                operation.meglerSetAlarmRevision(revision);
                refreshWake();
                android.app.AlarmManager.meglerUpdated(operation, Math.max(0, entry.due - System.currentTimeMillis()),
                    entry.interval, new Record(key, revision, entry.due, entry.interval));
                return;
            }
        } catch (IOException failure) {
            android.util.Log.e("ACL", "ACL background: alarm update failed", failure);
            throw new IllegalStateException("Cannot update persisted alarm", failure);
        }
    }

    public static synchronized void cancel(PendingIntent operation) {
        if (SharedMicrogIdentity.isWorker()) return;
        try {
            long revision = operation.meglerAlarmRevision();
            if (revision == 0) queue().cancel(key(operation));
            else queue().cancel(key(operation), revision);
            refreshWake();
        }
        catch (IOException failure) {
            android.util.Log.e("ACL", "ACL background: alarm cancellation failed", failure);
            throw new IllegalStateException("Cannot cancel persisted alarm", failure);
        }
    }

    public static Record complete(Record record) throws IOException {
        if (!queue().acknowledge(record.key, record.revision, System.currentTimeMillis())) return null;
        android.util.Log.i("ACL", "ACL background: alarm receiver completed");
        refreshWake();
        for (PersistentDeliveryQueue.Entry entry : queue().all())
            if (entry.key.equals(record.key)) return new Record(entry);
        return null;
    }

    public static void restore() throws IOException {
        if (SharedMicrogIdentity.isWorker()) return;
        for (PersistentDeliveryQueue.Entry entry : queue().all()) {
            DataInputStream input = new DataInputStream(new ByteArrayInputStream(entry.payload()));
            int kind = input.readInt(), request = input.readInt(), flags = input.readInt();
            String creator = input.readUTF();
            int length = input.readInt();
            if ((kind != 1 && kind != 2) || !Native.packageName().equals(creator) ||
                    length < 0 || length > 128 * 1024)
                throw new IOException("Invalid persisted alarm descriptor");
            byte[] payload = new byte[length];
            input.readFully(payload);
            if (input.read() != -1) throw new IOException("Trailing persisted alarm data");
            Intent intent = PersistentIntent.decode(payload);
            if (intent.getComponent() == null ||
                    !creator.equals(intent.getComponent().getPackageName()) ||
                    (intent.getPackage() != null && !creator.equals(intent.getPackage())) ||
                    !entry.key.equals(PersistentIntent.key(kind, request, creator, intent)))
                throw new IOException("Persisted alarm package or identity mismatch");
            int restoredFlags = flags & (PendingIntent.FLAG_ONE_SHOT | PendingIntent.FLAG_IMMUTABLE |
                                         PendingIntent.FLAG_MUTABLE);
            PendingIntent operation = kind == 1
                ? PendingIntent.getBroadcast(ContextImpl.app(), request, intent, restoredFlags)
                : PendingIntent.getService(ContextImpl.app(), request, intent, restoredFlags);
            android.app.AlarmManager.meglerRestore(operation, new Record(entry));
        }
        android.util.Log.i("ACL", "ACL background: alarms restored");
        refreshWake();
    }
}
