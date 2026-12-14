package megler;

import java.util.IdentityHashMap;

public final class Native {
    private static final IdentityHashMap<Thread, Integer> priorities = new IdentityHashMap<>();
    public static int calls;

    public static synchronized int threadPriority(Thread thread, int nice, boolean change) {
        calls++;
        Thread target = thread == null ? Thread.currentThread() : thread;
        if (change) priorities.put(target, nice);
        return priorities.getOrDefault(target, 0);
    }

    public static void threadNice(int nice) { threadPriority(null, nice, true); }
    public static long uptimeNanos() { return System.nanoTime(); }
    public static String packageName() { return "megler.test.priority"; }
    public static void exit() { throw new AssertionError("Unexpected exit"); }
}
