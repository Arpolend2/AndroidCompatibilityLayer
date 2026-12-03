package android.animation;

import java.lang.management.ManagementFactory;

public final class ValueAnimatorUpdateTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        ValueAnimator animator = new ValueAnimator();
        int[] calls = new int[3];
        ValueAnimator.AnimatorUpdateListener added = a -> calls[2]++;
        ValueAnimator.AnimatorUpdateListener removed = a -> calls[1]++;
        ValueAnimator.AnimatorUpdateListener first = a -> {
            calls[0]++;
            a.removeUpdateListener(removed);
            a.addUpdateListener(added);
        };
        animator.addUpdateListener(first);
        animator.addUpdateListener(removed);
        animator.animateValue(.5f);
        check(calls[0] == 1 && calls[1] == 1 && calls[2] == 0, "multiple listener snapshot");
        animator.animateValue(.5f);
        check(calls[0] == 2 && calls[1] == 1 && calls[2] == 1, "subsequent listeners");
        animator.removeAllUpdateListeners();
        animator.addUpdateListener(a -> { calls[0]++; a.removeAllUpdateListeners(); a.addUpdateListener(added); });
        animator.animateValue(.5f);
        check(calls[0] == 3 && calls[2] == 1, "single listener snapshot");
        animator.animateValue(.5f);
        check(calls[2] == 2, "single listener replacement");
        animator.removeAllUpdateListeners();
        animator.addUpdateListener(a -> calls[0]++);
        for (int i = 0; i < 50000; i++) animator.animateValue(.5f);
        com.sun.management.ThreadMXBean bean =
                (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        check(bean.isThreadAllocatedMemorySupported(), "thread allocation measurement unavailable");
        bean.setThreadAllocatedMemoryEnabled(true);
        long id = Thread.currentThread().getId(), before = bean.getThreadAllocatedBytes(id);
        int count = 200000;
        for (int i = 0; i < count; i++) animator.animateValue(.5f);
        long bytes = bean.getThreadAllocatedBytes(id) - before;
        System.out.printf("single update listener: %.1f bytes/call (%d calls)%n", (double) bytes / count, count);
        System.out.println("ValueAnimatorUpdateTest passed");
    }
}
