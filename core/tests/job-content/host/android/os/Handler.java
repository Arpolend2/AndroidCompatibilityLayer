package android.os;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;

public final class Handler {
    private static final List<Entry> queue = new ArrayList<>();
    private static final class Entry {
        final Runnable task;
        final long when;
        Entry(Runnable task, long when) { this.task = task; this.when = when; }
    }

    public Handler(Looper looper) {}
    public boolean post(Runnable task) { return postAtTime(task, SystemClock.now); }
    public boolean postDelayed(Runnable task, long delay) { return postAtTime(task, SystemClock.now + delay); }
    public boolean postAtTime(Runnable task, long when) { return queue.add(new Entry(task, when)); }
    public void removeCallbacks(Runnable task) { queue.removeIf(entry -> entry.task == task); }
    public static void advance(long millis) {
        long end = SystemClock.now + millis;
        while (!queue.isEmpty()) {
            queue.sort(Comparator.comparingLong(entry -> entry.when));
            Entry next = queue.get(0);
            if (next.when > end) break;
            queue.remove(0);
            SystemClock.now = Math.max(SystemClock.now, next.when);
            next.task.run();
        }
        SystemClock.now = end;
    }
}
