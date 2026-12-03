package megler;

import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;

/** Private, bounded, at-least-once delivery storage. Caller must own the app/worker data lock. */
public final class PersistentDeliveryQueue {
    private static final int MAGIC = 0x41434c31;
    private static final int MAX_ENTRIES = 256;
    private static final int MAX_PAYLOAD = 128 * 1024;
    private static final int MAX_FILE = 8 * 1024 * 1024;
    private final File file, backup, next;
    private LinkedHashMap<String, Entry> entries;
    private long sequence;

    public static final class Entry {
        public final String key;
        public final long revision, due, interval;
        private final byte[] payload;

        private Entry(String key, long revision, long due, long interval, byte[] payload) {
            this.key = key;
            this.revision = revision;
            this.due = due;
            this.interval = interval;
            this.payload = payload.clone();
        }

        public byte[] payload() { return payload.clone(); }
    }

    public PersistentDeliveryQueue(File file) {
        if (file == null) throw new NullPointerException("queue file");
        this.file = file;
        backup = new File(file.getPath() + ".bak");
        next = new File(file.getPath() + ".new");
    }

    public synchronized long put(String key, long due, long interval, byte[] payload) throws IOException {
        validate(key, due, interval, payload);
        load();
        if (!entries.containsKey(key) && entries.size() >= MAX_ENTRIES)
            throw new IOException("Background delivery queue limit reached");
        if (sequence == Long.MAX_VALUE) throw new IOException("Background delivery revision exhausted");
        long revision = sequence + 1;
        LinkedHashMap<String, Entry> updated = new LinkedHashMap<>(entries);
        updated.put(key, new Entry(key, revision, due, interval, payload));
        write(updated, revision);
        entries = updated;
        sequence = revision;
        return revision;
    }

    public synchronized List<Entry> due(long now) throws IOException {
        if (now < 0) throw new IllegalArgumentException("negative time");
        load();
        List<Entry> result = new ArrayList<>();
        for (Entry entry : entries.values()) if (entry.due <= now) result.add(entry);
        return result;
    }

    public synchronized List<Entry> all() throws IOException {
        load();
        return new ArrayList<>(entries.values());
    }

    public synchronized void cancel(String key) throws IOException {
        load();
        if (!entries.containsKey(key)) return;
        LinkedHashMap<String, Entry> updated = new LinkedHashMap<>(entries);
        updated.remove(key);
        write(updated, sequence);
        entries = updated;
    }

    public synchronized boolean cancel(String key, long revision) throws IOException {
        load();
        Entry current = entries.get(key);
        if (current == null || current.revision != revision) return false;
        cancel(key);
        return true;
    }

    /** Stale completions cannot delete a newer update. Failure/timeout must not call this method. */
    public synchronized boolean acknowledge(String key, long revision, long now) throws IOException {
        if (now < 0) throw new IllegalArgumentException("negative time");
        load();
        Entry current = entries.get(key);
        if (current == null || current.revision != revision) return false;
        LinkedHashMap<String, Entry> updated = new LinkedHashMap<>(entries);
        long nextSequence = sequence;
        if (current.interval > 0) {
            if (sequence == Long.MAX_VALUE) throw new IOException("Background delivery revision exhausted");
            long elapsed = Math.max(0, now - current.due);
            long periods = elapsed / current.interval;
            if (periods == Long.MAX_VALUE ||
                    periods + 1 > (Long.MAX_VALUE - current.due) / current.interval)
                throw new IOException("Background delivery time overflow");
            long nextDue = current.due + (periods + 1) * current.interval;
            nextSequence++;
            updated.put(key, new Entry(key, nextSequence, nextDue, current.interval, current.payload));
        } else {
            updated.remove(key);
        }
        write(updated, nextSequence);
        entries = updated;
        sequence = nextSequence;
        return true;
    }

    private static void validate(String key, long due, long interval, byte[] payload) throws IOException {
        if (key == null || key.isEmpty() || key.length() > 4096 ||
                due < 0 || interval < 0 || payload == null || payload.length > MAX_PAYLOAD)
            throw new IOException("Invalid background delivery record");
    }

    private void load() throws IOException {
        if (entries != null) return;
        if (backup.exists()) {
            if (file.exists() && !file.delete()) throw new IOException("Cannot restore delivery queue");
            if (!backup.renameTo(file)) throw new IOException("Cannot restore delivery queue backup");
        }
        LinkedHashMap<String, Entry> loaded = new LinkedHashMap<>();
        long loadedSequence = 0;
        if (file.exists()) {
            long size = file.length();
            if (size > MAX_FILE) throw new IOException("Background delivery queue file too large");
            try (DataInputStream input = new DataInputStream(new FileInputStream(file))) {
                if (input.readInt() != MAGIC) throw new IOException("Invalid background delivery queue format");
                loadedSequence = input.readLong();
                int count = input.readInt();
                if (loadedSequence < 0 || count < 0 || count > MAX_ENTRIES)
                    throw new IOException("Invalid background delivery queue header");
                for (int n = 0; n < count; n++) {
                    String key = input.readUTF();
                    long revision = input.readLong(), due = input.readLong(), interval = input.readLong();
                    int length = input.readInt();
                    if (length < 0 || length > MAX_PAYLOAD)
                        throw new IOException("Invalid background delivery payload size");
                    byte[] payload = new byte[length];
                    input.readFully(payload);
                    validate(key, due, interval, payload);
                    if (revision <= 0 || revision > loadedSequence || loaded.containsKey(key))
                        throw new IOException("Invalid background delivery revision or duplicate key");
                    loaded.put(key, new Entry(key, revision, due, interval, payload));
                }
                if (input.read() != -1) throw new IOException("Trailing background delivery queue data");
            }
        }
        entries = loaded;
        sequence = loadedSequence;
    }

    private void write(LinkedHashMap<String, Entry> updated, long revision) throws IOException {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (DataOutputStream output = new DataOutputStream(bytes)) {
            output.writeInt(MAGIC);
            output.writeLong(revision);
            output.writeInt(updated.size());
            for (Entry entry : updated.values()) {
                output.writeUTF(entry.key);
                output.writeLong(entry.revision);
                output.writeLong(entry.due);
                output.writeLong(entry.interval);
                output.writeInt(entry.payload.length);
                output.write(entry.payload);
                if (bytes.size() > MAX_FILE) throw new IOException("Background delivery queue file limit reached");
            }
        }
        File parent = file.getAbsoluteFile().getParentFile();
        if (!parent.isDirectory() && !parent.mkdirs())
            throw new IOException("Cannot create background delivery queue directory");
        try (FileOutputStream output = new FileOutputStream(next)) {
            bytes.writeTo(output);
            output.getFD().sync();
        }
        if (file.exists() && !file.renameTo(backup))
            throw new IOException("Cannot preserve background delivery queue");
        if (!next.renameTo(file)) {
            if (backup.exists() && !backup.renameTo(file))
                throw new IOException("Cannot commit or restore background delivery queue");
            throw new IOException("Cannot commit background delivery queue");
        }
        if (backup.exists() && !backup.delete()) {
            entries = null;
            throw new IOException("Cannot finish background delivery queue commit");
        }
    }
}
