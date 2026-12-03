package android.app;

import android.content.Intent;
import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.EOFException;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import megler.PersistentIntentCodec;

/** Storage for pending broadcast and service alarms, shared by processes of one app. */
final class PersistentAlarmStore {
    private static final int MAGIC = 0x4d414c31;
    private static final int MAX_RECORDS = 4096;
    private static final int MAX_INTENT_BYTES = 1024 * 1024;
    private static final Object PROCESS_LOCK = new Object();
    private final File directory;
    private final File data;
    private final File lock;

    static final class Record {
        final int kind, requestCode, flags;
        final String creator;
        final Intent intent;
        final long when, interval;

        Record(int kind, int requestCode, int flags, String creator, Intent intent, long when, long interval) {
            if ((kind != 1 && kind != 2) || creator == null || creator.isEmpty() || intent == null || interval < 0)
                throw new IllegalArgumentException("Invalid persistent alarm");
            this.kind = kind;
            this.requestCode = requestCode;
            this.flags = flags;
            this.creator = creator;
            this.intent = new Intent(intent);
            this.when = when;
            this.interval = interval;
        }

        boolean matches(Record other) {
            return kind == other.kind && requestCode == other.requestCode && creator.equals(other.creator)
                    && intent.filterEquals(other.intent);
        }
    }

    PersistentAlarmStore(File directory) {
        if (directory == null) throw new IllegalArgumentException("Alarm directory is required");
        this.directory = directory;
        data = new File(directory, "alarms.bin");
        lock = new File(directory, "alarms.lock");
    }

    interface Operation<T> { T run(ArrayList<Record> records) throws IOException; }

    private <T> T transaction(Operation<T> operation, boolean write) throws IOException {
        synchronized (PROCESS_LOCK) {
            if (!directory.isDirectory() && !directory.mkdirs() && !directory.isDirectory())
                throw new IOException("Cannot create alarm directory: " + directory);
            try (RandomAccessFile file = new RandomAccessFile(lock, "rw");
                 FileChannel channel = file.getChannel();
                 FileLock held = channel.lock()) {
                ArrayList<Record> records = read();
                T result = operation.run(records);
                if (write) write(records);
                return result;
            }
        }
    }

    void put(Record record) throws IOException {
        transaction(records -> {
            records.removeIf(existing -> existing.matches(record));
            records.add(record);
            return null;
        }, true);
    }

    void remove(Record record) throws IOException {
        transaction(records -> { records.removeIf(existing -> existing.matches(record)); return null; }, true);
    }

    ArrayList<Record> list() throws IOException {
        return transaction(records -> new ArrayList<>(records), false);
    }

    ArrayList<Record> claimDue(long now) throws IOException {
        return transaction(records -> {
            ArrayList<Record> due = new ArrayList<>();
            for (int i = records.size() - 1; i >= 0; i--) {
                Record record = records.get(i);
                if (record.when > now) continue;
                due.add(record);
                if (record.interval > 0 && (record.flags & PendingIntent.FLAG_ONE_SHOT) == 0) {
                    long next = now > Long.MAX_VALUE - record.interval ? Long.MAX_VALUE : now + record.interval;
                    records.set(i, new Record(record.kind, record.requestCode, record.flags, record.creator,
                            record.intent, next, record.interval));
                } else records.remove(i);
            }
            return due;
        }, true);
    }

    private ArrayList<Record> read() throws IOException {
        ArrayList<Record> records = new ArrayList<>();
        if (!data.exists()) return records;
        try (DataInputStream in = new DataInputStream(new BufferedInputStream(new FileInputStream(data)))) {
            if (in.readInt() != MAGIC) throw new IOException("Invalid alarm store header");
            int count = in.readInt();
            if (count < 0 || count > MAX_RECORDS) throw new IOException("Invalid alarm count");
            for (int i = 0; i < count; i++) {
                int kind = in.readInt(), request = in.readInt(), flags = in.readInt();
                String creator = in.readUTF();
                long when = in.readLong(), interval = in.readLong();
                int size = in.readInt();
                if (size <= 0 || size > MAX_INTENT_BYTES) throw new IOException("Invalid alarm intent length");
                byte[] bytes = new byte[size];
                in.readFully(bytes);
                try {
                    records.add(new Record(kind, request, flags, creator, PersistentIntentCodec.decode(bytes), when, interval));
                } catch (IllegalArgumentException | ClassCastException e) {
                    throw new IOException("Invalid alarm record", e);
                }
            }
            if (in.read() != -1) throw new IOException("Trailing alarm store data");
        } catch (EOFException e) {
            throw new IOException("Truncated alarm store", e);
        }
        return records;
    }

    private void write(ArrayList<Record> records) throws IOException {
        if (records.size() > MAX_RECORDS) throw new IOException("Too many pending alarms");
        File temp = File.createTempFile("alarms-", ".tmp", directory);
        try {
            try (FileOutputStream stream = new FileOutputStream(temp);
                 DataOutputStream out = new DataOutputStream(new BufferedOutputStream(stream))) {
                out.writeInt(MAGIC);
                out.writeInt(records.size());
                for (Record record : records) {
                    byte[] bytes;
                    try { bytes = PersistentIntentCodec.encode(record.intent); }
                    catch (IllegalArgumentException e) { throw new IOException("Unsupported alarm intent", e); }
                    if (bytes.length > MAX_INTENT_BYTES) throw new IOException("Alarm intent is too large");
                    out.writeInt(record.kind);
                    out.writeInt(record.requestCode);
                    out.writeInt(record.flags);
                    out.writeUTF(record.creator);
                    out.writeLong(record.when);
                    out.writeLong(record.interval);
                    out.writeInt(bytes.length);
                    out.write(bytes);
                }
                out.flush();
                stream.getFD().sync();
            }
            try {
                Files.move(temp.toPath(), data.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            } catch (AtomicMoveNotSupportedException e) {
                throw new IOException("Atomic alarm store replacement is unavailable", e);
            }
        } finally {
            if (temp.exists() && !temp.delete())
                android.util.Log.w("MeglerAlarms", "Could not remove temporary alarm store " + temp);
        }
    }
}
