package android.view;

import android.os.Handler;
import java.lang.management.ManagementFactory;
import java.util.ArrayList;

public final class FrameAllocationsTest {
    private static final boolean BASELINE = Boolean.getBoolean("frame.allocations.baseline");
    private static final int ITERATIONS = 20000;
    private static int checks;
    private static volatile Object sink;
    private static final com.sun.management.ThreadMXBean MEMORY =
        (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();

    private static void check(boolean value, String message) {
        checks++;
        if (!value) throw new AssertionError(message);
    }
    private static long allocated() { return MEMORY.getThreadAllocatedBytes(Thread.currentThread().getId()); }
    private static void benchmark(String name, Runnable work, double maxBytes) {
        for (int i = 0; i < ITERATIONS; i++) work.run();
        long before = allocated();
        for (int i = 0; i < ITERATIONS; i++) work.run();
        double perOperation = (allocated() - before) / (double) ITERATIONS;
        System.out.printf("%s: %.2f bytes/op%n", name, perOperation);
        if (!BASELINE) check(perOperation <= maxBytes, name + " allocation budget exceeded: " + perOperation);
    }
    private static void callbacks() throws Exception {
        Choreographer c = Choreographer.getInstance();
        StringBuilder order = new StringBuilder();
        Runnable animation = () -> order.append('a');
        Runnable traversal = () -> order.append('t');
        c.postCallback(Choreographer.CALLBACK_TRAVERSAL, traversal, null);
        c.postCallback(Choreographer.CALLBACK_INPUT, () -> {
            order.append('i');
            c.postCallback(Choreographer.CALLBACK_ANIMATION, animation, null);
        }, null);
        Handler.frame();
        check(order.toString().equals("iat"), "phase order and later-phase posting");
        check(!Handler.hasFrame(), "empty queues stop scheduling");

        final int[] calls = { 0 };
        Choreographer.FrameCallback self = new Choreographer.FrameCallback() {
            public void doFrame(long time) {
                check(time == c.getFrameTimeNanos(), "stable callback time");
                calls[0]++;
                if (calls[0] < 3) c.postFrameCallback(this);
            }
        };
        c.postFrameCallback(self);
        Handler.frame();
        check(calls[0] == 1 && Handler.hasFrame(), "same-phase repost waits for next frame");
        Handler.frame(); Handler.frame();
        check(calls[0] == 3 && !Handler.hasFrame(), "self-post completes");

        Object tokenA = new Object(), tokenB = new Object();
        c.postCallback(Choreographer.CALLBACK_ANIMATION, animation, tokenA);
        c.postCallback(Choreographer.CALLBACK_ANIMATION, animation, tokenB);
        c.removeCallbacks(Choreographer.CALLBACK_ANIMATION, animation, tokenA);
        order.setLength(0); Handler.frame();
        check(order.toString().equals("a"), "remove respects token identity");
        c.postFrameCallbackDelayed(self, 60000);
        Handler.frame();
        check(calls[0] == 3, "future callback not dispatched early");
        c.removeFrameCallback(self);
        Handler.frame();

        final ArrayList<Choreographer.FrameData> data = new ArrayList<>();
        c.postVsyncCallback(data::add);
        Handler.frame();
        Choreographer.FrameData first = data.get(0);
        long time = first.getFrameTimeNanos(), id = first.getPreferredFrameTimeline().getVsyncId();
        check(first.getFrameTimelines()[0] == first.getPreferredFrameTimeline(), "preferred timeline identity");
        check(first.getPreferredFrameTimeline().getDeadlineNanos() == time + c.getFrameIntervalNanos(), "deadline");
        check(first.getPreferredFrameTimeline().getExpectedPresentationTimeNanos() == time + c.getFrameIntervalNanos(), "presentation time");
        c.postVsyncCallback(data::add); Handler.frame();
        check(data.get(1).getPreferredFrameTimeline().getVsyncId() > id, "monotonic vsync ID");
        check(first.getFrameTimeNanos() == time && first.getPreferredFrameTimeline().getVsyncId() == id, "retained snapshot not mutated");

        Runnable failing = () -> { throw new IllegalStateException("test callback"); };
        c.postCallback(Choreographer.CALLBACK_ANIMATION, failing, null);
        c.postCallback(Choreographer.CALLBACK_ANIMATION, animation, null);
        try { Handler.frame(); throw new AssertionError("callback error swallowed"); }
        catch (IllegalStateException expected) { check(expected.getMessage().equals("test callback"), "callback exception propagated"); }
        order.setLength(0);
        c.postCallback(Choreographer.CALLBACK_ANIMATION, animation, null); Handler.frame();
        check(order.toString().equals("a"), "failed batch cleared before reuse");

        // Overflow and cancellation must not retain app callbacks in the bounded record pool.
        for (int i = 0; i < 100; i++) c.postCallback(Choreographer.CALLBACK_COMMIT, animation, tokenA);
        c.removeCallbacks(Choreographer.CALLBACK_COMMIT, null, null);
        Handler.frame();
        java.lang.reflect.Field pool = Choreographer.class.getDeclaredField("mPool");
        pool.setAccessible(true);
        Object entry = pool.get(c);
        int records = 0;
        while (entry != null) {
            Class<?> cls = entry.getClass();
            java.lang.reflect.Field action = cls.getDeclaredField("action"), token = cls.getDeclaredField("token"), next = cls.getDeclaredField("next");
            action.setAccessible(true); token.setAccessible(true); next.setAccessible(true);
            check(action.get(entry) == null && token.get(entry) == null, "pooled callback cleared");
            entry = next.get(entry);
            check(++records <= 64, "pool bounded and acyclic");
        }
    }
    private static MotionEvent move(long time, float x, float y) {
        return MotionEvent.obtain(1, time, MotionEvent.ACTION_MOVE, x, y, 0);
    }
    private static void motion() {
        MotionEvent e = move(10, 100, 200);
        e.offsetLocation(-10, -20);
        e.addBatch(20, 95, 185, 1, 1, 7);
        check(e.getX() == 95 && e.getRawX() == 105 && e.getY() == 185 && e.getRawY() == 205, "batch preserves raw offset");
        check(e.getHistoricalX(0) == 90 && e.getHistoricalY(0) == 180 && e.getHistoricalEventTime(0) == 10, "batch saves previous sample");
        check(e.getMetaState() == 7, "batch meta state");
        MotionEvent.PointerCoords coord = new MotionEvent.PointerCoords(); coord.x = 98; coord.y = 188;
        e.addBatch(30, new MotionEvent.PointerCoords[] { coord }, 9);
        check(e.getX() == 98 && e.getRawX() == 108 && e.getHistorySize() == 2, "coords batch");

        MotionEvent source = move(40, 120, 240);
        source.addBatch(50, 130, 250, 1, 1, 0);
        source.offsetLocation(-50, -60);
        check(e.addBatch(source), "merge compatible move");
        check(e.getX() == 120 && e.getY() == 230 && e.getRawX() == 130 && e.getRawY() == 250, "merge uses screen coordinates");
        check(e.getHistorySize() == 4 && e.getHistoricalX(3) == 110 && e.getHistoricalEventTime(3) == 40, "merge includes source history");
        check(source.getX() == 80 && source.getHistorySize() == 1, "source not mutated");
        check(!e.addBatch(MotionEvent.obtain(0, 1, MotionEvent.ACTION_UP, 0, 0, 0)), "incompatible merge rejected");

        for (int i = 0; i < 300; i++) e.addBatch(100 + i, i, i + 1, 1, 1, 0);
        check(e.getHistorySize() == 256 && e.getHistoricalEventTime(0) == 143 && e.getEventTime() == 399, "history cap drops oldest");
        MotionEvent copy = MotionEvent.obtain(e);
        copy.offsetLocation(9, 10);
        check(copy.getHistoricalX(0) == e.getHistoricalX(0) + 9 && copy.getRawX() == e.getRawX(), "copy owns current and historical coordinates");
        MotionEvent noHistory = MotionEvent.obtainNoHistory(e);
        check(noHistory.getHistorySize() == 0 && noHistory.getX() == e.getX(), "copy without history");

        MotionEvent multi = MotionEvent.meglerObtain(1, 2, MotionEvent.ACTION_POINTER_DOWN | (1 << 8), 2,
            new int[] { 3, 7 }, new float[] { 10, 20 }, new float[] { 30, 40 });
        multi.meglerAddSample(3, new float[] { 11, 21 }, new float[] { 31, 41 });
        MotionEvent split = multi.split(1 << 7);
        check(split.getPointerCount() == 1 && split.getPointerId(0) == 7 && split.getAction() == MotionEvent.ACTION_DOWN, "split pointer action");
        check(split.getX() == 21 && split.getHistoricalX(0) == 20 && split.getHistoricalY(0) == 40, "split history remapped");
        split.offsetLocation(100, 100);
        check(multi.getX(1) == 21 && multi.getHistoricalX(1, 0) == 20, "split does not alias source");
        check(multi.split(1 << 3).getAction() == MotionEvent.ACTION_MOVE, "split removes action pointer");

        MotionEvent scroll = MotionEvent.meglerScroll(10, 20, 3, 4);
        scroll.setEdgeFlags(MotionEvent.EDGE_TOP);
        MotionEvent scrollCopy = MotionEvent.obtainNoHistory(scroll);
        check(scrollCopy.getAxisValue(MotionEvent.AXIS_VSCROLL) == 3 && scrollCopy.getAxisValue(MotionEvent.AXIS_HSCROLL) == 4, "copy retains scroll axes");
        check(scrollCopy.getEdgeFlags() == MotionEvent.EDGE_TOP, "copy retains edge flags");
    }
    public static void main(String[] args) throws Exception {
        if (!MEMORY.isThreadAllocatedMemorySupported()) throw new AssertionError("allocation counters unavailable");
        MEMORY.setThreadAllocatedMemoryEnabled(true);
        if (!BASELINE) { callbacks(); motion(); }
        Choreographer c = Choreographer.getInstance();
        Choreographer.FrameCallback callback = time -> {};
        benchmark("callback post+dispatch", () -> { c.postFrameCallback(callback); Handler.frame(); }, 1);
        Choreographer.VsyncCallback vsync = data -> { sink = data; };
        benchmark("vsync post+dispatch", () -> { c.postVsyncCallback(vsync); Handler.frame(); }, 120);
        MotionEvent e = move(1, 10, 20), source = move(2, 20, 30);
        MotionEvent.PointerCoords coords = new MotionEvent.PointerCoords();
        MotionEvent.PointerCoords[] pointers = { coords };
        benchmark("single-pointer batch", () -> e.addBatch(3, 30, 40, 1, 1, 0), 1);
        benchmark("pointer-coords batch", () -> e.addBatch(4, pointers, 0), 1);
        benchmark("event batch", () -> e.addBatch(source), 1);
        MotionEvent multi = MotionEvent.meglerObtain(0, 1, MotionEvent.ACTION_MOVE, 2,
            new int[] { 1, 2 }, new float[] { 1, 2 }, new float[] { 3, 4 });
        benchmark("pointer split", () -> { sink = multi.split(1 << 2); }, 250);
        System.out.println("frame allocations: " + checks + " checks passed" + (BASELINE ? " (baseline measurement only)" : ""));
    }
}
