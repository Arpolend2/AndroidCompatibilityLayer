// Overlay of core/framework/src/android/view/Choreographer.java (tools/build-framework.sh).
// It differs in postVsyncCallback and removeVsyncCallback, which were signatures alone, the frame data they give,
// getLooper and the frame times (getLastFrameTimeNanos and the like), which were nulls and zeros.
// Callback records are pooled and frame data uses typed fields, without per-post boxing or maps.
package android.view;

import android.os.Handler;
import android.os.Looper;
import java.util.ArrayList;

/** Frames at 60 Hz on the main looper: input is already in, then animations, then the window's traversal (ViewRoot). */
public final class Choreographer {
    public interface FrameCallback { void doFrame(long frameTimeNanos); }
    public static final int CALLBACK_INPUT = 0, CALLBACK_ANIMATION = 1, CALLBACK_INSETS_ANIMATION = 2, CALLBACK_TRAVERSAL = 3, CALLBACK_COMMIT = 4;
    private static final long FRAME_NS = 16_666_667L;
    private static final ThreadLocal<Choreographer> sThread = new ThreadLocal<>();
    private static Choreographer sMain;
    private final Handler mHandler;
    @SuppressWarnings("unchecked")
    private final ArrayList<CallbackRecord>[] mQueues = new ArrayList[5];
    private final ArrayList<CallbackRecord> mReady = new ArrayList<>();
    private static final int MAX_POOL = 64;
    private CallbackRecord mPool;
    private int mPoolSize;
    private static final class CallbackRecord {
        Object action, token;
        long dueNanos;
        CallbackRecord next;
    }
    private boolean mScheduled, mInFrame;
    private long mLastFrame;
    private final Runnable mDoFrame = this::doFrame;

    private Choreographer(Looper l) {
        mHandler = new Handler(l);
        for (int i = 0; i < 5; i++) mQueues[i] = new ArrayList<>();
        android.util.Log.i("Megler", "frame allocations: callback pool=64, typed vsync, reusable child snapshots, input batching without temporary arrays");
    }
    public static Choreographer getInstance() {
        Choreographer c = sThread.get();
        if (c == null) {
            Looper l = Looper.myLooper() != null ? Looper.myLooper() : Looper.getMainLooper();
            if (l == Looper.getMainLooper() && sMain != null) c = sMain;
            else { c = new Choreographer(l); if (l == Looper.getMainLooper()) sMain = c; }
            sThread.set(c);
        }
        return c;
    }
    public static Choreographer getMainThreadInstance() { if (sMain == null) sMain = new Choreographer(Looper.getMainLooper()); return sMain; }
    public static long getFrameDelay() { return 16; }
    public static void setFrameDelay(long d) {}
    public long getFrameTime() { return mLastFrame / 1_000_000L; }
    public long getFrameTimeNanos() { return mLastFrame; }
    public long getFrameIntervalNanos() { return FRAME_NS; }

    private synchronized void add(int type, Object cb, Object token, long delayMs) {
        ArrayList<CallbackRecord> queue = mQueues[type];
        CallbackRecord entry = mPool;
        if (entry == null) entry = new CallbackRecord();
        else { mPool = entry.next; entry.next = null; mPoolSize--; }
        entry.action = cb;
        entry.token = token;
        entry.dueNanos = System.nanoTime() + delayMs * 1_000_000L;
        queue.add(entry);
        schedule();
    }
    /* Only under this choreographer's lock; ready records stay owned until their callbacks finish. */
    private void recycle(CallbackRecord entry) {
        entry.action = entry.token = null;
        if (mPoolSize < MAX_POOL) { entry.next = mPool; mPool = entry; mPoolSize++; }
    }
    private synchronized void recycleReady() {
        for (int i = 0; i < mReady.size(); i++) recycle(mReady.get(i));
        mReady.clear();
    }
    private void schedule() {
        if (mScheduled || mInFrame) return;
        mScheduled = true;
        long now = System.nanoTime(), next = Math.max(now, mLastFrame + FRAME_NS);
        mHandler.postDelayed(mDoFrame, Math.max(0, (next - now) / 1_000_000L));
    }
    /* Android's own, which apps reach by reflection (TikTok Lite posts a commit callback through it). */
    private void postCallbackDelayedInternal(int type, Object action, Object token, long delayMs) { add(type, action, token, delayMs); }
    public void postCallback(int type, Runnable r, Object token) { add(type, r, token, 0); }
    public void postCallbackDelayed(int type, Runnable r, Object token, long delayMs) { add(type, r, token, delayMs); }
    public void removeCallbacks(int type, Runnable r, Object token) { remove(type, r, token); }
    public void postFrameCallback(FrameCallback cb) { add(CALLBACK_ANIMATION, cb, null, 0); }
    public void postFrameCallbackDelayed(FrameCallback cb, long delayMs) { add(CALLBACK_ANIMATION, cb, null, delayMs); }
    public void removeFrameCallback(FrameCallback cb) { remove(CALLBACK_ANIMATION, cb, null); }
    private synchronized void remove(int type, Object cb, Object token) {
        ArrayList<CallbackRecord> q = mQueues[type];
        for (int i = q.size() - 1; i >= 0; i--) {
            CallbackRecord e = q.get(i);
            if ((cb == null || e.action == cb) && (token == null || e.token == token)) { q.remove(i); recycle(e); }
        }
    }

