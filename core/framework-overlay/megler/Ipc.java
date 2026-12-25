// Megler: Binder between two apps' processes (docs/MICROG.md, "A process of their own").
//
// On Windows 10 Mobile each Android app is a package of its own, in an app container of its own, and what two packages of
// Megler's both reach is the publisher's shared folder. A channel (core/src/run/mg_ipc.c, megler.Native.ipc*) is a file
// there that both processes map, with the file's byte-range locks as its signals: the app's process makes it (the
// client), and the process of the app it binds a service of -- Google Play services' own -- attaches to it (the server,
// started out of sight for the request "megler.Ipc:<the file's name>", or finding the file itself: the flag ipc-host-scan).
//
// Over a channel a transaction goes as Binder's driver carries it: the Parcel's bytes, and its table of objects written
// out (megler.Flat), a Binder in it as a number of the channel's -- the other side makes a proxy of it (RemoteBinder), or
// finds its own object again when the number is one of its own. A call waits on the slot it was made on; a call the other
// side makes back while it serves one (to a binder this side passed it) comes on that same slot, and runs on the thread
// that waits there, as Binder runs it on the waiting thread. A one-way call is acknowledged as it arrives, and run in
// order. The callee sees the caller's uid (Binder.getCallingUid). A proxy the caller lets go of is said to the side that
// made the binder, which lets go of it once every proxy of it is gone.
//
// Each side holds a byte of the file for as long as it lives, and the system lets go of a process's locks however it ends:
// the other side learns of the end at once (a thread waits on that byte), its proxies are dead (DeadObjectException,
// linkToDeath's recipients told), and a service bound across is disconnected (onServiceDisconnected), as when Android's
// service process dies.
//
// What a client binds over a channel: the server's root (handle 0, Host) binds the service in its own process as the
// client's request, and answers its binder. Which bindings go so: megler.Services asks routes() (the flag
// ipc-bind-<package>; Google Play services' once they run in a process of their own, the flag gms-process).
package megler;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.Binder;
import android.os.Bundle;
import android.os.DeadObjectException;
import android.os.Handler;
import android.os.IBinder;
import android.os.IInterface;
import android.os.Looper;
import android.os.Parcel;
import android.os.RemoteException;
import android.os.SystemClock;
import android.util.Log;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.IOException;
import java.lang.ref.ReferenceQueue;
import java.lang.ref.WeakReference;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.IdentityHashMap;

public final class Ipc {
    private Ipc() {}
    static final String TAG = "MeglerIpc";
    /** The folder of the channels' files: beside the services' shared state, which every app's process mounts. */
    public static final String DIR = MicroG.SHARED + "/ipc";
    /** The request a server is started out of sight for (AppRunner): this word and the channel file's name. */
    public static final String MARKER = "megler.Ipc:";

    /* A message's first byte. */
    private static final byte CALL = 1, REPLY = 2, ONEWAY = 3, ACK = 4, RELEASE = 5;
    /* A reply's status. */
    private static final int OK = 0, NOT_HANDLED = 1, NO_TARGET = 2;
    /* The root's handle, and its transactions. */
    static final int ROOT = 0;
    private static final int BIND = 1, UNBIND = 2, START = 3, STOP = 4, BROADCAST = 5, P_QUERY = 6, P_INSERT = 7, P_UPDATE = 8,
        P_DELETE = 9, P_TYPE = 10, P_CALL = 11;
    /* The client's root: what the server's process sends the client's app (a broadcast for it). */
    private static final int DELIVER = 21;
    /* A PendingIntent's sender (Pending): its send. */
    private static final int SEND = 1;
    /* The client's calls: the first 8 slots (mg_ipc.h's MG_IPC_UP), served by the server; the server's: the next 4. */
    private static final int UP = 8, SLOTS = 12;

    // ------------------------------------------------------------------------------------------------ a channel's side

    /** One side of a channel: its exported binders, its proxies of the other side's, the threads that serve its slots. */
    public static final class Connection implements Flat.Live {
        final long ch;
        final boolean server;
        final String peerPackage;
        final int peerUid, peerPid;
        private volatile boolean dead;
        private final Object lock = new Object();
        private final HashMap<Integer, Export> exports = new HashMap<>();
        private final IdentityHashMap<IBinder, Export> exported = new IdentityHashMap<>();
        private int nextId = 1;
        private final HashMap<Integer, ProxyRef> proxies = new HashMap<>();
        private final ArrayList<Runnable> onDeath = new ArrayList<>();
        /* One-way calls, run in the order they came. */
        private final java.util.concurrent.ExecutorService oneway;

        private Connection(long ch, boolean server, String peerPackage) {
            this.ch = ch;
            this.server = server;
            this.peerPackage = peerPackage;
            this.peerUid = Native.ipcPeer(ch, 1);
            this.peerPid = Native.ipcPeer(ch, 0);
            this.oneway = java.util.concurrent.Executors.newSingleThreadExecutor(r -> {
                Thread t = new Thread(r, "ipc-oneway " + peerPackage);
                t.setDaemon(true);
                return t;
            });
        }

        /* The threads that serve the other side's calls (the server: the client's 8 slots; the client: the server's 4), and
           the one that waits for the other side's end. */
        private void start() {
            for (int s = server ? 0 : UP; s < (server ? UP : SLOTS); s++) {
                final int slot = s;
                Thread t = new Thread(() -> serve(slot), "ipc-binder " + peerPackage + " " + slot);
                t.setDaemon(true);
                t.start();
            }
            Thread w = new Thread(() -> { Native.ipcWatch(ch); died(); }, "ipc-watch " + peerPackage);
            w.setDaemon(true);
            w.start();
        }

        public boolean dead() { return dead; }
        public int peerUid() { return peerUid; }
        public String peerPackage() { return peerPackage; }

        /** Run when the other side ends (at once where it has already). */
        public void onDeath(Runnable r) {
            synchronized (lock) {
                if (!dead) { onDeath.add(r); return; }
            }
            r.run();
        }

        /** The proxy of the other side's root: what a client asks of the server. */
        IBinder root() { return proxy(ROOT, false); }

        /** This side's root: what the server answers the client's requests with (handle 0). */
        void setRoot(IBinder root) {
            synchronized (lock) {
                Export e = new Export(ROOT, root);
                e.sent = Integer.MAX_VALUE;
                exports.put(ROOT, e);
                exported.put(root, e);
            }
        }

        private void died() {
            ArrayList<Runnable> told;
            ArrayList<RemoteBinder> gone = new ArrayList<>();
            synchronized (lock) {
                if (dead) return;
                dead = true;
                told = new ArrayList<>(onDeath);
                onDeath.clear();
                for (ProxyRef r : proxies.values()) { RemoteBinder p = r.get(); if (p != null) gone.add(p); }
                proxies.clear();
                exports.clear();
                exported.clear();
            }
            Log.i(TAG, "the channel to " + peerPackage + " (pid " + peerPid + ") is closed: " + gone.size() + " proxies dead");
            for (RemoteBinder p : gone) p.died();
            for (Runnable r : told) {
                try { r.run(); } catch (RuntimeException e) { Log.w(TAG, "after the end of " + peerPackage, e); }
            }
            oneway.shutdown();
            Native.ipcClose(ch);
            synchronized (sClients) { if (sClients.get(peerPackage) == this) sClients.remove(peerPackage); }
        }

