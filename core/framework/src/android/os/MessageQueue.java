package android.os;

/**
 * Messages by time; next() waits for the first that is due. Also polls Megler's input queue, so touches reach the UI thread.
 * When nothing is due, the idle handlers run, as Android runs them: once for each message next() returns, and one that
 * answers false is removed. Launcher3 waits for the main thread to be idle that way before each step of loading its apps;
 * with handlers that never ran, Nova Launcher waited ten seconds at each.
 *
 * An interrupt of the thread does not end the wait for a message, as it does not end Android's (which waits in epoll,
 * where Thread.interrupt reaches nothing): the wait goes on, and the thread has its flag again as next() returns, for the
 * message's code to find as it does there. Here it ended the Looper: next() returned null, as for a queue that has quit.
 */
public final class MessageQueue {
    private Message head;
    private boolean quitting;
    private final boolean quitAllowed;
    private final java.util.ArrayList<IdleHandler> mIdleHandlers = new java.util.ArrayList<>();
    public MessageQueue() { this(true); }
    MessageQueue(boolean quitAllowed) { this.quitAllowed = quitAllowed; }
    public interface IdleHandler { boolean queueIdle(); }
    public void addIdleHandler(IdleHandler h) {
        if (h == null) throw new NullPointerException("Can't add a null IdleHandler");
        synchronized (this) { mIdleHandlers.add(h); notifyAll(); }
    }
    public void removeIdleHandler(IdleHandler h) { synchronized (this) { mIdleHandlers.remove(h); } }
    /** Whether nothing is due now. */
    public boolean isIdle() { synchronized (this) { return head == null || SystemClock.uptimeMillis() < head.when; } }

    /** A watchdog snapshot: do not call a handler, callback, or message payload while inspecting the queue. */
    public synchronized String meglerPending(int max) {
        long now = SystemClock.uptimeMillis();
        int count = 0;
        StringBuilder entries = new StringBuilder();
        for (Message p = head; p != null; p = p.next, count++) {
            if (count >= max) continue;
            entries.append(count == 0 ? ": " : "; ");
            if (p.callback != null) entries.append(p.callback.getClass().getName());
            else {
                if (p.target != null) entries.append(p.target.getClass().getName()).append(' ');
                entries.append("what 0x").append(Integer.toHexString(p.what));
            }
            if (p.when <= now) entries.append(", due ").append(now - p.when).append(" ms ago");
            else entries.append(", due in ").append(p.when - now).append(" ms");
        }
        return count + " message(s)" + entries;
    }

    synchronized boolean enqueue(Message m, long when) {
        if (quitting) return false;
        m.when = when;
        if (head == null || when < head.when) { m.next = head; head = m; notifyAll(); }
        else { Message p = head; while (p.next != null && p.next.when <= when) p = p.next; m.next = p.next; p.next = m; }
        return true;
    }
    synchronized void remove(Handler h, Runnable r, int what, boolean byWhat, Object token) {
        Message prev = null, p = head;
        while (p != null) {
            boolean hit = p.target == h && (byWhat ? p.what == what && (token == null || p.obj == token) : (r == null || p.callback == r) && (token == null || p.obj == token));
            if (byWhat == false && r == null && token == null) hit = p.target == h;
            if (hit) { if (prev == null) head = p.next; else prev.next = p.next; p = p.next; }
            else { prev = p; p = p.next; }
        }
    }
    synchronized boolean has(Handler h, int what) { for (Message p = head; p != null; p = p.next) if (p.target == h && p.what == what) return true; return false; }
    synchronized boolean has(Handler h, int what, Object obj, boolean equal) {
        for (Message p = head; p != null; p = p.next)
            if (p.target == h && p.what == what && (obj == null || (equal ? obj.equals(p.obj) : p.obj == obj))) return true;
        return false;
    }
    synchronized boolean hasCallback(Handler h, Runnable r) { for (Message p = head; p != null; p = p.next) if (p.target == h && p.callback == r && r != null) return true; return false; }
    synchronized boolean hasAny(Handler h) { for (Message p = head; p != null; p = p.next) if (p.target == h) return true; return false; }
    synchronized void quit(boolean safely) {
        if (!quitAllowed) throw new IllegalStateException("This message queue is not allowed to quit");
        if (quitting) return;
        quitting = true;
        if (!safely) {
            head = null;
        } else {
            long cutoff = SystemClock.uptimeMillis();
            if (head != null && head.when > cutoff) head = null;
            if (head != null) {
                Message last = head;
                while (last.next != null && last.next.when <= cutoff) last = last.next;
                last.next = null;
            }
        }
        notifyAll();
    }

    private boolean mNativeLooper;
    Message next(boolean main) {
        // The idle handlers still to run before this call returns a message: -1 until it first finds nothing due.
        int pendingIdle = -1;
        boolean interrupted = false;
        for (;;) {
            if (main) Looper.deliverInput();
            mNativeLooper = megler.Native.nativeLooperPoll();
            IdleHandler[] idlers = null;
            synchronized (this) {
                long now = SystemClock.uptimeMillis();
                if (head != null && (quitting || head.when <= now)) {
                    Message m = head; head = m.next; m.next = null;
                    if (interrupted) Thread.currentThread().interrupt();
                    return m;
                }
                // (A queue that has quit ends once what quit(safe) left is handled.)
                if (quitting) { if (interrupted) Thread.currentThread().interrupt(); return null; }
                if (pendingIdle < 0) pendingIdle = mIdleHandlers.size();
                if (pendingIdle > 0) idlers = mIdleHandlers.toArray(new IdleHandler[0]);
                else {
                    long wait = head == null ? 8 : Math.min(8, head.when - now);
                    if (!main) wait = head == null ? (mNativeLooper ? 8 : 0) : Math.max(1, mNativeLooper ? Math.min(8, head.when - now) : head.when - now);
                    try { if (wait <= 0) wait(); else wait(wait); } catch (InterruptedException e) { interrupted = true; }
                }
            }
            if (idlers == null) continue;
            // Outside the lock: a handler may post, or add and remove handlers.
            for (IdleHandler h : idlers) {
                boolean keep = false;
                try { keep = h.queueIdle(); } catch (Throwable t) { android.util.Log.e("MessageQueue", "IdleHandler threw exception", t); }
                if (!keep) synchronized (this) { mIdleHandlers.remove(h); }
            }
            pendingIdle = 0;
        }
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public void addOnFileDescriptorEventListener(java.io.FileDescriptor p0, int p1, android.os.MessageQueue.OnFileDescriptorEventListener p2) {}
    public boolean isPolling() { return false; }
    public android.os.Message peekLastMessageForTest() { return null; }
    public int postSyncBarrier() { return 0; }
    public void removeOnFileDescriptorEventListener(java.io.FileDescriptor p0) {}
    public void removeSyncBarrier(int p0) {}
    public void resetForTest() {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public interface OnFileDescriptorEventListener {
        int EVENT_ERROR = 4;
        int EVENT_INPUT = 1;
        int EVENT_OUTPUT = 2;
        int onFileDescriptorEvents(java.io.FileDescriptor p0, int p1);
    }
    // ---- end of generated nested classes
}