    private void doFrame() {
        long now = System.nanoTime();
        synchronized (this) {
            mScheduled = false;
            mInFrame = true;
            mLastFrame = now;
        }
        try {
            for (int type = 0; type < mQueues.length; type++) {
                synchronized (this) {
                    ArrayList<CallbackRecord> queue = mQueues[type];
                    int keep = 0;
                    int count = queue.size();
                    long due = System.nanoTime();
                    for (int i = 0; i < count; i++) {
                        CallbackRecord entry = queue.get(i);
                        if (entry.dueNanos <= due) mReady.add(entry);
                        else queue.set(keep++, entry);
                    }
                    while (queue.size() > keep) queue.remove(queue.size() - 1);
                }
                for (int i = 0; i < mReady.size(); i++) {
                    Object callback = mReady.get(i).action;
                    if (callback instanceof FrameCallback) ((FrameCallback) callback).doFrame(now);
                    else if (callback instanceof VsyncCallback) ((VsyncCallback) callback).onVsync(frameData(now));
                    else ((Runnable) callback).run();
                }
                recycleReady();
            }
        } finally {
            recycleReady();
            synchronized (this) {
                mInFrame = false;
                for (ArrayList<CallbackRecord> queue : mQueues) {
                    if (!queue.isEmpty()) {
                        schedule();
                        break;
                    }
                }
            }
        }
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public static android.view.Choreographer getSfInstance() { return null; }
    public static void releaseInstance() {}
    public static long subtractFrameDelay(long p0) { return 0L; }
    /* The frame's times as Android's has them: the frame shown one interval after it began, its deadline then too. */
    public long getExpectedPresentationTimeMillis() { return (mLastFrame + FRAME_NS) / 1_000_000L; }
    public long getFrameDeadline() { return mLastFrame + FRAME_NS; }
    public long getLastFrameTimeNanos() { return mLastFrame; }
    public long getLatestExpectedPresentTimeNanos() { return mLastFrame + FRAME_NS; }
    public android.os.Looper getLooper() { return mHandler.getLooper(); }
    public void onWaitForBufferRelease(long p0) {}
    /*
     * A vsync callback (Android 13) is called at the next frame, as a frame callback is, with the frame's data: its time and
     * one timeline, the frame shown an interval later. Both were signatures alone, and what waited for one waited for ever:
     * YouTube's watch page left the panel under its player empty and showed no controls when the video was tapped (0.1.0.704).
     */
    public void postVsyncCallback(android.view.Choreographer.VsyncCallback cb) {
        if (cb == null) throw new IllegalArgumentException("callback must not be null");
        add(CALLBACK_ANIMATION, cb, null, 0);
    }
    public void removeVsyncCallback(android.view.Choreographer.VsyncCallback cb) {
        if (cb == null) throw new IllegalArgumentException("callback must not be null");
        remove(CALLBACK_ANIMATION, cb, null);
    }
    /** For megler.ViewRoot's frame watch: what this choreographer waits for, said in a line. */
    public synchronized String meglerState() {
        long now = System.nanoTime();
        StringBuilder b = new StringBuilder();
        b.append("frame scheduled ").append(mScheduled).append(", in a frame ").append(mInFrame)
         .append(", its frame's message queued ").append(mHandler.hasCallbacks(mDoFrame))
         .append(", the last frame ").append(mLastFrame == 0 ? "never" : (now - mLastFrame) / 1_000_000L + " ms ago")
         .append(", pooled callbacks ").append(mPoolSize);
        final String[] names = { "input", "animation", "insets animation", "traversal", "commit" };
        for (int t = 0; t < mQueues.length; t++) {
            ArrayList<CallbackRecord> q = mQueues[t];
            if (q.isEmpty()) continue;
            b.append("; ").append(names[t]).append(' ').append(q.size()).append(':');
            for (int i = 0; i < Math.min(3, q.size()); i++) {
                CallbackRecord e = q.get(i);
                b.append(' ').append(e.action == null ? "null" : e.action.getClass().getName()).append(" due in ").append((e.dueNanos - now) / 1_000_000L).append(" ms");
            }
        }
        return b.toString();
    }
    private long mVsyncId;
    private FrameData frameData(long frameTimeNanos) {
        FrameTimeline t = new FrameTimeline();
        t.vsyncId = ++mVsyncId;
        t.expectedPresentationTimeNanos = frameTimeNanos + FRAME_NS;
        t.deadlineNanos = frameTimeNanos + FRAME_NS;
        FrameData d = new FrameData();
        d.frameTimeNanos = frameTimeNanos;
        d.frameTimelines = new FrameTimeline[] { t };
        d.preferredFrameTimeline = t;
        return d;
    }
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static class FrameData {
        private long frameTimeNanos;
        private FrameTimeline[] frameTimelines;
        private FrameTimeline preferredFrameTimeline;
        public long getFrameTimeNanos() { return frameTimeNanos; }
        public android.view.Choreographer.FrameTimeline[] getFrameTimelines() { return frameTimelines; }
        public android.view.Choreographer.FrameTimeline getPreferredFrameTimeline() { return preferredFrameTimeline; }
        protected FrameData() {}
    }
    public static class FrameTimeline {
        private long deadlineNanos, expectedPresentationTimeNanos, vsyncId;
        public long getDeadlineNanos() { return deadlineNanos; }
        public long getExpectedPresentationTimeNanos() { return expectedPresentationTimeNanos; }
        public long getVsyncId() { return vsyncId; }
        protected FrameTimeline() {}
    }
    public interface VsyncCallback {
        void onVsync(android.view.Choreographer.FrameData p0);
    }
    // ---- end of generated nested classes
}