        /** This side's end, the other side told (its proxies here dead, as at the other's). */
        public void close() { died(); }

        // ---- binders, written and read for the other side (megler.Flat)

        @Override public void writeBinder(DataOutputStream out, IBinder b) throws IOException {
            if (b == null) { out.writeByte(0); return; }
            if (b instanceof RemoteBinder) {
                RemoteBinder r = (RemoteBinder) b;
                if (r.conn != this) throw new IOException("a binder of a third process's (" + r.conn.peerPackage + ") goes to " + peerPackage + " no further");
                out.writeByte(2);   // the other side's own
                out.writeInt(r.id);
                return;
            }
            Export e;
            synchronized (lock) {
                if (dead) throw new IOException("the channel is closed");
                e = exported.get(b);
                if (e == null) {
                    e = new Export(nextId++, b);
                    exports.put(e.id, e);
                    exported.put(b, e);
                }
                if (e.sent != Integer.MAX_VALUE) e.sent++;
            }
            out.writeByte(1);       // this side's
            out.writeInt(e.id);
        }

        @Override public IBinder readBinder(DataInputStream in) throws IOException {
            int kind = in.readByte();
            if (kind == 0) return null;
            int id = in.readInt();
            if (kind == 2) {
                synchronized (lock) { Export e = exports.get(id); return e == null ? null : e.binder; }
            }
            return proxy(id, true);
        }

        /*
         * A PendingIntent: who made it, its kind, request code, flags and intent, and a binder that sends it where it was made
         * (Pending) -- or its own one, back where it came from. The other side makes a PendingIntent of it whose sends go
         * there (PendingIntent.meglerRemote); an activity's of Google Play services' is started in the app's process, where
         * their activities run.
         */
        @Override public void writePending(DataOutputStream out, android.app.PendingIntent pi) throws IOException {
            IBinder sender = pi.meglerRemoteSender();
            if (sender == null) sender = Pending.of(pi);
            out.writeUTF(pi.getCreatorPackage());
            out.writeInt(pi.meglerKind());
            out.writeInt(pi.meglerRequest());
            out.writeInt(pi.meglerFlags());
            byte[] intent = Flat.intent(pi.meglerIntent());
            out.writeInt(intent.length);
            out.write(intent);
            writeBinder(out, sender);
        }

        @Override public android.app.PendingIntent readPending(DataInputStream in) throws IOException {
            String creator = in.readUTF();
            int kind = in.readInt(), request = in.readInt(), flags = in.readInt();
            byte[] intent = new byte[in.readInt()];
            in.readFully(intent);
            IBinder sender = readBinder(in);
            if (sender instanceof Pending) return ((Pending) sender).pi;
            if (sender == null) return null;
            synchronized (lock) {
                java.lang.ref.WeakReference<android.app.PendingIntent> had = pendings.get(sender);
                android.app.PendingIntent p = had == null ? null : had.get();
                if (p != null) return p;
                p = android.app.PendingIntent.meglerRemote(creator, kind, request, flags, Flat.intent(intent, ContextImpl.app().getClassLoader()), sender);
                pendings.put(sender, new java.lang.ref.WeakReference<>(p));
                return p;
            }
        }
        /* The PendingIntents made for the other side's, by their sender's proxy: one PendingIntent for one of theirs. */
        private final java.util.WeakHashMap<IBinder, java.lang.ref.WeakReference<android.app.PendingIntent>> pendings = new java.util.WeakHashMap<>();

        private RemoteBinder proxy(int id, boolean counted) {
            synchronized (lock) {
                ProxyRef r = proxies.get(id);
                RemoteBinder p = r == null ? null : r.get();
                if (p == null) {
                    reap();
                    p = new RemoteBinder(this, id);
                    r = new ProxyRef(p, this, id);
                    proxies.put(id, r);
                    if (dead) p.died();
                }
                if (counted) r.received++;
                return p;
            }
        }

        /* A proxy the collector took: the other side told, with how many times it was handed this binder. */
        void collected(ProxyRef r) {
            synchronized (lock) { if (proxies.get(r.id) == r) proxies.remove(r.id); }
            if (dead || r.id == ROOT || r.received == 0) return;
            try {
                ByteArrayOutputStream b = new ByteArrayOutputStream(16);
                DataOutputStream out = new DataOutputStream(b);
                out.writeByte(RELEASE);
                out.writeInt(r.id);
                out.writeInt(r.received);
                exchange(b.toByteArray(), null, -1);
            } catch (IOException | RemoteException e) { /* (closed meanwhile) */ }
        }

        private void released(int id, int count) {
            synchronized (lock) {
                Export e = exports.get(id);
                if (e == null || e.sent == Integer.MAX_VALUE) return;
                e.sent -= count;
                if (e.sent <= 0) { exports.remove(id); exported.remove(e.binder); }
            }
        }

        // ---- a call of this side's

        boolean call(int id, int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (dead) throw new DeadObjectException("the process of " + peerPackage + " has ended");
            boolean oneWay = (flags & IBinder.FLAG_ONEWAY) != 0;
            byte[] msg;
            try {
                ByteArrayOutputStream b = new ByteArrayOutputStream(64 + (data != null ? data.dataSize() : 0));
                DataOutputStream out = new DataOutputStream(b);
                out.writeByte(oneWay ? ONEWAY : CALL);
                out.writeInt(id);
                out.writeInt(code);
                out.writeInt(flags);
                writeParcel(out, data);
                msg = b.toByteArray();
            } catch (IOException e) {
                throw new IllegalStateException(e);   // (a stream in memory does not fail)
            }
            byte[] answer = exchange(msg, oneWay ? null : reply, oneWay ? ACK : REPLY);
            if (oneWay) return true;
            int status = ((answer[1] & 0xff) << 24) | ((answer[2] & 0xff) << 16) | ((answer[3] & 0xff) << 8) | (answer[4] & 0xff);
            if (status == NO_TARGET) throw new DeadObjectException("the binder is gone from the process of " + peerPackage);
            return status == OK;
        }

        /*
         * A message out and the answer back, on the slot of the call this thread serves for this channel (a call back while
         * it serves one) or on a slot of its own; whatever the other side sends meanwhile on that slot -- a call back of its
         * own, a one-way call, a release -- is served here. The reply's parcel is read into `reply`. (want -1: an ACK.)
         */
        private byte[] exchange(byte[] msg, Parcel reply, int want) throws RemoteException {
            Serving here = Serving.top();
            // (a one-way call being run has no slot of its own to call back on: Serving's slot -1)
            boolean own = here == null || here.conn != this || here.slot < 0;
            int slot = own ? Native.ipcSlotTake(ch) : here.slot;
            if (slot < 0) throw new DeadObjectException("the process of " + peerPackage + " has ended");
            try {
                if (!Native.ipcSend(ch, slot, msg, msg.length)) { died(); throw new DeadObjectException("the process of " + peerPackage + " has ended"); }
                for (;;) {
                    byte[] m = Native.ipcReceive(ch, slot);
                    if (m == null || m.length == 0) { died(); throw new DeadObjectException("the process of " + peerPackage + " has ended"); }
                    if (m[0] == REPLY || m[0] == ACK) {
                        if (m[0] == REPLY && reply != null) readParcel(m, 5, reply, Thread.currentThread().getContextClassLoader());
                        return m;
                    }
                    served(slot, m);
                }
            } finally {
                if (own) Native.ipcSlotGive(ch, slot);
            }
        }

