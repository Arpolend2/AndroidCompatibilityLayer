package android.os;

public class Handler {
    public interface Callback { boolean handleMessage(Message msg); }
    /*
     * Its looper and that looper's queue, both taken as it is made, as Android 9's Handler has them (mLooper, mQueue, mCallback,
     * mAsynchronous): a message goes to the queue it was made with. A looper of null fails here, where it was given, with the
     * NullPointerException Android's throws, and not at the first message on whichever thread sends it: WeChat 8.0.42's
     * static handler (BusinessStackRecorder) ended four pool threads and the main thread at its sendEmptyMessage, "Attempt
     * to read from field 'android/os/Looper.mQueue' on a null object reference" (issue #81). Apps reach both fields by
     * reflection (WeChat's serial handlers put a looper of theirs in mLooper): their names are Android's.
     */
    final Looper mLooper;
    final MessageQueue mQueue;
    final Callback mCallback;
    final boolean mAsynchronous;
    private static Looper currentOrMain() {
        Looper looper = Looper.myLooper();
        return looper != null ? looper : Looper.getMainLooper();
    }
    public Handler() { this(currentOrMain(), null); }
    public Handler(Callback cb) { this(currentOrMain(), cb); }
    public Handler(Looper l) { this(l, null); }
    public Handler(Looper l, Callback cb) { this(l, cb, false); }
    public Handler(Looper l, Callback cb, boolean async) {
        if (l == null) throw new NullPointerException("Handler requires a Looper on thread " + Thread.currentThread().getName());
        mLooper = l;
        mQueue = l.mQueue;
        mCallback = cb;
        mAsynchronous = async;
    }
    public static Handler createAsync(Looper l) { return new Handler(l, null, true); }
    public final Looper getLooper() { return mLooper; }
    public void handleMessage(Message msg) {}
    public void dispatchMessage(Message msg) {
        if (msg.callback != null) { msg.callback.run(); return; }
        if (mCallback != null && mCallback.handleMessage(msg)) return;
        handleMessage(msg);
    }
    public final boolean post(Runnable r) { return postDelayed(r, 0); }
    public final boolean postDelayed(Runnable r, long ms) {
        // DroidGuard waits synchronously on a Volley RequestFuture during a local Binder
        // call, which can be on this same main thread. This also happens when microG runs
        // as its own app (for example, its reCAPTCHA test), not just inside a client.
        // Delivering Volley's response to that main queue would deadlock it.
        if (ms == 0 && mLooper == Looper.getMainLooper()
                && r.getClass().getName().equals("com.android.volley.ExecutorDelivery$ResponseDeliveryRunnable")
                && (r.getClass().getClassLoader() instanceof megler.ServiceClassLoader
                    || "com.google.android.gms".equals(megler.Native.packageName()))) {
            r.run();
            return true;
        }
        return sendMessageDelayed(Message.obtain(this, r), ms);
    }
    private boolean enqueue(Message m, long uptime) {
        m.target = this;
        if (mAsynchronous) m.setAsynchronous(true);
        return mQueue.enqueue(m, uptime);
    }
    public final boolean postDelayed(Runnable r, Object token, long ms) { Message m = Message.obtain(this, r); m.obj = token; return sendMessageDelayed(m, ms); }
    public final boolean postAtTime(Runnable r, long uptime) { return sendMessageAtTime(Message.obtain(this, r), uptime); }
    public final boolean postAtFrontOfQueue(Runnable r) { return enqueue(Message.obtain(this, r), 0); }
    public final boolean sendMessage(Message m) { return sendMessageDelayed(m, 0); }
    public final boolean sendEmptyMessage(int what) { return sendMessage(Message.obtain(this, what)); }
    public final boolean sendEmptyMessageDelayed(int what, long ms) { return sendMessageDelayed(Message.obtain(this, what), ms); }
    public final boolean sendMessageDelayed(Message m, long ms) { return sendMessageAtTime(m, SystemClock.uptimeMillis() + Math.max(0, ms)); }
    public boolean sendMessageAtTime(Message m, long uptime) { return enqueue(m, uptime); }
    public final void removeCallbacks(Runnable r) { mQueue.remove(this, r, 0, false, null); }
    public final void removeCallbacks(Runnable r, Object token) { mQueue.remove(this, r, 0, false, token); }
    public final void removeMessages(int what) { mQueue.remove(this, null, what, true, null); }
    public final void removeMessages(int what, Object obj) { mQueue.remove(this, null, what, true, obj); }
    public final void removeCallbacksAndMessages(Object token) { mQueue.remove(this, null, 0, false, token); }
    public final boolean hasMessages(int what) { return mQueue.has(this, what); }
    public final Message obtainMessage() { return Message.obtain(this); }
    public final Message obtainMessage(int what) { return Message.obtain(this, what); }
    public final Message obtainMessage(int what, Object obj) { return Message.obtain(this, what, obj); }
    public final Message obtainMessage(int what, int a1, int a2) { return Message.obtain(this, what, a1, a2); }
    public final Message obtainMessage(int what, int a1, int a2, Object obj) { return Message.obtain(this, what, a1, a2, obj); }
    public Handler(Callback cb, boolean async) { this(currentOrMain(), cb, async); }
    public Handler(Looper l, Callback cb, boolean async, boolean shared) { this(l, cb, async); }
    public Handler(boolean async) { this(currentOrMain(), null, async); }
    public static Handler createAsync(Looper l, Callback cb) { return new Handler(l, cb, true); }
    private static Handler sMain;
    public static synchronized Handler getMain() { if (sMain == null) sMain = new Handler(Looper.getMainLooper()); return sMain; }
    public static Handler mainIfNull(Handler h) { return h != null ? h : getMain(); }
    public final boolean postAtTime(Runnable r, Object token, long uptime) { Message m = Message.obtain(this, r); m.obj = token; return sendMessageAtTime(m, uptime); }
    public final boolean postDelayed(Runnable r, int what, long ms) { Message m = Message.obtain(this, r); m.what = what; return sendMessageDelayed(m, ms); }
    public final boolean sendEmptyMessageAtTime(int what, long uptime) { return sendMessageAtTime(Message.obtain(this, what), uptime); }
    public final boolean sendMessageAtFrontOfQueue(Message m) { return enqueue(m, 0); }
    public final boolean executeOrSendMessage(Message m) { if (Looper.myLooper() == mLooper) { dispatchMessage(m); return true; } return sendMessage(m); }
    public final boolean hasCallbacks(Runnable r) { return mQueue.hasCallback(this, r); }
    public final boolean hasMessages(int what, Object obj) { return mQueue.has(this, what, obj, false); }
    public final boolean hasEqualMessages(int what, Object obj) { return mQueue.has(this, what, obj, true); }
    public final boolean hasMessagesOrCallbacks() { return mQueue.hasAny(this); }
    public final void removeEqualMessages(int what, Object obj) { removeMessages(what, obj); }
    public final void removeCallbacksAndEqualMessages(Object token) { removeCallbacksAndMessages(token); }
    public String getMessageName(Message m) { return m.callback != null ? m.callback.getClass().getName() : "0x" + Integer.toHexString(m.what); }
    public String getTraceName(Message m) { return getClass().getName() + ": " + getMessageName(m); }
    public final void dump(android.util.Printer pw, String prefix) { pw.println(prefix + this); }
    public final void dumpMine(android.util.Printer pw, String prefix) { dump(pw, prefix); }
    /** Runs r on this handler's thread and waits for it (Android's hidden runWithScissors). */
    public final boolean runWithScissors(Runnable r, long timeout) {
        if (r == null || timeout < 0) throw new IllegalArgumentException();
        if (Looper.myLooper() == mLooper) { r.run(); return true; }
        final boolean[] done = new boolean[1];
        if (!post(() -> { try { r.run(); } finally { synchronized (done) { done[0] = true; done.notifyAll(); } } })) return false;
        long end = SystemClock.uptimeMillis() + timeout;
        synchronized (done) {
            while (!done[0]) {
                long left = timeout > 0 ? end - SystemClock.uptimeMillis() : 0;
                if (timeout > 0 && left <= 0) return false;
                try { done.wait(left); } catch (InterruptedException e) { return false; }
            }
        }
        return true;
    }
    @Override public String toString() { return "Handler (" + getClass().getName() + ") {" + Integer.toHexString(System.identityHashCode(this)) + "}"; }
}
