package android.animation;

import java.lang.management.ManagementFactory;

public final class AnimatorListenersTest {
    private static final class TestAnimator extends Animator {
        @Override public long getStartDelay() { return 0; }
        @Override public void setStartDelay(long delay) {}
        @Override public Animator setDuration(long duration) { return this; }
        @Override public long getDuration() { return 0; }
        @Override public void setInterpolator(TimeInterpolator interpolator) {}
        @Override public boolean isRunning() { return true; }
        void notifyStart() { for (AnimatorListener listener : listeners()) listener.onAnimationStart(this); }
    }

    private static final class Listener implements Animator.AnimatorListener {
        int calls;
        Runnable start;
        @Override public void onAnimationStart(Animator animator) { calls++; if (start != null) start.run(); }
        @Override public void onAnimationEnd(Animator animator) {}
        @Override public void onAnimationCancel(Animator animator) {}
        @Override public void onAnimationRepeat(Animator animator) {}
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        TestAnimator animator = new TestAnimator();
        animator.notifyStart();
        Listener first = new Listener(), removed = new Listener(), added = new Listener();
        first.start = () -> { animator.removeListener(removed); animator.addListener(added); };
        animator.addListener(first);
        animator.addListener(removed);
        animator.notifyStart();
        check(first.calls == 1 && removed.calls == 1 && added.calls == 0, "snapshot during mutation");
        animator.notifyStart();
        check(first.calls == 2 && removed.calls == 1 && added.calls == 1, "subsequent listeners");
        animator.removeAllListeners();
        for (int i = 0; i < 50000; i++) animator.notifyStart();
        com.sun.management.ThreadMXBean bean =
                (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        check(bean.isThreadAllocatedMemorySupported(), "thread allocation measurement unavailable");
        bean.setThreadAllocatedMemoryEnabled(true);
        long id = Thread.currentThread().getId(), before = bean.getThreadAllocatedBytes(id);
        int count = 200000;
        for (int i = 0; i < count; i++) animator.notifyStart();
        long bytes = bean.getThreadAllocatedBytes(id) - before;
        System.out.printf("empty listener dispatch: %.1f bytes/call (%d calls)%n", (double) bytes / count, count);
        System.out.println("AnimatorListenersTest passed");
    }
}