        // ---- the other side's calls

        private void serve(int slot) {
            for (;;) {
                byte[] m = Native.ipcReceive(ch, slot);
                if (m == null || m.length == 0) { died(); return; }
                served(slot, m);
            }
        }

        /* One message of the other side's on a slot, served, and its answer sent there. */
        private void served(int slot, byte[] m) {
            try {
                DataInputStream in = new DataInputStream(new ByteArrayInputStream(m, 1, m.length - 1));
                switch (m[0]) {
                case CALL: {
                    int id = in.readInt(), code = in.readInt(), flags = in.readInt();
                    byte[] answer = run(slot, id, code, flags, m, 13, true);
                    Native.ipcSend(ch, slot, answer, answer.length);
                    return;
                }
                case ONEWAY: {
                    final int id = in.readInt(), code = in.readInt(), flags = in.readInt();
                    Native.ipcSend(ch, slot, new byte[] { ACK }, 1);
                    oneway.execute(() -> run(-1, id, code, flags, m, 13, false));
                    return;
                }
                case RELEASE:
                    released(in.readInt(), in.readInt());
                    Native.ipcSend(ch, slot, new byte[] { ACK }, 1);
                    return;
                default:
                    Log.w(TAG, "a message of kind " + m[0] + " from " + peerPackage + " is not one there is: the channel is closed");
                    died();
                }
            } catch (IOException e) {
                Log.w(TAG, "a message from " + peerPackage + " cannot be read: the channel is closed", e);
                died();
            }
        }

        /* A call of the other side's run on its target, as the caller's; its REPLY (or null for a one-way call). */
        private byte[] run(int slot, int id, int code, int flags, byte[] m, int at, boolean answer) {
            IBinder target;
            synchronized (lock) { Export e = exports.get(id); target = e == null ? null : e.binder; }
            Parcel data = Parcel.obtain(), reply = answer ? Parcel.obtain() : null;
            int status;
            Serving outer = Serving.top();
            Serving.push(new Serving(this, slot));
            Binder.meglerCallingUid(peerUid);
            try {
                if (target == null) status = NO_TARGET;
                else {
                    ClassLoader l = target.getClass().getClassLoader();
                    readParcel(m, at, data, l);
                    try {
                        status = target.transact(code, data, reply, flags) ? OK : NOT_HANDLED;
                    } catch (RemoteException | RuntimeException e) {
                        // (Binder's way: an exception the callee did not write itself goes to the caller in the reply)
                        status = OK;
                        if (reply != null) {
                            reply.setDataSize(0);
                            reply.setDataPosition(0);
                            reply.writeException(e instanceof RuntimeException ? (RuntimeException) e : new IllegalStateException(e));
                        }
                        if (!answer) Log.w(TAG, "a one-way call of " + peerPackage + "'s threw", e);
                    } catch (Error e) {
                        Log.e(TAG, "a call of " + peerPackage + "'s to " + target + " (" + code + ") ended with an error", e);
                        status = OK;
                        if (reply != null) {
                            reply.setDataSize(0);
                            reply.setDataPosition(0);
                            reply.writeException(new IllegalStateException(e.toString()));
                        }
                    }
                }
            } catch (RuntimeException e) {
                Log.w(TAG, "a call of " + peerPackage + "'s cannot be read", e);
                status = NOT_HANDLED;
            } finally {
                Serving.pop();
                if (outer != null) Binder.meglerCallingUid(outer.conn.peerUid);
                else Binder.meglerCallingUid(-1);
                data.recycle();
            }
            if (!answer) return null;
            try {
                ByteArrayOutputStream b = new ByteArrayOutputStream(64 + reply.dataSize());
                DataOutputStream out = new DataOutputStream(b);
                out.writeByte(REPLY);
                out.writeInt(status);
                writeParcel(out, status == OK ? reply : null);
                return b.toByteArray();
            } catch (IOException e) {
                throw new IllegalStateException(e);
            } finally {
                reply.recycle();
            }
        }

        // ---- a parcel: its bytes, and its table of objects written out (megler.Flat), its Binders through this channel

        private void writeParcel(DataOutputStream out, Parcel p) throws IOException {
            if (p == null) { out.writeInt(0); out.writeInt(0); return; }
            byte[] bytes = p.meglerBytes();
            out.writeInt(bytes.length);
            out.write(bytes);
            byte[] t = Flat.parcelObjects(p, this);
            out.writeInt(t.length);
            out.write(t);
        }

        private void readParcel(byte[] m, int at, Parcel p, ClassLoader l) {
            int n = int32(m, at);
            byte[] bytes = java.util.Arrays.copyOfRange(m, at + 4, at + 4 + n);
            int tn = int32(m, at + 4 + n);
            Flat.restoreParcel(p, bytes, m, at + 8 + n, tn, l != null ? l : ContextImpl.app().getClassLoader(), this);
        }
    }

    private static int int32(byte[] m, int at) {
        return ((m[at] & 0xff) << 24) | ((m[at + 1] & 0xff) << 16) | ((m[at + 2] & 0xff) << 8) | (m[at + 3] & 0xff);
    }

    /** The package of the other app whose call this thread serves now (a provider's getCallingPackage), or null. */
    public static String callingPackage() {
        Serving s = Serving.top();
        return s == null ? null : s.conn.peerPackage;
    }

