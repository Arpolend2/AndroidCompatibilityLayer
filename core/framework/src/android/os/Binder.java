package android.os;

/** A local binder: everything runs in one process here, so transact() calls onTransact() directly. */
public class Binder implements IBinder {
    private IInterface mOwner;
    private String mDescriptor;
    public Binder() {}
    public Binder(String descriptor) { mDescriptor = descriptor; }
    private static final ThreadLocal<Caller> sCaller = new ThreadLocal<>();
    private static final class Caller {
        final int uid, pid;
        Caller(int uid, int pid) { this.uid = uid; this.pid = pid; }
    }
    private static final ThreadLocal<java.util.HashMap<Long, Caller>> sCleared = new ThreadLocal<>();
    private static final java.util.concurrent.atomic.AtomicLong sNextIdentity = new java.util.concurrent.atomic.AtomicLong();
    private static final java.util.concurrent.ConcurrentHashMap<Thread, int[]> sMeglerRelayed = new java.util.concurrent.ConcurrentHashMap<>();
    private static final long RELAYED = 0x4D45474C52450001L, RELAYED_CLEARED = 0x4D45474C52450002L;

    /** @hide */
    public static void meglerCallingUid(int uid) {
        if (uid < 0) sMeglerRelayed.remove(Thread.currentThread());
        else sMeglerRelayed.put(Thread.currentThread(), new int[] { uid, 0 });
    }
    public static final int getCallingPid() { Caller caller = sCaller.get(); return caller == null ? Process.myPid() : caller.pid; }
    public static final int getCallingUid() {
        Caller caller = sCaller.get();
        if (caller != null) return caller.uid;
        int[] relayed = sMeglerRelayed.get(Thread.currentThread());
        if (relayed != null) return relayed[1] == 0 ? relayed[0] : Process.myUid();
        return megler.Callers.callingUid();
    }
    public static final int getCallingUidOrThrow() { return getCallingUid(); }
    public static final UserHandle getCallingUserHandle() { return UserHandle.getUserHandleForUid(getCallingUid()); }
    public static final long clearCallingIdentity() {
        Caller caller = sCaller.get();
        if (caller != null) {
            java.util.HashMap<Long, Caller> cleared = sCleared.get();
            if (cleared == null) { cleared = new java.util.HashMap<>(); sCleared.set(cleared); }
            long token = Long.MIN_VALUE | sNextIdentity.incrementAndGet();
            cleared.put(token, caller);
            sCaller.set(new Caller(Process.myUid(), Process.myPid()));
            return token;
        }
        int[] relay = sMeglerRelayed.get(Thread.currentThread());
        if (relay != null) {
            boolean alreadyCleared = relay[1] != 0;
            relay[1] = 1;
            return alreadyCleared ? RELAYED_CLEARED : RELAYED;
        }
        return megler.Callers.clear(false);
    }
    public static final void restoreCallingIdentity(long token) {
        if (token < 0) {
            java.util.HashMap<Long, Caller> cleared = sCleared.get();
            Caller caller = cleared != null ? cleared.remove(token) : null;
            if (caller == null) throw new IllegalStateException("Unknown calling identity token");
            if (cleared.isEmpty()) sCleared.remove();
            sCaller.set(caller);
        } else if (token == RELAYED || token == RELAYED_CLEARED) {
            int[] relay = sMeglerRelayed.get(Thread.currentThread());
            if (relay != null) relay[1] = token == RELAYED_CLEARED ? 1 : 0;
        } else {
            megler.Callers.restore(token);
        }
    }
    /** Dispatch a call using identity supplied by the owner of the authenticated transport. */
    public static boolean meglerTransactWithCaller(IBinder binder, int code, Parcel data, Parcel reply,
                                                    int flags, int uid, int pid) throws RemoteException {
        if (binder == null || uid < 0 || pid <= 0) throw new IllegalArgumentException("Invalid caller");
        Caller previous = sCaller.get();
        java.util.HashMap<Long, Caller> before = sCleared.get();
        java.util.Set<Long> saved = before == null ? java.util.Collections.emptySet() : new java.util.HashSet<>(before.keySet());
        sCaller.set(new Caller(uid, pid));
        try { return binder.transact(code, data, reply, flags); }
        finally {
            if (previous == null) sCaller.remove();
            else sCaller.set(previous);
            java.util.HashMap<Long, Caller> cleared = sCleared.get();
            if (cleared != null) {
                cleared.keySet().retainAll(saved);
                if (cleared.isEmpty()) sCleared.remove();
            }
        }
    }
    public static final int getThreadStrictModePolicy() { return 0; }
    public static final void setThreadStrictModePolicy(int policyMask) {}
    public static final void flushPendingCommands() {}
    public static final void joinThreadPool() {}
    public static boolean isProxy(IInterface iface) { return false; }
    public void attachInterface(IInterface owner, String descriptor) { mOwner = owner; mDescriptor = descriptor; }
    public String getInterfaceDescriptor() { return mDescriptor; }
    public boolean pingBinder() { return true; }
    public boolean isBinderAlive() { return true; }
    public IInterface queryLocalInterface(String descriptor) { if (mDescriptor != null && mDescriptor.equals(descriptor)) return mOwner; return null; }
    protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
        if (code == INTERFACE_TRANSACTION) { if (reply != null) reply.writeString(getInterfaceDescriptor()); return true; }
        return false;
    }
    public void dump(java.io.FileDescriptor fd, String[] args) {}
    public void dumpAsync(java.io.FileDescriptor fd, String[] args) {}
    protected void dump(java.io.FileDescriptor fd, java.io.PrintWriter fout, String[] args) {}
    public final boolean transact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
        if (data != null) data.setDataPosition(0);
        boolean r = onTransact(code, data, reply, flags);
        if (reply != null) reply.setDataPosition(0);
        return r;
    }
    public void linkToDeath(DeathRecipient recipient, int flags) {}
    public boolean unlinkToDeath(DeathRecipient recipient, int flags) { return true; }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public static final boolean CHECK_PARCEL_SIZE = false;
    public static boolean LOG_RUNTIME_EXCEPTION;
    public static final int UNSET_WORKSOURCE = -1;
    public static android.os.IBinder allowBlocking(android.os.IBinder p0) { return null; }
    public static void allowBlockingForCurrentThread() {}
    public static void blockUntilThreadAvailable() {}
    public static long clearCallingWorkSource() { return 0L; }
    public static void copyAllowBlocking(android.os.IBinder p0, android.os.IBinder p1) {}
    public static android.os.IBinder defaultBlocking(android.os.IBinder p0) { return null; }
    public static void defaultBlockingForCurrentThread() {}
    public static void disableStackTracking() {}
    public static void enableStackTracking() {}
    public static int getCallingUidOrWtf(java.lang.String p0) { return 0; }
    public static int getCallingWorkSourceUid() { return 0; }
    public static boolean isDirectlyHandlingTransaction() { return false; }
    public static boolean isDirectlyHandlingTransactionNative() { return false; }
    public static boolean isStackTrackingEnabled() { return false; }
    public static void restoreCallingWorkSource(long p0) {}
    public static long setCallingWorkSourceUid(int p0) { return 0L; }
    public static void setDumpDisabled(java.lang.String p0) {}
    public static void setGlobalInheritRt(boolean p0) {}
    public static void setIsDirectlyHandlingTransactionOverride(boolean p0) {}
    public static void setProxyTransactListener(android.os.Binder.ProxyTransactListener p0) {}
    public static void setWarnOnBlocking(boolean p0) {}
    public static void transactionCallback(int p0, int p1, int p2, int p3) {}
    public void forceDowngradeToSystemStability() {}
    public android.os.IBinder getExtension() { return (android.os.IBinder) megler.Fill.get(meglerFill, "Extension"); }
    public int getMaxTransactionId() { return 0; }
    public java.lang.String getTransactionName(int p0) { return null; }
    public java.lang.String getTransactionTraceName(int p0) { return null; }
    public int handleShellCommand(android.os.ParcelFileDescriptor p0, android.os.ParcelFileDescriptor p1, android.os.ParcelFileDescriptor p2, java.lang.String[] p3) { return 0; }
    public void markVintfStability() {}
    protected void onUnhandledException(int p0, int p1, java.lang.Exception p2) {}
    public void setExtension(android.os.IBinder p0) { meglerFill = megler.Fill.put(meglerFill, "Extension", p0); }
    public void setInheritRt(boolean p0) {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static class PropagateWorkSourceTransactListener implements android.os.Binder.ProxyTransactListener {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public PropagateWorkSourceTransactListener() {}
        public void onTransactEnded(java.lang.Object p0) {}
        public java.lang.Object onTransactStarted(android.os.IBinder p0, int p1) { return null; }
    }
    public interface ProxyTransactListener {
        void onTransactEnded(java.lang.Object p0);
        java.lang.Object onTransactStarted(android.os.IBinder p0, int p1);
        default java.lang.Object onTransactStarted(android.os.IBinder p0, int p1, int p2) { return null; }
    }
    // ---- end of generated nested classes
}
