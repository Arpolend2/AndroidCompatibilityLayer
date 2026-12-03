package android.os;

import java.util.ArrayList;

public final class Handler {
    private static final class Entry {
        final Looper looper;
        final Runnable runnable;
        final Object token;
        Entry(Looper looper, Runnable runnable, Object token) {
            this.looper = looper; this.runnable = runnable; this.token = token;
        }
    }
    private static final ArrayList<Entry> entries = new ArrayList<>();
    private final Looper looper;
    public static boolean reject;
    public Handler(Looper looper) { this.looper = looper; }
    public boolean post(Runnable runnable) { return postDelayed(runnable, null, 0); }
    public boolean postDelayed(Runnable runnable, long delay) { return postDelayed(runnable, null, delay); }
    public boolean postDelayed(Runnable runnable, Object token, long delay) {
        if (reject) return false;
        entries.add(new Entry(looper, runnable, token));
        return true;
    }
    public void removeCallbacks(Runnable runnable) {
        entries.removeIf(entry -> entry.looper == looper && entry.runnable == runnable);
    }
    public void removeCallbacksAndMessages(Object token) {
        entries.removeIf(entry -> entry.looper == looper && (token == null || entry.token == token));
    }
    public static void runNext(Looper looper) {
        for (int i = 0; i < entries.size(); i++) {
            Entry entry = entries.get(i);
            if (entry.looper == looper) {
                entries.remove(i);
                entry.runnable.run();
                return;
            }
        }
        throw new AssertionError("No queued callback");
    }
}