    /** A PendingIntent of this process's, sent for the other side (Connection.writePending): its binder, one for each. */
    private static final class Pending extends Binder {
        private static final java.util.WeakHashMap<android.app.PendingIntent, Pending> ALL = new java.util.WeakHashMap<>();
        final android.app.PendingIntent pi;
        private Pending(android.app.PendingIntent pi) { this.pi = pi; }
        static Pending of(android.app.PendingIntent pi) {
            synchronized (ALL) {
                Pending p = ALL.get(pi);
                if (p == null) ALL.put(pi, p = new Pending(pi));
                return p;
            }
        }
        @Override protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (code != SEND) return super.onTransact(code, data, reply, flags);
            int resultCode = data.readInt();
            byte[] fill = data.createByteArray();
            try {
                pi.send(ContextImpl.app(), resultCode, fill == null ? null : Flat.intent(fill, ContextImpl.app().getClassLoader()));
                if (reply != null) reply.writeInt(0);
            } catch (android.app.PendingIntent.CanceledException e) {
                if (reply != null) reply.writeInt(1);
            }
            return true;
        }
    }

    /** A PendingIntent of another process's sent where it was made (PendingIntent.meglerRemote's send): false when it was canceled. */
    public static boolean sendRemote(IBinder sender, int code, Intent fill) {
        Parcel data = Parcel.obtain(), reply = Parcel.obtain();
        try {
            data.writeInt(code);
            data.writeByteArray(fill == null ? null : Flat.intent(fill));
            if (!sender.transact(SEND, data, reply, 0) || reply.dataAvail() < 4) return false;
            return reply.readInt() == 0;
        } catch (RemoteException e) {
            return false;
        } finally {
            data.recycle();
            reply.recycle();
        }
    }

    /** A binder this side handed the other: its number, and how many times it went (the other side's proxies of it). */
    private static final class Export {
        final int id;
        final IBinder binder;
        int sent;
        Export(int id, IBinder binder) { this.id = id; this.binder = binder; }
    }

    /** The call a thread serves now, for a call it makes back on the same slot. */
    private static final class Serving {
        final Connection conn;
        final int slot;
        Serving(Connection conn, int slot) { this.conn = conn; this.slot = slot; }
        private static final ThreadLocal<ArrayDeque<Serving>> STACK = ThreadLocal.withInitial(ArrayDeque::new);
        static Serving top() { return STACK.get().peek(); }
        static void push(Serving s) { STACK.get().push(s); }
        static void pop() { STACK.get().pop(); }
    }

    // ------------------------------------------------------------------------------------------------ proxies

    /** A binder of the other side's process: its calls go over the channel. */
    public static final class RemoteBinder implements IBinder {
        final Connection conn;
        final int id;
        private final ArrayList<DeathRecipient> recipients = new ArrayList<>();
        private boolean gone;
        RemoteBinder(Connection conn, int id) { this.conn = conn; this.id = id; }

        @Override public boolean transact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (data != null) data.setDataPosition(0);
            boolean r = conn.call(id, code, data, reply, flags);
            if (reply != null) reply.setDataPosition(0);
            return r;
        }
        @Override public String getInterfaceDescriptor() throws RemoteException {
            Parcel data = Parcel.obtain(), reply = Parcel.obtain();
            try {
                transact(INTERFACE_TRANSACTION, data, reply, 0);
                return reply.readString();
            } finally {
                data.recycle();
                reply.recycle();
            }
        }
        @Override public boolean pingBinder() { return !conn.dead(); }
        @Override public boolean isBinderAlive() { return !conn.dead(); }
        @Override public IInterface queryLocalInterface(String descriptor) { return null; }
        @Override public void dump(java.io.FileDescriptor fd, String[] args) {}
        @Override public void dumpAsync(java.io.FileDescriptor fd, String[] args) {}
        @Override public void linkToDeath(DeathRecipient r, int flags) throws RemoteException {
            synchronized (recipients) {
                if (gone) throw new DeadObjectException("the process of " + conn.peerPackage + " has ended");
                recipients.add(r);
            }
        }
        @Override public boolean unlinkToDeath(DeathRecipient r, int flags) {
            synchronized (recipients) { return recipients.remove(r); }
        }
        void died() {
            ArrayList<DeathRecipient> told;
            synchronized (recipients) {
                if (gone) return;
                gone = true;
                told = new ArrayList<>(recipients);
                recipients.clear();
            }
            for (DeathRecipient r : told) {
                try { r.binderDied(this); } catch (RuntimeException e) { Log.w(TAG, "a death recipient threw", e); }
            }
        }
        @Override public String toString() { return "RemoteBinder{" + conn.peerPackage + " #" + id + "}"; }
    }

    /* The proxies the collector takes, told to the side that made their binders (Connection.collected). */
    private static final ReferenceQueue<RemoteBinder> sGone = new ReferenceQueue<>();
    private static final class ProxyRef extends WeakReference<RemoteBinder> {
        final Connection conn;
        final int id;
        int received;
        ProxyRef(RemoteBinder p, Connection conn, int id) { super(p, sGone); this.conn = conn; this.id = id; }
    }
    /* (Its thread is started with the first proxy: every app's broadcasts ask this class whether one is for a client of its
       process, deliverToClient, and an app that has no channel has no thread of it.) */
    private static boolean sReaping;
    private static synchronized void reap() {
        if (sReaping) return;
        sReaping = true;
        Thread t = new Thread(() -> {
            for (;;) {
                try {
                    ProxyRef r = (ProxyRef) sGone.remove();
                    r.conn.collected(r);
                } catch (InterruptedException e) { /* (on) */ }
            }
        }, "ipc-proxies");
        t.setDaemon(true);
        t.start();
    }

    // ------------------------------------------------------------------------------------------------ the client

    /* The channels to the processes of other apps, by their package. */
    private static final HashMap<String, Connection> sClients = new HashMap<>();
    private static int sNext;

    /** Whether a binding of `intent` goes to another app's process over a channel: the flag ipc-bind-<its package>. */
    public static boolean routes(Intent intent) {
        String pkg = packageOf(intent);
        return pkg != null && !pkg.equals(Native.packageName()) && Native.flag("ipc-bind-" + pkg);
    }

    private static String packageOf(Intent i) {
        if (i == null) return null;
        return i.getComponent() != null ? i.getComponent().getPackageName() : i.getPackage();
    }

    /**
     * The channel to `pkg`'s process, made and its process asked for: started out of sight for the request
     * "megler.Ipc:<file>" (megler_system_host.background_app) or finding the file itself; waited for up to `timeoutMs`. Null
     * where it did not come. Not on the main thread.
     */
    public static Connection connect(String pkg, int timeoutMs) {
        // One opening at a time for a package: the threads that ask meanwhile wait for it, each as long as it waits (the
        // main thread not long, waitFor), and none makes a channel of its own -- the first asks of an app are many at once.
        Opening o;
        boolean mine = false;
        synchronized (sClients) {
            Connection c = sClients.get(pkg);
            if (c != null && !c.dead()) return c;
            o = sOpening.get(pkg);
            if (o == null) {
                o = new Opening();
                sOpening.put(pkg, o);
                mine = true;
            }
        }
        if (!mine) {
            try { o.done.await(timeoutMs, java.util.concurrent.TimeUnit.MILLISECONDS); } catch (InterruptedException e) { /* (as it is) */ }
            return o.result;
        }
        final Opening opening = o;
        if (Looper.myLooper() == Looper.getMainLooper()) {
            // (the main thread does not open it itself: a thread of its own does, as long as it takes, and the main thread waits
            // its own while)
            Thread t = new Thread(() -> open(pkg, opening), "ipc-open " + pkg);
            t.setDaemon(true);
            t.start();
            try { o.done.await(timeoutMs, java.util.concurrent.TimeUnit.MILLISECONDS); } catch (InterruptedException e) { /* (as it is) */ }
            return o.result;
        }
        open(pkg, o);
        return o.result;
    }

    /* An opening of a channel to a package's process, which the threads that ask meanwhile wait for. */
    private static final class Opening {
        final java.util.concurrent.CountDownLatch done = new java.util.concurrent.CountDownLatch(1);
        volatile Connection result;
    }
    private static final HashMap<String, Opening> sOpening = new HashMap<>();
    /* How long a channel's opening is waited for, as long as the other app's cold start takes. */
    private static final int OPEN_MS = 60000;

    private static void open(String pkg, Opening o) {
        try {
            o.result = openNow(pkg, OPEN_MS);
        } finally {
            synchronized (sClients) {
                if (o.result != null) sClients.put(pkg, o.result);
                sOpening.remove(pkg);
            }
            o.done.countDown();
        }
    }

    private static Connection openNow(String pkg, int timeoutMs) {
        new File(DIR).mkdirs();
        String me = Native.packageName();
        long ch = 0;
        String name = null;
        for (int tries = 0; tries < 4 && ch == 0; tries++) {
            synchronized (sClients) { name = pkg + "~" + me + "." + android.os.Process.myPid() + "." + (sNext++) + ".chan"; }
            ch = Native.ipcCreate(DIR + "/" + name, android.os.Process.myUid());
        }
        if (ch == 0) return null;
        long began = SystemClock.uptimeMillis();
        Native.backgroundApp(pkg, MARKER + name, 1);
        if (!Native.ipcReady(ch, timeoutMs)) {
            Log.w(TAG, "the process of " + pkg + " did not take the channel " + name + " in " + timeoutMs + " ms");
            Native.backgroundApp(pkg, MARKER + name, 0);
            Native.ipcClose(ch);
            return null;
        }
        Connection c = new Connection(ch, false, pkg);
        c.setRoot(new ClientRoot(pkg));
        Log.i(TAG, "a channel to " + pkg + " (pid " + c.peerPid + ", uid " + c.peerUid + ") in " + (SystemClock.uptimeMillis() - began) + " ms: " + name);
        final String request = MARKER + name;
        c.onDeath(() -> Native.backgroundApp(pkg, request, 0));
        c.start();
        return c;
    }

    /*
     * How long a call waits for the other app's process: a thread of the app's as long as that process's cold start takes;
     * the main thread no longer than Android lets an app's main thread stand before it calls it not responding (5 s) -- on
     * Android Google Play services' process is there already, and an app's main thread never waits for its start. Past it the
     * call has no answer (a provider's null, no binder), said once.
     */
    private static final int MAIN_WAIT_MS = 5000;
    private static boolean sMainSaid;
    static Connection connectForCall(String pkg, String what) {
        boolean main = Looper.myLooper() == Looper.getMainLooper();
        Connection c = connect(pkg, main ? MAIN_WAIT_MS : OPEN_MS);
        if (c == null && main) {
            synchronized (sClients) { if (sMainSaid) return null; sMainSaid = true; }
            Log.w(TAG, what + " asked on the main thread before the process of " + pkg + " was there: not waited for longer than "
                  + MAIN_WAIT_MS + " ms (the process goes on starting)");
        }
        return c;
    }

    /**
     * The app's start (AppRunner, before its Application is made): where Google Play services run in a process of their own
     * (gms-process) and the app's manifest says it uses them (the meta-data com.google.android.gms.version, which their client
     * library brings), their process is asked for at once, on a thread of its own: it is there by the app's first ask of
     * them, which waited for its cold start before (Facebook: ten seconds on the HP Elite x3, 0.1.0.947).
     */
    public static void warmGms() {
        if (!MicroG.remote() || !Manifest.appMetaData.containsKey("com.google.android.gms.version")) return;
        Thread t = new Thread(() -> {
            long began = SystemClock.uptimeMillis();
            Connection c = connect(GooglePackages.GMS, OPEN_MS);
            Log.i(TAG, "Google Play services' process asked for at the app's start: " + (c != null ? "there in " + (SystemClock.uptimeMillis() - began) + " ms" : "not there"));
        }, "ipc-warm");
        t.setDaemon(true);
        t.start();
    }

    /* A service bound over a channel: its connection, the root's number for it, and the binder it gave. */
    private static final class Remote {
        final Context from;
        final Intent intent;
        final ServiceConnection conn;
        final String pkg;
        volatile Connection channel;
        volatile int number;
        volatile ComponentName name;
        volatile boolean unbound;
        Remote(Context from, Intent intent, ServiceConnection conn, String pkg) { this.from = from; this.intent = intent; this.conn = conn; this.pkg = pkg; }
    }
    private static final java.util.IdentityHashMap<ServiceConnection, Remote> sBound = new java.util.IdentityHashMap<>();

    /** bindService over a channel (routes): the binder comes to onServiceConnected on the main thread; false at once only for nothing to bind. */
    public static boolean bind(Context from, Intent intent, ServiceConnection conn) {
        String pkg = packageOf(intent);
        if (pkg == null) return false;
        Remote r = new Remote(from, new Intent(intent), conn, pkg);
        synchronized (sBound) {
            if (sBound.containsKey(conn)) return true;
            sBound.put(conn, r);
        }
        Thread t = new Thread(() -> bindNow(r, 0), "ipc-bind " + pkg);
        t.setDaemon(true);
        t.start();
        return true;
    }

    private static final Handler sMain = new Handler(Looper.getMainLooper());

    private static void bindNow(Remote r, int again) {
        Connection c = connect(r.pkg, OPEN_MS);
        if (c == null) {
            Log.w(TAG, "no channel to " + r.pkg + " for " + r.intent + ": not bound");
            retry(r, again);
            return;
        }
        Parcel data = Parcel.obtain(), reply = Parcel.obtain();
        try {
            data.writeByteArray(Flat.intent(r.intent));
            c.root().transact(BIND, data, reply, 0);
            reply.readException();
            int number = reply.readInt();
            String name = reply.readString();
            IBinder binder = reply.readStrongBinder();
            if (number == 0) {
                Log.w(TAG, "the process of " + r.pkg + " binds nothing for " + r.intent);
                synchronized (sBound) { sBound.remove(r.conn); }
                return;
            }
            r.channel = c;
            r.number = number;
            r.name = name != null ? ComponentName.unflattenFromString(name) : new ComponentName(r.pkg, "");
            Log.i(TAG, "bound " + r.name.flattenToShortString() + " of the process of " + r.pkg + " over its channel: " + binder);
            c.onDeath(() -> lost(r, again));
            sMain.post(() -> {
                if (r.unbound) return;
                if (binder == null) r.conn.onNullBinding(r.name); else r.conn.onServiceConnected(r.name, binder);
            });
        } catch (RemoteException | RuntimeException e) {
            Log.w(TAG, "binding " + r.intent + " in the process of " + r.pkg + " failed", e);
            retry(r, again);
        } finally {
            data.recycle();
            reply.recycle();
        }
    }

    /* The process of a bound service ended: the client told, and bound again (Android binds a service of BIND_AUTO_CREATE again
       once its process is started again). */
    private static void lost(Remote r, int again) {
        if (r.unbound) return;
        ComponentName name = r.name;
        sMain.post(() -> { if (!r.unbound) r.conn.onServiceDisconnected(name); });
        retry(r, again);
    }

    private static void retry(Remote r, int again) {
        if (r.unbound || again >= 5) {
            synchronized (sBound) { if (!r.unbound) sBound.remove(r.conn); }
            return;
        }
        sMain.postDelayed(() -> {
            if (r.unbound) return;
            Thread t = new Thread(() -> bindNow(r, again + 1), "ipc-bind " + r.pkg);
            t.setDaemon(true);
            t.start();
        }, 1000L << again);
    }

    /** unbindService of a binding made over a channel; false where it is not one. */
    public static boolean unbind(ServiceConnection conn) {
        Remote r;
        synchronized (sBound) { r = sBound.remove(conn); }
        if (r == null) return false;
        r.unbound = true;
        Connection c = r.channel;
        int number = r.number;
        if (c != null && !c.dead() && number != 0) {
            Thread t = new Thread(() -> {
                Parcel data = Parcel.obtain();
                try {
                    data.writeInt(number);
                    c.root().transact(UNBIND, data, null, IBinder.FLAG_ONEWAY);
                } catch (RemoteException e) { /* (its process ended) */ }
                finally { data.recycle(); }
            }, "ipc-unbind " + r.pkg);
            t.setDaemon(true);
            t.start();
        }
        return true;
    }

    /*
     * The client's other asks of the other app's process, through its root: a service started or stopped, a broadcast sent
     * there (each one-way, on a thread of its own: Android's are not waited for either), a binding made at once (bindNow), and
     * that process's providers (RemoteProvider).
     */
    private static void oneWay(String pkg, int code, Intent intent) {
        final byte[] bytes = Flat.intent(intent);
        Thread t = new Thread(() -> {
            Connection c = connect(pkg, OPEN_MS);
            if (c == null) { Log.w(TAG, "no channel to " + pkg + ": " + intent + " is not sent"); return; }
            Parcel data = Parcel.obtain();
            try {
                data.writeByteArray(bytes);
                c.root().transact(code, data, null, IBinder.FLAG_ONEWAY);
            } catch (RemoteException e) {
                Log.w(TAG, "the process of " + pkg + " ended before " + intent + " reached it");
            } finally { data.recycle(); }
        }, "ipc-send " + pkg);
        t.setDaemon(true);
        t.start();
    }
    /** startService of a service of the other app's process. */
    public static void start(String pkg, Intent intent) { oneWay(pkg, START, intent); }
    /** stopService there. */
    public static void stop(String pkg, Intent intent) { oneWay(pkg, STOP, intent); }
    /** A broadcast to the other app's receivers. */
    public static void broadcast(String pkg, Intent intent) { oneWay(pkg, BROADCAST, intent); }

    /** A service of the other app's bound at once, as the system binds one (Geocoder's provider): its binder, or null. */
    public static IBinder bindNow(String pkg, Intent intent, long timeoutMs) {
        Connection c = Looper.myLooper() == Looper.getMainLooper() ? connectForCall(pkg, "a binding of " + intent) : connect(pkg, (int) Math.min(timeoutMs, OPEN_MS));
        if (c == null) return null;
        Parcel data = Parcel.obtain(), reply = Parcel.obtain();
        try {
            data.writeByteArray(Flat.intent(intent));
            c.root().transact(BIND, data, reply, 0);
            reply.readException();
            int number = reply.readInt();
            reply.readString();
            IBinder b = reply.readStrongBinder();
            return number != 0 ? b : null;
        } catch (RemoteException | RuntimeException e) {
            Log.w(TAG, "binding " + intent + " in the process of " + pkg + " at once failed", e);
            return null;
        } finally {
            data.recycle();
            reply.recycle();
        }
    }

    private static final HashMap<String, RemoteProvider> sProviders = new HashMap<>();
    /** A provider of the other app's process, by its authority: its calls go there (one object for each authority). */
    public static android.content.ContentProvider provider(String pkg, String authority) {
        synchronized (sProviders) {
            RemoteProvider p = sProviders.get(authority);
            if (p == null) sProviders.put(authority, p = new RemoteProvider(pkg, authority));
            return p;
        }
    }

    /**
     * A provider of another app's process: each call a transaction of its root, as the caller's. A query's rows come whole,
     * each value by its type (Flat), into a MatrixCursor; a call's Bundle and an insert's values go as Parcelables do.
     */
    static final class RemoteProvider extends android.content.ContentProvider {
        private final String pkg, authority;
        RemoteProvider(String pkg, String authority) { this.pkg = pkg; this.authority = authority; }
        @Override public boolean onCreate() { return true; }

        private Parcel ask(int code, android.net.Uri u, Object... values) {
            Connection c = connectForCall(pkg, "the provider " + authority);
            if (c == null) { Log.w(TAG, "no channel to " + pkg + " for its provider " + authority); return null; }
            Parcel data = Parcel.obtain(), reply = Parcel.obtain();
            try {
                data.writeString(authority);
                data.writeString(u == null ? null : u.toString());
                for (Object v : values) data.writeValue(v);
                c.root().transact(code, data, reply, 0);
                reply.readException();
                return reply;
            } catch (RemoteException | RuntimeException e) {
                Log.w(TAG, "the provider " + authority + " of the process of " + pkg + " failed", e);
                reply.recycle();
                return null;
            } finally {
                data.recycle();
            }
        }
        @Override public android.database.Cursor query(android.net.Uri u, String[] projection, String selection, String[] args, String sort) {
            Parcel r = ask(P_QUERY, u, projection, selection, args, sort);
            if (r == null) return null;
            try {
                if (r.readInt() == 0) return null;
                String[] columns = r.createStringArray();
                int rows = r.readInt();
                android.database.MatrixCursor m = new android.database.MatrixCursor(columns, rows);
                for (int k = 0; k < rows; k++) {
                    Object[] row = new Object[columns.length];
                    for (int j = 0; j < columns.length; j++) row[j] = r.readValue(getClass().getClassLoader());
                    m.addRow(row);
                }
                Bundle extras = r.readBundle(getClass().getClassLoader());
                if (extras != null) m.setExtras(extras);
                return m;
            } finally { r.recycle(); }
        }
        @Override public android.database.Cursor query(android.net.Uri u, String[] projection, Bundle args, android.os.CancellationSignal cancel) {
            if (args == null) return query(u, projection, null, null, null);
            return query(u, projection, args.getString("android:query-arg-sql-selection"), args.getStringArray("android:query-arg-sql-selection-args"),
                         args.getString("android:query-arg-sql-sort-order"));
        }
        @Override public String getType(android.net.Uri u) {
            Parcel r = ask(P_TYPE, u);
            if (r == null) return null;
            try { return r.readString(); } finally { r.recycle(); }
        }
        @Override public android.net.Uri insert(android.net.Uri u, android.content.ContentValues v) {
            Parcel r = ask(P_INSERT, u, valuesOf(v));
            if (r == null) return null;
            try { String s = r.readString(); return s == null ? null : android.net.Uri.parse(s); } finally { r.recycle(); }
        }
        @Override public int update(android.net.Uri u, android.content.ContentValues v, String selection, String[] args) {
            Parcel r = ask(P_UPDATE, u, valuesOf(v), selection, args);
            if (r == null) return 0;
            try { return r.readInt(); } finally { r.recycle(); }
        }
        @Override public int delete(android.net.Uri u, String selection, String[] args) {
            Parcel r = ask(P_DELETE, u, selection, args);
            if (r == null) return 0;
            try { return r.readInt(); } finally { r.recycle(); }
        }
        @Override public Bundle call(String method, String arg, Bundle extras) {
            Parcel r = ask(P_CALL, null, method, arg, extras);
            if (r == null) return null;
            try { return r.readBundle(getClass().getClassLoader()); } finally { r.recycle(); }
        }
        @Override public Bundle call(String authority, String method, String arg, Bundle extras) { return call(method, arg, extras); }
    }

    /* ContentValues across, as a map of its keys and values (Megler's ContentValues keeps itself in a parcel's table, this
       process's object), and back. */
    static java.util.HashMap<String, Object> valuesOf(android.content.ContentValues v) {
        if (v == null) return null;
        java.util.HashMap<String, Object> m = new java.util.HashMap<>();
        for (String k : v.keySet()) m.put(k, v.get(k));
        return m;
    }
    @SuppressWarnings("unchecked")
    static android.content.ContentValues contentValues(Object o) {
        if (!(o instanceof java.util.Map)) return null;
        android.content.ContentValues v = new android.content.ContentValues();
        for (java.util.Map.Entry<Object, Object> e : ((java.util.Map<Object, Object>) o).entrySet()) {
            String k = String.valueOf(e.getKey());
            Object x = e.getValue();
            if (x == null) v.putNull(k);
            else if (x instanceof String) v.put(k, (String) x);
            else if (x instanceof Integer) v.put(k, (Integer) x);
            else if (x instanceof Long) v.put(k, (Long) x);
            else if (x instanceof Double) v.put(k, (Double) x);
            else if (x instanceof Float) v.put(k, (Float) x);
            else if (x instanceof Boolean) v.put(k, (Boolean) x);
            else if (x instanceof Short) v.put(k, (Short) x);
            else if (x instanceof Byte) v.put(k, (Byte) x);
            else if (x instanceof byte[]) v.put(k, (byte[]) x);
            else v.put(k, x.toString());
        }
        return v;
    }

    /** The client's root: what the other app's process sends this app -- a broadcast for it (deliverToClient). */
    private static final class ClientRoot extends Binder {
        private final String pkg;
        ClientRoot(String pkg) { this.pkg = pkg; }
        @Override protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (code != DELIVER) return super.onTransact(code, data, reply, flags);
            Intent i = Flat.intent(data.createByteArray(), ContextImpl.app().getClassLoader());
            if (i == null) return true;
            String permission = data.dataAvail() > 0 ? data.readString() : null;
            String also = data.dataAvail() > 0 ? data.readString() : null;
            boolean holdsAlso = data.dataAvail() > 0 && data.readInt() != 0;
            postBroadcast(i, permission, also, holdsAlso);
            Log.i(TAG, "a broadcast from the process of " + pkg + " for this app: " + i);
            return true;
        }
    }

    /**
     * A broadcast this process sends for another app whose process has a channel to it (its client, Google Play services'
     * FCM message for an app): sent there through the client's root, and true; false where there is no such client.
     */
    private static Connection clientTarget(Intent i) {
        String pkg = packageOf(i);
        if (pkg == null || pkg.equals(Native.packageName())) return null;
        Connection c = null;
        synchronized (sServed) {
            for (Connection s : sServed.values()) if (!s.dead() && pkg.equals(s.peerPackage)) c = s;
        }
        return c;
    }

    public static boolean hasClientTarget(Intent i) { return clientTarget(i) != null; }

    public static boolean deliverToClient(Intent i, String permission, String also, boolean holdsAlso) {
        String pkg = packageOf(i);
        Connection c = clientTarget(i);
        if (c == null) return false;
        final Connection to = c;
        final byte[] bytes = Flat.intent(i);
        Thread t = new Thread(() -> {
            Parcel data = Parcel.obtain();
            try {
                data.writeByteArray(bytes);
                data.writeString(permission);
                data.writeString(also);
                data.writeInt(holdsAlso ? 1 : 0);
                to.root().transact(DELIVER, data, null, IBinder.FLAG_ONEWAY);
            } catch (RemoteException e) { Log.w(TAG, "the process of " + pkg + " ended before a broadcast for it reached it"); }
            finally { data.recycle(); }
        }, "ipc-deliver " + pkg);
        t.setDaemon(true);
        t.start();
        return true;
    }

    private static void postBroadcast(Intent intent, String permission, String also, boolean holdsAlso) {
        if (!sMain.post(() -> {
            try { Broadcasts.sendFromIpc(intent, permission, also, holdsAlso); }
            catch (RuntimeException e) { Log.w(TAG, "IPC broadcast rejected: " + e); }
        })) Log.w(TAG, "IPC broadcast rejected: main looper is unavailable");
    }

    // ------------------------------------------------------------------------------------------------ the server

    /* The channels this process serves, by their file's name. */
    private static final HashMap<String, Connection> sServed = new HashMap<>();
    /* Files the scan could not take up, by when it first tried: one is tried again for 15 s (a client may not have made it
       whole yet when the scan finds it), then left. */
    private static final HashMap<String, Long> sTried = new HashMap<>();

    /** A request this process was started for, or is handed while it runs (AppRunner): a channel to take up. */
    public static boolean requested(String request) {
        if (request == null || !request.startsWith(MARKER)) return false;
        final String name = request.substring(MARKER.length());
        Thread t = new Thread(() -> accept(name), "ipc-accept");
        t.setDaemon(true);
        t.start();
        return true;
    }

    /** The channel of that file taken up: attached to, and its client's calls served. False where it is not a live client's. */
    public static boolean accept(String name) {
        if (name.indexOf('/') >= 0 || name.indexOf('\\') >= 0 || !name.endsWith(".chan")) return false;
        int tilde = name.indexOf('~');
        String me = Native.packageName();
        if (tilde <= 0 || !name.substring(0, tilde).equals(me)) return false;
        synchronized (sServed) {
            Connection c = sServed.get(name);
            if (c != null && !c.dead()) return true;
        }
        long ch = Native.ipcAttach(DIR + "/" + name, android.os.Process.myUid());
        if (ch == 0) return false;
        // (the client's package is the name's part after "~" but for its last three: pid, number and "chan")
        String[] parts = name.substring(tilde + 1).split("\\.");
        String client = parts.length > 3 ? String.join(".", java.util.Arrays.copyOf(parts, parts.length - 3)) : name.substring(tilde + 1);
        Connection c = new Connection(ch, true, client);
        Host host = new Host(c);
        c.setRoot(host);
        c.onDeath(host::clientEnded);
        synchronized (sServed) { sServed.put(name, c); }
        Log.i(TAG, "the channel of " + client + " (pid " + c.peerPid + ", uid " + c.peerUid + ") taken up: " + name + "; memory "
              + (Native.memoryInUse() >> 20) + " MB of " + (Native.memoryLimit() >> 20));
        watchServed();
        c.start();
        return true;
    }

    /*
     * While this process serves channels, once a minute: which, and its memory against the limit the shell has (Windows'
     * for a package out of sight was 70 MB on the HP): whether Windows lets a process serving Google Play services live
     * out of sight, and how big it is there, is for a phone's log to say (with the shell's own lines: the limit changed,
     * the use counted over it, suspended, the task canceled).
     */
    private static boolean sWatching;
    private static void watchServed() {
        synchronized (sServed) {
            if (sWatching) return;
            sWatching = true;
        }
        Thread t = new Thread(() -> {
            long began = SystemClock.uptimeMillis();
            for (;;) {
                SystemClock.sleep(60000);
                StringBuilder who = new StringBuilder();
                int n = 0;
                synchronized (sServed) {
                    for (Connection c : sServed.values()) if (!c.dead()) { who.append(n++ > 0 ? ", " : "").append(c.peerPackage); }
                }
                Log.i(TAG, "serving " + n + " channel(s)" + (n > 0 ? " (" + who + ")" : "") + " " + (SystemClock.uptimeMillis() - began) / 60000
                      + " min after the first; memory " + (Native.memoryInUse() >> 20) + " MB of " + (Native.memoryLimit() >> 20));
            }
        }, "ipc-served");
        t.setDaemon(true);
        t.start();
    }

    /** The flag ipc-host-scan: this process looks for channels made for it (the tests' two processes, which no shell starts). */
    public static void scanIfAsked() {
        if (!Native.flag("ipc-host-scan")) return;
        Thread t = new Thread(() -> {
            String prefix = Native.packageName() + "~";
            for (;;) {
                String[] names = new File(DIR).list();
                if (names != null) for (String n : names) {
                    if (!n.startsWith(prefix) || !n.endsWith(".chan")) continue;
                    long now = SystemClock.uptimeMillis();
                    synchronized (sServed) {
                        Long first = sTried.get(n);
                        if (sServed.containsKey(n) || (first != null && now - first > 15000)) continue;
                    }
                    if (!accept(n)) synchronized (sServed) { if (!sTried.containsKey(n)) sTried.put(n, now); }
                }
                SystemClock.sleep(200);
            }
        }, "ipc-scan");
        t.setDaemon(true);
        t.start();
        Log.i(TAG, "looking for channels made for " + Native.packageName() + " (the flag ipc-host-scan)");
    }

    /** The server's root: binds what its client asks for in this process, as the client's request. */
    private static final class Host extends Binder {
        private final Connection conn;
        private final HashMap<Integer, ServiceConnection> bound = new HashMap<>();
        private int next = 1;
        Host(Connection conn) { this.conn = conn; }

        @Override protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            switch (code) {
            case BIND: {
                // (its service is made once the Application is: the 20 s for its binding count from there)
                AppRunner.awaitCreated(30000);
                Intent intent = Flat.intent(data.createByteArray(), ContextImpl.app().getClassLoader());
                final Object done = new Object();
                final IBinder[] got = new IBinder[1];
                final ComponentName[] name = new ComponentName[1];
                final boolean[] came = new boolean[1];
                ServiceConnection sc = new ServiceConnection() {
                    @Override public void onServiceConnected(ComponentName n, IBinder b) {
                        synchronized (done) { got[0] = b; name[0] = n; came[0] = true; done.notifyAll(); }
                    }
                    @Override public void onServiceDisconnected(ComponentName n) {}
                    @Override public void onNullBinding(ComponentName n) {
                        synchronized (done) { name[0] = n; came[0] = true; done.notifyAll(); }
                    }
                };
                boolean asked = intent != null && ContextImpl.app().bindService(intent, sc, Context.BIND_AUTO_CREATE);
                long until = SystemClock.uptimeMillis() + 20000;
                synchronized (done) {
                    while (asked && !came[0] && SystemClock.uptimeMillis() < until) {
                        try { done.wait(until - SystemClock.uptimeMillis()); } catch (InterruptedException e) { break; }
                    }
                }
                int number = 0;
                if (asked && came[0]) {
                    synchronized (bound) { number = next++; bound.put(number, sc); }
                } else if (asked) {
                    ContextImpl.app().unbindService(sc);
                }
                Log.i(TAG, conn.peerPackage + " binds " + intent + (number != 0 ? ": " + name[0] : ": nothing"));
                reply.writeNoException();
                reply.writeInt(number);
                reply.writeString(name[0] != null ? name[0].flattenToString() : null);
                reply.writeStrongBinder(got[0]);
                return true;
            }
            case START: case STOP: case BROADCAST: {
                Intent intent = Flat.intent(data.createByteArray(), ContextImpl.app().getClassLoader());
                if (intent == null) return true;
                Context app = AppRunner.application() != null ? AppRunner.application() : ContextImpl.app();
                Log.i(TAG, conn.peerPackage + (code == START ? " starts " : code == STOP ? " stops " : " sends ") + intent);
                if (code == BROADCAST) postBroadcast(intent, null, null, false);
                else sMain.post(() -> {
                    if (code == START) app.startService(intent);
                    else app.stopService(intent);
                });
                return true;
            }
            case P_QUERY: case P_INSERT: case P_UPDATE: case P_DELETE: case P_TYPE: case P_CALL:
                provide(code, data, reply);
                return true;
            case UNBIND: {
                ServiceConnection sc;
                synchronized (bound) { sc = bound.remove(data.readInt()); }
                if (sc != null) sMain.post(() -> ContextImpl.app().unbindService(sc));
                return true;
            }
            default:
                return super.onTransact(code, data, reply, flags);
            }
        }

        /* A call of the client's to a provider of this process's, its answer in `reply` (RemoteProvider). */
        private void provide(int code, Parcel data, Parcel reply) {
            // (a call that came before this process's Application was made -- the channel is taken up first -- waits for it,
            // as one waits on Android for the provider's process to start and publish it)
            if (!AppRunner.awaitCreated(30000)) Log.w(TAG, "a provider call of " + conn.peerPackage + "'s before this app's Application was made, 30 s on");
            ClassLoader l = ContextImpl.app().getClassLoader();
            String authority = data.readString(), uri = data.readString();
            android.net.Uri u = uri == null ? android.net.Uri.parse("content://" + authority) : android.net.Uri.parse(uri);
            android.content.ContentResolver r = ContextImpl.app().getContentResolver();
            reply.writeNoException();
            switch (code) {
            case P_QUERY: {
                String[] projection = (String[]) data.readValue(l);
                String selection = (String) data.readValue(l);
                String[] args = (String[]) data.readValue(l);
                String sort = (String) data.readValue(l);
                android.database.Cursor c = r.query(u, projection, selection, args, sort);
                if (c == null) { reply.writeInt(0); return; }
                try {
                    reply.writeInt(1);
                    String[] columns = c.getColumnNames();
                    reply.writeStringArray(columns);
                    reply.writeInt(c.getCount());
                    c.moveToPosition(-1);
                    while (c.moveToNext())
                        for (int j = 0; j < columns.length; j++) {
                            switch (c.getType(j)) {
                            case android.database.Cursor.FIELD_TYPE_NULL: reply.writeValue(null); break;
                            case android.database.Cursor.FIELD_TYPE_INTEGER: reply.writeValue(c.getLong(j)); break;
                            case android.database.Cursor.FIELD_TYPE_FLOAT: reply.writeValue(c.getDouble(j)); break;
                            case android.database.Cursor.FIELD_TYPE_BLOB: reply.writeValue(c.getBlob(j)); break;
                            default: reply.writeValue(c.getString(j));
                            }
                        }
                    reply.writeBundle(c.getExtras());
                } finally { c.close(); }
                return;
            }
            case P_TYPE: reply.writeString(r.getType(u)); return;
            case P_INSERT: {
                android.net.Uri made = r.insert(u, contentValues(data.readValue(l)));
                reply.writeString(made == null ? null : made.toString());
                return;
            }
            case P_UPDATE:
                reply.writeInt(r.update(u, contentValues(data.readValue(l)), (String) data.readValue(l), (String[]) data.readValue(l)));
                return;
            case P_DELETE:
                reply.writeInt(r.delete(u, (String) data.readValue(l), (String[]) data.readValue(l)));
                return;
            case P_CALL: {
                String method = (String) data.readValue(l), arg = (String) data.readValue(l);
                Bundle extras = (Bundle) data.readValue(l);
                reply.writeBundle(r.call(u, method, arg, extras));
                return;
            }
            }
        }

        /* The client's process ended: what it bound here is unbound, as Android does when a client process dies. */
        void clientEnded() {
            ArrayList<ServiceConnection> all;
            synchronized (bound) { all = new ArrayList<>(bound.values()); bound.clear(); }
            for (ServiceConnection sc : all) sMain.post(() -> ContextImpl.app().unbindService(sc));
            if (!all.isEmpty()) Log.i(TAG, conn.peerPackage + " ended: " + all.size() + " of its bindings here undone");
        }
    }
}
