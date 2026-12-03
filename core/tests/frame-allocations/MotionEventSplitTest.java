package android.view;

import java.lang.management.ManagementFactory;

public final class MotionEventSplitTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static MotionEvent.PointerCoords point(float x, float y) {
        MotionEvent.PointerCoords p = new MotionEvent.PointerCoords();
        p.x = x; p.y = y;
        return p;
    }

    public static void main(String[] args) {
        MotionEvent original = MotionEvent.meglerObtain(1, 2, MotionEvent.ACTION_MOVE, 2,
                new int[] {1, 3}, new float[] {10, 30}, new float[] {20, 40});
        original.addBatch(3, new MotionEvent.PointerCoords[] {point(11, 21), point(31, 41)}, 0);
        MotionEvent first = original.split((1 << 1) | (1 << 3));
        MotionEvent second = original.split((1 << 1) | (1 << 3));
        check(first.getHistorySize() == 1 && first.getHistoricalX(1, 0) == 30
                && first.meglerHistoricalRawY(1, 0) == 40, "split preserves history");
        first.offsetLocation(5, 6);
        check(first.getX(0) == 16 && first.getRawX(0) == 11 && original.getX(0) == 11,
                "local offset does not alter source or raw coordinates");
        original.addBatch(4, new MotionEvent.PointerCoords[] {point(12, 22), point(32, 42)}, 0);
        check(first.getRawX(0) == 11 && second.getRawX(1) == 31, "source batch does not alter splits");
        first.meglerAddSample(5, new float[] {50, 60}, new float[] {70, 80});
        check(first.getRawX(0) == 50 && original.getRawX(0) == 12 && second.getRawX(0) == 11,
                "split batch does not alter siblings or source");
        MotionEvent update = MotionEvent.meglerObtain(1, 6, MotionEvent.ACTION_MOVE, 2,
                new int[] {1, 3}, new float[] {90, 100}, new float[] {110, 120});
        check(second.addBatch(update) && second.getRawX(0) == 90 && original.getRawX(0) == 12,
                "event batch detaches shared raw coordinates");
        MotionEvent one = MotionEvent.obtain(1, 2, MotionEvent.ACTION_MOVE, 5, 7, 0);
        MotionEvent oneSplit = one.split(1);
        oneSplit.addBatch(3, 8, 9, 1, 1, 0);
        check(one.getRawX() == 5 && oneSplit.getRawX() == 8, "single pointer batch isolation");
        MotionEvent pointers = MotionEvent.meglerObtain(1, 2,
                MotionEvent.ACTION_POINTER_DOWN | (1 << MotionEvent.ACTION_POINTER_INDEX_SHIFT), 2,
                new int[] {1, 3}, new float[] {1, 2}, new float[] {3, 4});
        check(pointers.split(1 << 1).getAction() == MotionEvent.ACTION_MOVE, "omitted action pointer");
        check(pointers.split(1 << 3).getAction() == MotionEvent.ACTION_DOWN, "single action pointer");
        check(pointers.split((1 << 1) | (1 << 3)).getAction() == pointers.getAction(), "all action pointers");
        for (int i = 0; i < 50000; i++) one.split(1);
        com.sun.management.ThreadMXBean bean =
                (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        check(bean.isThreadAllocatedMemorySupported(), "thread allocation measurement unavailable");
        bean.setThreadAllocatedMemoryEnabled(true);
        long id = Thread.currentThread().getId(), before = bean.getThreadAllocatedBytes(id);
        int count = 200000;
        for (int i = 0; i < count; i++) {
            MotionEvent event = one.split(1);
            if (event.getRawX() != 5) throw new AssertionError();
        }
        long bytes = bean.getThreadAllocatedBytes(id) - before;
        System.out.printf("single pointer split: %.1f bytes/call (%d calls)%n", (double) bytes / count, count);
        System.out.println("MotionEventSplitTest passed");
    }
}
