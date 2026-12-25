// Overlay of core/framework/src/android/os/Parcel.java (tools/build-framework.sh).
// It differs in how a Parcelable is read back. The original keeps a Parcelable written into a parcel as itself and hands
// the same object to the reader, which is right while writer and reader share their classes. A service package an app hosts
// (megler.ServiceClassLoader: microG) has classes of its own with the same names as the app's (the Play services client
// library's GetServiceRequest, Feature, Scope...), and a transaction between them then handed one side an object of the
// other side's class: microG's broker could not read Play Store's GetServiceRequest ("Error reading
// com.google.android.gms.common.internal.GetServiceRequest"), and every Play services API Play Store asked for failed.
// Now a reader that says what it wants -- a Creator (readTypedObject, createTypedArray, createTypedArrayList, readTypedList,
// readTypedArray) or a class loader (readParcelable, readParcelableArray, readParcelableList, readValue, readArrayList) --
// gets an object of its own class: when the one kept is of another class of that name, it is written out and read in
// through the reader's creator, as between two processes. Objects of the same class come back as themselves, as before.
//
// And those typed readers read Android's own layout too. The Play services client library writes its typed arrays and
// lists itself (SafeParcelWriter): the count, then each item after a non-zero word, written out in place -- which is what
// Android's createTypedArray reads. The original read an index into its table there, and microG's broker got some other
// object of the table ("bici cannot be cast to [Ljava/lang/Object;" in createTypedArray, Play Store's every request). A
// reference into the table is now a mark word and the index, and a typed reader that finds no mark reads Android's layout.
// And readBundle with a class loader gives the bundle that loader (Bundle.setClassLoader makes its objects of another
// class scope again as the loader's, as Android unparcels a bundle with its loader).
// And the bytes marshall gives carry the table of objects with them, and unmarshall gives a parcel its table back (see
// marshall): Facebook keeps an activity's Parcelables as their marshalled bytes, and Messenger, restoring one in a parcel of
// its own, read null for every object in it and ended.
// appendFrom also preserves local object references when the destination already has objects; unmarshalled bytes without
// their local object table cannot acquire references from the destination.
// And those bytes carry their objects written out as well (megler.Flat.objects), which a parcel unmarshalled in another
// process, or in the app run again, makes them from: VK keeps its account's UserId as such bytes in a file, read null for it
// once started again, and ended (SessionManagementInitTaskLogic).
// And a parcel's bytes and its table can be taken apart and put together again (meglerBytes, meglerObjects, meglerRestore):
// megler.Flat writes a Parcelable for another app's process so, its table's objects each written out in turn.
// And a Serializable of the app's classes is read as the reader's class where another class scope reads it (adaptSerializable).
// And a Bundle written into a parcel has its descriptors duplicated, the copy owning them, as a transaction delivers them
// (withOwnDescriptors): the writer may close its own once the call is made.
// Everything else is the original's, unchanged.
package android.os;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;

/**
 * A parcel as Android lays it out: little-endian values in a byte buffer, each padded to 4 bytes, strings as UTF-16 with a
 * length -- so dataPosition()/setDataPosition() and code that patches sizes into a header (SafeParcelable, used throughout
 * Google Play services) work. Objects that live in this process (Bundles, Parcelables, binders, file descriptors, lists, maps)
 * are kept in a side table and written as their index, so they come back as the same objects.
 */
@SuppressWarnings({"unchecked", "rawtypes"})
public final class Parcel {
    private byte[] mBuf = new byte[64];
    private int mSize, mPos;
    private final ArrayList<Object> mObjects = new ArrayList<>();
    private final java.util.TreeSet<Integer> mObjectPositions = new java.util.TreeSet<>();
    private boolean mDeferFdReturns;
    private final java.util.IdentityHashMap<ParcelFileDescriptor, Boolean> mReturnedFds = new java.util.IdentityHashMap<>();
    private final java.util.IdentityHashMap<ParcelFileDescriptor, Boolean> mOwnedReplyFds = new java.util.IdentityHashMap<>();
    private Parcel() {}
    public static Parcel obtain() { return new Parcel(); }
    public static Parcel obtain(IBinder b) { return new Parcel(); }
    public void recycle() {
        mSize = 0; mPos = 0; clearObjects(); mObjectPositions.clear(); mReturnedFds.clear();
        for (ParcelFileDescriptor fd : mOwnedReplyFds.keySet()) {
            try { fd.closeWithError("Binder descriptor transfer failed"); }
            catch (java.io.IOException e) { System.err.println("Parcel reply descriptor close failed"); }
        }
        mOwnedReplyFds.clear();
        mDeferFdReturns = false;
    }
    public int dataSize() { return mSize; }
    public int dataAvail() { return Math.max(0, mSize - mPos); }
    public int dataPosition() { return mPos; }
    public int dataCapacity() { return mBuf.length; }
    public void setDataPosition(int p) { if (p < 0) throw new IllegalArgumentException("Position cannot be negative"); mPos = p; }
    public void setDataSize(int s) { if (s < 0) throw new IllegalArgumentException("Negative size"); grow(s); mSize = s; if (mPos > s) mPos = s; mObjectPositions.removeIf(p -> p + 8 > s); }
    public void setDataCapacity(int c) { grow(c); }
    private void grow(int n) { if (n > mBuf.length) mBuf = java.util.Arrays.copyOf(mBuf, Math.max(n, mBuf.length * 2)); }
    private int put(int n) { int at = mPos; grow(at + n); mPos = at + n; if (mPos > mSize) mSize = mPos; if (n > 0) mObjectPositions.subSet(Math.max(0, at - 7), true, at + n, false).clear(); return at; }
    private int take(int n) { int at = mPos; if (at + n > mSize) { mPos = mSize; return -1; } mPos = at + n; return at; }
    private static int pad(int n) { return (n + 3) & ~3; }
    /*
     * marshall() and unmarshall(): the parcel's bytes, and with them its table of objects (lists, maps, bundles, Parcelables,
     * CharSequences: whatever writeObj kept), which the bytes only point into. A parcel with objects is marshalled to its
     * bytes and a trailer of 16 bytes -- a mark, a number, the objects' count, a mark -- and the table is kept under that
     * number (MARSHALLED, at most MARSHALLED_KEPT of them, the oldest let go first), together with their positions;
     * unmarshall takes the trailer off,
     * and the parcel has the same objects again. Bytes without object references have no trailer. The objects went
     * with the parcel that wrote them, and a parcel unmarshalled from its bytes read nulls where they had been: Facebook
     * keeps an activity's Parcelables as their marshalled bytes (com.facebook.base.activity.parcel.OpaqueParcelable,
     * restored by unmarshall and its creator), and Messenger, opening a conversation, read null for the list a photo
     * editor's layers had been written as, "Failed to restore", and ended ("Required value was null", in its composer's
     * camera configuration, 0.1.0.673). The tables kept hold what they name (a bundle, a bitmap written into the parcel) for
     * as long as they are kept: 2048 of them, the last used, which an activity's state saved and restored is well within, so
     * that an app that marshalls all the time keeps no more than that alive on a phone allowed 390 MB.
     *
     * Bytes kept past the process (a file) find no table there, so the objects go with them as well, written out
     * (megler.Flat.objects: a Parcelable as its class's name and what its writeToParcel writes, lists, maps, bundles,
     * strings, Serializables), between the data and a trailer of 24 bytes: a mark, this run's number, the table's number,
     * the objects' count, the length of what they were written as, a mark. Unmarshalled where the run is this one and its
     * table still kept, the objects are the same ones; anywhere else they are made again from what was written (by the
     * classes of the app that unmarshalls), and one that could not be written (a Binder, a descriptor) is null. VK keeps its
     * account's UserId so, in a file, and read null for it once started again. Bytes of the trailer of 16 (marshalled
     * before) still give the table they name, when it is kept.
     */
    private static final int MARSHALL_MARK = 0x8C0FFEE2, MARSHALL_FLAT = 0x8C0FFEE3,
            MARSHALL_POSITIONS = 0x8C0FFEE4, MARSHALL_END = 0x726C676D, MARSHALLED_KEPT = 2048;
    private static final int MARSHALL_RUN = new java.util.Random().nextInt();
    private static final class MarshalledObjects {
        final Object[] objects;
        final ArrayList<Integer> positions;
        MarshalledObjects(Parcel p) { objects = p.mObjects.toArray(); positions = new ArrayList<>(p.mObjectPositions); }
    }
    private static final java.util.LinkedHashMap<Integer, MarshalledObjects> MARSHALLED = new java.util.LinkedHashMap<Integer, MarshalledObjects>(64, 0.75f, true) {
        @Override protected boolean removeEldestEntry(Map.Entry<Integer, MarshalledObjects> e) { return size() > MARSHALLED_KEPT; }
    };
    private static int sMarshalls = (int) System.nanoTime();
    private static int word(byte[] b, int at) { return (b[at] & 255) | (b[at + 1] & 255) << 8 | (b[at + 2] & 255) << 16 | (b[at + 3] & 255) << 24; }
    private static void putWord(byte[] b, int at, int v) { b[at] = (byte) v; b[at + 1] = (byte) (v >> 8); b[at + 2] = (byte) (v >> 16); b[at + 3] = (byte) (v >> 24); }
    public byte[] marshall() {
        if (hasFileDescriptors()) throw new IllegalStateException("Cannot marshall file descriptors");
        if (mObjects.isEmpty() && mObjectPositions.isEmpty()) return java.util.Arrays.copyOf(mBuf, mSize);
        MarshalledObjects snapshot = new MarshalledObjects(this);
        int key;
        synchronized (MARSHALLED) {
            key = ++sMarshalls;
            MARSHALLED.put(key, snapshot);
        }
        byte[] flat = megler.Flat.objects(meglerObjects());
        long length = (long)mSize + flat.length + (long)snapshot.positions.size() * 4 + 8 + 24;
        if (length > Integer.MAX_VALUE) throw new IllegalStateException("Parcel too large to marshall");
        int at = (int)length - 24;
        int flatLength = at - mSize;
        byte[] out = java.util.Arrays.copyOf(mBuf, (int)length);
        System.arraycopy(flat, 0, out, mSize, flat.length);
        int pos = mSize + flat.length;
        for (int objectPos : snapshot.positions) { putWord(out, pos, objectPos); pos += 4; }
        putWord(out, pos, snapshot.positions.size());
        putWord(out, pos + 4, MARSHALL_POSITIONS);
        putWord(out, at, MARSHALL_FLAT);
        putWord(out, at + 4, MARSHALL_RUN);
        putWord(out, at + 8, key);
        putWord(out, at + 12, snapshot.objects.length);
        putWord(out, at + 16, flatLength);
        putWord(out, at + 20, MARSHALL_END);
        return out;
    }
    public void marshall(java.nio.ByteBuffer b) { b.put(marshall()); }
    public void unmarshall(byte[] d, int off, int len) { grow(len); System.arraycopy(d, off, mBuf, 0, len); mSize = len; mPos = 0; unmarshalled(); }
    public void unmarshall(java.nio.ByteBuffer b) { int len = b.remaining(); grow(len); b.get(mBuf, 0, len); mSize = len; mPos = 0; unmarshalled(); }
    // Cross-process SafeParcel payloads must not use the local object-table trailer.
    public byte[] meglerMarshallDataOnly() {
        if (!mObjectPositions.isEmpty()) throw new BadParcelableException("Parcel contains object references");
        return java.util.Arrays.copyOf(mBuf, mSize);
    }
    public void meglerUnmarshallDataOnly(byte[] bytes) {
        clearObjects();
        mObjectPositions.clear();
        grow(bytes.length);
        System.arraycopy(bytes, 0, mBuf, 0, bytes.length);
        mSize = bytes.length;
        mPos = 0;
    }
    public byte[] meglerBytes() { return java.util.Arrays.copyOf(mBuf, mSize); }
    public Object[] meglerObjects() {
        Object[] objects = mObjects.toArray();
        for (int i = 0; i < objects.length; i++) {
            if (objects[i] instanceof ParcelableWithFlags) objects[i] = ((ParcelableWithFlags) objects[i]).value;
            else if (objects[i] instanceof ParcelableArrayWithFlags) objects[i] = ((ParcelableArrayWithFlags) objects[i]).value;
            else if (objects[i] instanceof OwnedFileDescriptor) objects[i] = ((OwnedFileDescriptor) objects[i]).value;
        }
        return objects;
    }
    public int[] meglerObjectPositions() {
        int[] positions = new int[mObjectPositions.size()];
        int i = 0;
        for (int position : mObjectPositions) positions[i++] = position;
        return positions;
    }
    public void meglerRestore(byte[] bytes, Object[] objects) {
        clearObjects();
        mObjectPositions.clear();
        grow(bytes.length);
        System.arraycopy(bytes, 0, mBuf, 0, bytes.length);
        mSize = bytes.length;
        mPos = 0;
        if (objects != null) mObjects.addAll(java.util.Arrays.asList(objects));
        findObjectPositions();
    }
    public void meglerRestore(byte[] bytes, Object[] objects, int[] positions) {
        if (positions == null) throw new BadParcelableException("Missing object positions");
        int previous = -8, count = objects == null ? 0 : objects.length;
        for (int at : positions) {
            if (at < previous + 8 || at < 0 || at > bytes.length - 8 || word(bytes, at) != OBJECT)
                throw new BadParcelableException("Invalid object position");
            int index = word(bytes, at + 4);
            if (index < -1 || index >= count) throw new BadParcelableException("Invalid object index");
            previous = at;
        }
        clearObjects();
        mObjectPositions.clear();
        grow(bytes.length);
        System.arraycopy(bytes, 0, mBuf, 0, bytes.length);
        mSize = bytes.length;
        mPos = 0;
        if (objects != null) mObjects.addAll(java.util.Arrays.asList(objects));
        for (int at : positions) mObjectPositions.add(at);
    }
    private void findObjectPositions() {
        // Legacy Flat payloads carry raw bytes and the table, not object-position metadata.
        for (int at = 0; at + 8 <= mSize; at++)
            if (word(mBuf, at) == OBJECT) {
                int index = word(mBuf, at + 4);
                if (index >= -1 && index < mObjects.size()) mObjectPositions.add(at);
            }
    }
    /* The table of the bytes just unmarshalled: what their trailer names, the trailer taken off; none without one. */
    private void unmarshalled() {
        clearObjects();
        mObjectPositions.clear();
        if (mSize < 16 || word(mBuf, mSize - 4) != MARSHALL_END) return;
        if (mSize >= 24 && word(mBuf, mSize - 24) == MARSHALL_FLAT) {
            int run = word(mBuf, mSize - 20), key = word(mBuf, mSize - 16), n = word(mBuf, mSize - 12), length = word(mBuf, mSize - 8);
            int data = mSize - 24 - length;
            if (length >= 0 && data >= 0 && n >= 0) {
                MarshalledObjects cached = null;
                if (run == MARSHALL_RUN) synchronized (MARSHALLED) { cached = MARSHALLED.get(key); }
                Object[] objects = cached != null && cached.objects.length == n ? cached.objects :
                        megler.Flat.objects(mBuf, data, length, dalvik.system.VMStack.getClosestUserClassLoader());
                mSize = data;
                if (objects != null && objects.length == n) {
                    ArrayList<Integer> positions = null;
                    if (length >= 8 && word(mBuf, data + length - 4) == MARSHALL_POSITIONS) {
                        int count = word(mBuf, data + length - 8);
                        if (count < 0 || count > (length - 8) / 4) throw new BadParcelableException("Invalid object positions");
                        int start = data + length - 8 - count * 4;
                        int previous = -8;
                        positions = new ArrayList<>();
                        for (int i = 0; i < count; i++) {
                            int at = word(mBuf, start + i * 4);
                            if (at < previous + 8 || at < 0 || at > mSize - 8 || word(mBuf, at) != OBJECT)
                                throw new BadParcelableException("Invalid object position");
                            int index = word(mBuf, at + 4);
                            if (index < -1 || index >= n) throw new BadParcelableException("Invalid object index");
                            positions.add(at);
                            previous = at;
                        }
                    }
                    if (cached != null && cached.objects == objects) {
                        if (positions != null && !positions.equals(cached.positions))
                            throw new BadParcelableException("Inconsistent object positions");
                        if (positions == null) {
                            positions = cached.positions;
                            for (int at : positions) {
                                if (at < 0 || at > mSize - 8 || word(mBuf, at) != OBJECT ||
                                        word(mBuf, at + 4) < -1 || word(mBuf, at + 4) >= n)
                                    throw new BadParcelableException("Invalid cached object position");
                            }
                        }
                    }
                    mObjects.addAll(java.util.Arrays.asList(objects));
                    if (positions != null) mObjectPositions.addAll(positions);
                    else findObjectPositions();
                }
                return;
            }
        }
        if (word(mBuf, mSize - 16) != MARSHALL_MARK) return;
        int key = word(mBuf, mSize - 12), n = word(mBuf, mSize - 8);
        mSize -= 16;
        MarshalledObjects objects;
        synchronized (MARSHALLED) { objects = MARSHALLED.get(key); }
        if (objects != null && objects.objects.length == n) {
            mObjects.addAll(java.util.Arrays.asList(objects.objects));
            mObjectPositions.addAll(objects.positions);
        }
    }
    public void appendFrom(Parcel p, int off, int len) {
        if (off < 0 || len < 0 || off > p.mSize || len > p.mSize - off) throw new IllegalArgumentException("Invalid parcel range");
        if (len == 0) return;
        ArrayList<Integer> positions = new ArrayList<>();
        for (int pos : p.mObjectPositions) {
            if (pos < off + len && pos + 8 > off) {
                if (pos < off || pos + 8 > off + len) throw new IllegalArgumentException("Parcel range splits an object");
                positions.add(pos - off);
            }
        }
        byte[] bytes = java.util.Arrays.copyOfRange(p.mBuf, off, off + len);
        Object[] objects = p.mObjects.toArray();
        java.util.HashMap<Integer, Integer> copied = new java.util.HashMap<>();
        ArrayList<Object> copies = new ArrayList<>();
        try {
            for (int pos : positions) {
                int index = word(bytes, pos + 4);
                if (index >= 0 && index < objects.length) {
                    Integer target = copied.get(index);
                    if (target == null) {
                        target = mObjects.size() + copies.size();
                        copies.add(copyObject(objects[index]));
                        copied.put(index, target);
                    }
                    putWord(bytes, pos + 4, target);
                } else if (index >= 0) putWord(bytes, pos + 4, -1);
            }
        } catch (RuntimeException | Error failure) {
            for (Object copy : copies) closeObject(copy);
            throw failure;
        }
        int at = put(len);
        System.arraycopy(bytes, 0, mBuf, at, len);
        mObjects.addAll(copies);
        for (int pos : positions) mObjectPositions.add(at + pos);
    }
    private static boolean objectHasFileDescriptors(Object o) {
        if (o instanceof ParcelableWithFlags) o = ((ParcelableWithFlags) o).value;
        if (o instanceof java.io.FileDescriptor || o instanceof OwnedFileDescriptor) return true;
        if (o instanceof Parcelable && ((((Parcelable) o).describeContents() & Parcelable.CONTENTS_FILE_DESCRIPTOR) != 0)) return true;
        if (o instanceof WireParcelable) return ((WireParcelable) o).data.hasFileDescriptors();
        if (o instanceof WireParcelableArray)
            for (Object item : ((WireParcelableArray) o).values) if (objectHasFileDescriptors(item)) return true;
        if (o instanceof ParcelableArrayWithFlags) o = ((ParcelableArrayWithFlags) o).value;
        if (o instanceof Parcelable[])
            for (Parcelable item : (Parcelable[]) o) if (objectHasFileDescriptors(item)) return true;
        return false;
    }
    public boolean hasFileDescriptors() { for (Object o : mObjects) if (objectHasFileDescriptors(o)) return true; return false; }
    public boolean hasFileDescriptors(int off, int len) { return hasFileDescriptors(); }

    // ---- primitives
    public void writeInt(int v) { int a = put(4); mBuf[a] = (byte) v; mBuf[a + 1] = (byte) (v >> 8); mBuf[a + 2] = (byte) (v >> 16); mBuf[a + 3] = (byte) (v >> 24); }
    public int readInt() { int a = take(4); return a < 0 ? 0 : (mBuf[a] & 255) | (mBuf[a + 1] & 255) << 8 | (mBuf[a + 2] & 255) << 16 | (mBuf[a + 3] & 255) << 24; }
    public void writeLong(long v) { writeInt((int) v); writeInt((int) (v >>> 32)); }
    public long readLong() { long lo = readInt() & 0xffffffffL, hi = readInt(); return hi << 32 | lo; }
    public void writeFloat(float v) { writeInt(Float.floatToRawIntBits(v)); }
    public float readFloat() { return Float.intBitsToFloat(readInt()); }
    public void writeDouble(double v) { writeLong(Double.doubleToRawLongBits(v)); }
    public double readDouble() { return Double.longBitsToDouble(readLong()); }
    public void writeByte(byte v) { writeInt(v); }
    public byte readByte() { return (byte) readInt(); }
    public void writeBoolean(boolean v) { writeInt(v ? 1 : 0); }
    public boolean readBoolean() { return readInt() != 0; }

    // ---- strings
    public void writeString(String s) { writeString16(s); }
    public String readString() { return readString16(); }
    public void writeString16(String s) {
        if (s == null) { writeInt(-1); return; }
        int n = s.length(); writeInt(n);
        int a = put(pad((n + 1) * 2));
        for (int i = 0; i < n; i++) { char c = s.charAt(i); mBuf[a + 2 * i] = (byte) c; mBuf[a + 2 * i + 1] = (byte) (c >> 8); }
        for (int i = a + 2 * n; i < a + pad((n + 1) * 2); i++) mBuf[i] = 0;
    }
    public String readString16() {
        int n = readInt();
        if (n < 0 || n > (mSize - mPos) / 2) return null;
        int a = take(pad((n + 1) * 2)); if (a < 0) return null;
        char[] c = new char[n];
        for (int i = 0; i < n; i++) c[i] = (char) ((mBuf[a + 2 * i] & 255) | (mBuf[a + 2 * i + 1] & 255) << 8);
        return new String(c);
    }
    public void writeString8(String s) {
        if (s == null) { writeInt(-1); return; }
        byte[] b = s.getBytes(java.nio.charset.StandardCharsets.UTF_8);
        writeInt(b.length); int a = put(pad(b.length + 1)); System.arraycopy(b, 0, mBuf, a, b.length);
        for (int i = a + b.length; i < a + pad(b.length + 1); i++) mBuf[i] = 0;
    }
    public String readString8() {
        int n = readInt(); if (n < 0 || n > mSize - mPos) return null;
        int a = take(pad(n + 1)); if (a < 0) return null;
        return new String(mBuf, a, n, java.nio.charset.StandardCharsets.UTF_8);
    }
    public void writeStringNoHelper(String s) { writeString16(s); } public String readStringNoHelper() { return readString16(); }
    public void writeString8NoHelper(String s) { writeString8(s); } public String readString8NoHelper() { return readString8(); }
    public void writeString16NoHelper(String s) { writeString16(s); } public String readString16NoHelper() { return readString16(); }
    public void writeCharSequence(CharSequence v) { writeObj(v); }
    public CharSequence readCharSequence() { return (CharSequence) readObj(); }
    public void writeCharSequenceArray(CharSequence[] v) { if (v == null) { writeInt(-1); return; } writeInt(v.length); for (CharSequence c : v) writeCharSequence(c); }
    public CharSequence[] readCharSequenceArray() { int n = readInt(); if (n < 0) return null; CharSequence[] r = new CharSequence[n]; for (int i = 0; i < n; i++) r[i] = readCharSequence(); return r; }
    public void writeCharSequenceList(ArrayList<CharSequence> v) { if (v == null) { writeInt(-1); return; } writeInt(v.size()); for (CharSequence c : v) writeCharSequence(c); }
    public ArrayList<CharSequence> readCharSequenceList() { int n = readInt(); if (n < 0) return null; ArrayList<CharSequence> r = new ArrayList<>(n); for (int i = 0; i < n; i++) r.add(readCharSequence()); return r; }

    // ---- arrays
    public void writeByteArray(byte[] v) { writeByteArray(v, 0, v == null ? 0 : v.length); }
    public void writeByteArray(byte[] v, int off, int len) {
        if (v == null) { writeInt(-1); return; }
        if (off < 0 || len < 0 || off + len > v.length) throw new ArrayIndexOutOfBoundsException();
        writeInt(len); int a = put(pad(len)); System.arraycopy(v, off, mBuf, a, len);
        for (int i = a + len; i < a + pad(len); i++) mBuf[i] = 0;
    }
    public byte[] createByteArray() { int n = readInt(); if (n < 0 || n > mSize - mPos) return null; int a = take(pad(n)); if (a < 0) return null; return java.util.Arrays.copyOfRange(mBuf, a, a + n); }
    public void readByteArray(byte[] out) { byte[] b = createByteArray(); if (b == null || b.length != out.length) throw new RuntimeException("bad array lengths"); System.arraycopy(b, 0, out, 0, b.length); }
    public void writeBlob(byte[] b) { writeByteArray(b); } public void writeBlob(byte[] b, int off, int len) { writeByteArray(b, off, len); } public byte[] readBlob() { return createByteArray(); }
    public void writeIntArray(int[] v) { if (v == null) { writeInt(-1); return; } writeInt(v.length); for (int x : v) writeInt(x); }
    public int[] createIntArray() { int n = readInt(); if (n < 0 || n > dataAvail() / 4) return null; int[] r = new int[n]; for (int i = 0; i < n; i++) r[i] = readInt(); return r; }
    public void readIntArray(int[] o) { int[] v = createIntArray(); if (v != null) System.arraycopy(v, 0, o, 0, Math.min(v.length, o.length)); }
    public void writeLongArray(long[] v) { if (v == null) { writeInt(-1); return; } writeInt(v.length); for (long x : v) writeLong(x); }
    public long[] createLongArray() { int n = readInt(); if (n < 0 || n > dataAvail() / 8) return null; long[] r = new long[n]; for (int i = 0; i < n; i++) r[i] = readLong(); return r; }
    public void readLongArray(long[] o) { long[] v = createLongArray(); if (v != null) System.arraycopy(v, 0, o, 0, Math.min(v.length, o.length)); }
    public void writeFloatArray(float[] v) { if (v == null) { writeInt(-1); return; } writeInt(v.length); for (float x : v) writeFloat(x); }
    public float[] createFloatArray() { int n = readInt(); if (n < 0 || n > dataAvail() / 4) return null; float[] r = new float[n]; for (int i = 0; i < n; i++) r[i] = readFloat(); return r; }
    public void readFloatArray(float[] o) { float[] v = createFloatArray(); if (v != null) System.arraycopy(v, 0, o, 0, Math.min(v.length, o.length)); }
    public void writeDoubleArray(double[] v) { if (v == null) { writeInt(-1); return; } writeInt(v.length); for (double x : v) writeDouble(x); }
    public double[] createDoubleArray() { int n = readInt(); if (n < 0 || n > dataAvail() / 8) return null; double[] r = new double[n]; for (int i = 0; i < n; i++) r[i] = readDouble(); return r; }
    public void readDoubleArray(double[] o) { double[] v = createDoubleArray(); if (v != null) System.arraycopy(v, 0, o, 0, Math.min(v.length, o.length)); }
    public void writeBooleanArray(boolean[] v) { if (v == null) { writeInt(-1); return; } writeInt(v.length); for (boolean x : v) writeInt(x ? 1 : 0); }
    public boolean[] createBooleanArray() { int n = readInt(); if (n < 0 || n > dataAvail() / 4) return null; boolean[] r = new boolean[n]; for (int i = 0; i < n; i++) r[i] = readInt() != 0; return r; }
    public void readBooleanArray(boolean[] o) { boolean[] v = createBooleanArray(); if (v != null) System.arraycopy(v, 0, o, 0, Math.min(v.length, o.length)); }
    public void writeCharArray(char[] v) { if (v == null) { writeInt(-1); return; } writeInt(v.length); for (char x : v) writeInt(x); }
    public char[] createCharArray() { int n = readInt(); if (n < 0 || n > dataAvail() / 4) return null; char[] r = new char[n]; for (int i = 0; i < n; i++) r[i] = (char) readInt(); return r; }
    public void readCharArray(char[] o) { char[] v = createCharArray(); if (v != null) System.arraycopy(v, 0, o, 0, Math.min(v.length, o.length)); }
    public void writeShortArray(short[] v) { if (v == null) { writeInt(-1); return; } writeInt(v.length); for (short x : v) writeInt(x); }
    public short[] createShortArray() { int n = readInt(); if (n < 0 || n > dataAvail() / 4) return null; short[] r = new short[n]; for (int i = 0; i < n; i++) r[i] = (short) readInt(); return r; }
    public void readShortArray(short[] o) { short[] v = createShortArray(); if (v != null) System.arraycopy(v, 0, o, 0, Math.min(v.length, o.length)); }
    public void writeStringArray(String[] v) { if (v == null) { writeInt(-1); return; } writeInt(v.length); for (String s : v) writeString(s); }
    public String[] createStringArray() { int n = readInt(); if (n < 0 || n > dataAvail() / 4) return null; String[] r = new String[n]; for (int i = 0; i < n; i++) r[i] = readString(); return r; }
    public String[] readStringArray() { return createStringArray(); }
    public void readStringArray(String[] o) { String[] v = createStringArray(); if (v != null) System.arraycopy(v, 0, o, 0, Math.min(v.length, o.length)); }
    public void writeString8Array(String[] v) { if (v == null) { writeInt(-1); return; } writeInt(v.length); for (String s : v) writeString8(s); }
    public String[] createString8Array() { int n = readInt(); if (n < 0) return null; String[] r = new String[n]; for (int i = 0; i < n; i++) r[i] = readString8(); return r; }
    public void readString8Array(String[] o) { String[] v = createString8Array(); if (v != null) System.arraycopy(v, 0, o, 0, Math.min(v.length, o.length)); }
    public void writeString16Array(String[] v) { writeStringArray(v); } public String[] createString16Array() { return createStringArray(); } public void readString16Array(String[] o) { readStringArray(o); }
    public void writeStringList(List<String> v) { if (v == null) { writeInt(-1); return; } writeInt(v.size()); for (String s : v) writeString(s); }
    public ArrayList<String> createStringArrayList() { int n = readInt(); if (n < 0) return null; ArrayList<String> r = new ArrayList<>(n); for (int i = 0; i < n; i++) r.add(readString()); return r; }
    public void readStringList(List<String> o) { ArrayList<String> v = createStringArrayList(); o.clear(); if (v != null) o.addAll(v); }
    public void writeSize(android.util.Size s) { writeInt(s.getWidth()); writeInt(s.getHeight()); }
    public android.util.Size readSize() { int w = readInt(); return new android.util.Size(w, readInt()); }
    public void writeSizeF(android.util.SizeF s) { writeFloat(s.getWidth()); writeFloat(s.getHeight()); }
    public android.util.SizeF readSizeF() { float w = readFloat(); return new android.util.SizeF(w, readFloat()); }
    public void writeSparseIntArray(android.util.SparseIntArray v) { if (v == null) { writeInt(-1); return; } writeInt(v.size()); for (int i = 0; i < v.size(); i++) { writeInt(v.keyAt(i)); writeInt(v.valueAt(i)); } }
    public android.util.SparseIntArray readSparseIntArray() { int n = readInt(); if (n < 0) return null; android.util.SparseIntArray r = new android.util.SparseIntArray(n); for (int i = 0; i < n; i++) { int k = readInt(); r.put(k, readInt()); } return r; }

    // ---- objects: an index into this parcel's table (-1 for null)
    /** The word before an index into the table: no count, size or flag Android writes there is this (negative, not -1). */
    private static final int OBJECT = 0x8C0FFEE1;
    private void writeObj(Object o) { int pos = mPos; writeInt(OBJECT); if (o == null) writeInt(-1); else { mObjects.add(o); writeInt(mObjects.size() - 1); } mObjectPositions.add(pos); }
    private Object readObj() {
        boolean valid = mObjectPositions.contains(mPos);
        if (readInt() != OBJECT) return null;
        int i = readInt();
        Object value = valid && i >= 0 && i < mObjects.size() ? mObjects.get(i) : null;
        if (value instanceof ParcelableWithFlags) return ((ParcelableWithFlags) value).value;
        if (value instanceof ParcelableArrayWithFlags) return ((ParcelableArrayWithFlags) value).value;
        return value;
    }

    private static final class ParcelableWithFlags {
        final Parcelable value;
        final int flags;
        ParcelableWithFlags(Parcelable value, int flags) { this.value = value; this.flags = flags; }
    }

    private static final class OwnedFileDescriptor {
        final ParcelFileDescriptor value;
        OwnedFileDescriptor(ParcelFileDescriptor value) { this.value = value; }
    }

    private static Object copyObject(Object value) {
        if (value instanceof OwnedFileDescriptor) {
            try { return new OwnedFileDescriptor(((OwnedFileDescriptor) value).value.dup()); }
            catch (java.io.IOException e) { throw new IllegalStateException("Could not duplicate Parcel descriptor", e); }
        }
        if (value instanceof WireParcelable) {
            WireParcelable item = (WireParcelable) value;
            Parcel copy = obtain();
            try { copy.appendFrom(item.data, 0, item.data.dataSize()); }
            catch (RuntimeException e) { copy.recycle(); throw e; }
            return new WireParcelable(item.name, copy);
        }
        if (value instanceof WireParcelableArray) {
            Object[] items = ((WireParcelableArray) value).values, copies = new Object[items.length];
            try {
                for (int i = 0; i < items.length; i++) copies[i] = copyObject(items[i]);
            } catch (RuntimeException e) {
                for (Object copy : copies) closeObject(copy);
                throw e;
            }
            return new WireParcelableArray(copies);
        }
        return value;
    }

    private static void closeObject(Object value) {
        if (value instanceof OwnedFileDescriptor) {
            try { ((OwnedFileDescriptor) value).value.close(); }
            catch (java.io.IOException e) { System.err.println("Parcel descriptor close failed"); }
        } else if (value instanceof WireParcelable) ((WireParcelable) value).data.recycle();
        else if (value instanceof WireParcelableArray)
            for (Object item : ((WireParcelableArray) value).values) closeObject(item);
    }

    private void clearObjects() {
        for (Object value : mObjects) closeObject(value);
        mObjects.clear();
    }
    private static final class ParcelableArrayWithFlags {
        final Parcelable[] value;
        final int flags;
        ParcelableArrayWithFlags(Parcelable[] value, int flags) { this.value = value; this.flags = flags; }
    }
    private void writeParcelableObject(Parcelable value, int flags) {
        writeObj(value == null || flags == 0 ? value : new ParcelableWithFlags(value, flags));
    }

    public interface MeglerBinderExporter {
        long exportBinder(IBinder binder);
        default int exportFileDescriptor(ParcelFileDescriptor fd) {
            throw new IllegalArgumentException("Binder file descriptor transport is unavailable");
        }
        default void exportReturningFileDescriptor(ParcelFileDescriptor fd) {
            throw new IllegalArgumentException("Binder descriptor return is unavailable");
        }
    }
    public void meglerEnableDeferredFdReturns() { mDeferFdReturns = true; }
    public void meglerOwnReplyFd(ParcelFileDescriptor fd) {
        if (mDeferFdReturns) mOwnedReplyFds.put(fd, Boolean.TRUE);
    }
    public boolean meglerDeferFdReturn(ParcelFileDescriptor fd) {
        if (!mDeferFdReturns) return false;
        mReturnedFds.put(fd, Boolean.TRUE);
        return true;
    }
    public interface MeglerBinderImporter {
        IBinder importBinder(long handle);
        default void validateFileDescriptor(int index) {
            throw new IllegalArgumentException("Binder file descriptor transport is unavailable");
        }
        default void finishValidation() {}
        default ParcelFileDescriptor importFileDescriptor(int index) {
            throw new IllegalArgumentException("Binder file descriptor transport is unavailable");
        }
    }
    private static final int BINDER_WIRE_MAGIC = 0x4d424e32;
    private static final int BINDER_WIRE_MAX_BYTES = 1024 * 1024;
    private static final int BINDER_WIRE_MAX_OBJECTS = 4096;
    private static final int BINDER_WIRE_MAX_DEPTH = 16;

    private static final class WireOutput extends java.io.ByteArrayOutputStream {
        private void check(int n) {
            if (n < 0 || count > BINDER_WIRE_MAX_BYTES - n)
                throw new IllegalArgumentException("Binder parcel exceeds wire size limit");
        }
        @Override public synchronized void write(int b) { check(1); super.write(b); }
        @Override public synchronized void write(byte[] b, int off, int len) { check(len); super.write(b, off, len); }
    }

    private static void writeWireString(java.io.DataOutputStream out, String s) throws java.io.IOException {
        if (s == null || s.length() > BINDER_WIRE_MAX_BYTES)
            throw new IllegalArgumentException("Invalid Binder string");
        java.nio.ByteBuffer encoded = java.nio.charset.StandardCharsets.UTF_8.newEncoder()
            .encode(java.nio.CharBuffer.wrap(s));
        byte[] bytes = new byte[encoded.remaining()];
        encoded.get(bytes);
        out.writeInt(bytes.length);
        out.write(bytes);
    }

    private static void writeWireValue(java.io.DataOutputStream out, Object value,
            MeglerBinderExporter exporter, int depth, int[] count) throws java.io.IOException {
        if (depth > BINDER_WIRE_MAX_DEPTH || ++count[0] > BINDER_WIRE_MAX_OBJECTS)
            throw new IllegalArgumentException("Binder parcel object limit exceeded");
        if (value instanceof ParcelableWithFlags) {
            ParcelableWithFlags flagged = (ParcelableWithFlags) value;
            if (!(flagged.value instanceof ParcelFileDescriptor) ||
                    flagged.flags != Parcelable.PARCELABLE_WRITE_RETURN_VALUE)
                throw new IllegalArgumentException("Unsupported Binder Parcelable write flags: " + flagged.flags);
            exporter.exportReturningFileDescriptor((ParcelFileDescriptor) flagged.value);
            value = flagged.value;
        }
        if (value instanceof ParcelableArrayWithFlags)
            throw new IllegalArgumentException("Unsupported Binder Parcelable array write flags: " + ((ParcelableArrayWithFlags) value).flags);
        if (value == null) out.writeByte(0);
        else if (value instanceof OwnedFileDescriptor) {
            int index = exporter.exportFileDescriptor(((OwnedFileDescriptor) value).value);
            if (index < 0) throw new IllegalArgumentException("Invalid exported file descriptor");
            out.writeByte(18);
            out.writeInt(index);
        }
        else if (value instanceof IBinder) {
            out.writeByte(1);
            long handle = exporter.exportBinder((IBinder) value);
            if (handle <= 0) throw new IllegalArgumentException("Invalid exported Binder handle");
            out.writeLong(handle);
        } else if (value instanceof String) {
            out.writeByte(2); writeWireString(out, (String) value);
        } else if (value instanceof Integer) {
            out.writeByte(3); out.writeInt((Integer) value);
        } else if (value instanceof Long) {
            out.writeByte(4); out.writeLong((Long) value);
        } else if (value instanceof Boolean) {
            out.writeByte(5); out.writeBoolean((Boolean) value);
        } else if (value instanceof Byte) {
            out.writeByte(11); out.writeByte((Byte) value);
        } else if (value instanceof Short) {
            out.writeByte(12); out.writeShort((Short) value);
        } else if (value instanceof Character) {
            out.writeByte(13); out.writeChar((Character) value);
        } else if (value instanceof Float) {
            out.writeByte(14); out.writeInt(Float.floatToRawIntBits((Float) value));
        } else if (value instanceof Double) {
            out.writeByte(15); out.writeLong(Double.doubleToRawLongBits((Double) value));
        } else if (isWireArray(value)) {
            writeWireArray(out, value, count);
        } else if (value instanceof ArrayList) {
            writeWireList(out, (ArrayList<?>) value, count);
        } else if (value instanceof byte[]) {
            byte[] bytes = (byte[]) value;
            out.writeByte(6); out.writeInt(bytes.length); out.write(bytes);
        } else if (value instanceof Bundle) {
            Bundle bundle = (Bundle) value;
            out.writeByte(7);
            out.writeInt(bundle.size());
            for (String key : bundle.keySet()) {
                writeWireString(out, key);
                Object item = bundle.get(key);
                if (item != null && !(item instanceof String) && !(item instanceof Integer) &&
                        !(item instanceof Long) && !(item instanceof Boolean) &&
                        !(item instanceof Byte) && !(item instanceof Short) && !(item instanceof Character) &&
                        !(item instanceof Float) && !(item instanceof Double) && !isWireArray(item) &&
                        !(item instanceof ArrayList) &&
                        !(item instanceof byte[]) && !(item instanceof IBinder) && !(item instanceof Bundle) &&
                        !(item instanceof android.content.Intent) &&
                        item.getClass() != android.accounts.Account.class &&
                        item.getClass() != android.accounts.AccountAuthenticatorResponse.class &&
                        !isAccountArray(item))
                    throw new IllegalArgumentException("Unsupported Binder Bundle value");
                writeWireValue(out, item, exporter, depth + 1, count);
            }
        } else if (value instanceof android.content.Intent) {
            android.content.Intent intent = (android.content.Intent) value;
            if (intent.getSelector() != null || intent.getClipData() != null || intent.getSourceBounds() != null)
                throw new IllegalArgumentException("Unsupported Binder Intent fields");
            out.writeByte(10);
            android.content.ComponentName component = intent.getComponent();
            writeWireValue(out, intent.getAction(), exporter, depth + 1, count);
            writeWireValue(out, intent.getDataString(), exporter, depth + 1, count);
            writeWireValue(out, intent.getType(), exporter, depth + 1, count);
            writeWireValue(out, intent.getPackage(), exporter, depth + 1, count);
            writeWireValue(out, component == null ? null : component.getPackageName(), exporter, depth + 1, count);
            writeWireValue(out, component == null ? null : component.getClassName(), exporter, depth + 1, count);
            writeWireValue(out, intent.getIdentifier(), exporter, depth + 1, count);
            out.writeInt(intent.getFlags());
            java.util.Set<String> categories = intent.getCategories();
            int size = categories == null ? 0 : categories.size();
            if (size > BINDER_WIRE_MAX_OBJECTS - count[0])
                throw new IllegalArgumentException("Binder Intent category limit exceeded");
            out.writeInt(size);
            for (String category : categories == null ? java.util.Collections.<String>emptySet() : categories) {
                if (category == null) throw new IllegalArgumentException("Invalid Binder Intent category");
                ++count[0];
                writeWireString(out, category);
            }
            writeWireValue(out, intent.getExtras(), exporter, depth + 1, count);
        } else if (value instanceof Parcelable[]) {
            Parcelable[] values = (Parcelable[]) value;
            if (values.length > BINDER_WIRE_MAX_OBJECTS - count[0])
                throw new IllegalArgumentException("Binder Parcelable array limit exceeded");
            out.writeByte(9);
            out.writeInt(values.length);
            for (Parcelable item : values) writeWireValue(out, item, exporter, depth + 1, count);
        } else if (value instanceof Parcelable) {
            if ((((Parcelable) value).describeContents() & Parcelable.CONTENTS_FILE_DESCRIPTOR) != 0 &&
                    !(value instanceof ParcelFileDescriptor))
                throw new IllegalArgumentException("Parcelable file descriptors are unsupported");
            out.writeByte(8);
            writeWireString(out, value.getClass().getName());
            Parcel nested = obtain();
            try {
                ((Parcelable) value).writeToParcel(nested, 0);
                byte[] bytes = writeWireParcel(nested, exporter, depth + 1, count);
                out.writeInt(bytes.length);
                out.write(bytes);
            } finally { nested.recycle(); }
        } else throw new IllegalArgumentException("Binder transport cannot encode this Parcel object");
    }

    private static boolean isAccountArray(Object value) {
        if (!(value instanceof Parcelable[])) return false;
        for (Parcelable item : (Parcelable[]) value)
            if (item != null && item.getClass() != android.accounts.Account.class) return false;
        return true;
    }

    private static boolean isWireArray(Object value) {
        return value instanceof boolean[] || value instanceof short[] || value instanceof char[] ||
            value instanceof int[] || value instanceof long[] || value instanceof float[] ||
            value instanceof double[] || value instanceof String[];
    }

    private static void writeWireList(java.io.DataOutputStream out, ArrayList<?> list, int[] count)
            throws java.io.IOException {
        int length = list.size(), kind = -1;
        if (length > BINDER_WIRE_MAX_OBJECTS - count[0])
            throw new IllegalArgumentException("Binder list limit exceeded");
        for (Object item : list) {
            int itemKind = item == null ? -1 : item instanceof String ? 0 : item instanceof Integer ? 1 : 2;
            if (itemKind == 2 || kind != -1 && itemKind != -1 && kind != itemKind)
                throw new IllegalArgumentException("Unsupported Binder list element");
            if (itemKind != -1) kind = itemKind;
        }
        count[0] += length;
        out.writeByte(17); out.writeByte(kind < 0 ? 0 : kind); out.writeInt(length);
        for (Object item : list) {
            out.writeBoolean(item != null);
            if (item != null) {
                if (kind == 1) out.writeInt((Integer) item);
                else writeWireString(out, (String) item);
            }
        }
    }

    private static ArrayList<?> readWireList(java.io.DataInputStream in, int[] count, boolean validateOnly)
            throws java.io.IOException {
        int kind = in.readUnsignedByte(), length = in.readInt();
        if (kind > 1 || length < 0 || length > BINDER_WIRE_MAX_OBJECTS - count[0] || length > in.available())
            throw new IllegalArgumentException("Invalid Binder list");
        count[0] += length;
        ArrayList<Object> list = validateOnly ? null : new ArrayList<>(length);
        for (int i = 0; i < length; i++) {
            int present = in.readUnsignedByte();
            if (present > 1) throw new IllegalArgumentException("Invalid Binder list element");
            Object item = null;
            if (present != 0) {
                if (kind == 1) item = Integer.valueOf(in.readInt());
                else item = readWireString(in);
            }
            if (!validateOnly) list.add(item);
        }
        return list;
    }

    private static void writeWireArray(java.io.DataOutputStream out, Object value, int[] count)
            throws java.io.IOException {
        int length = java.lang.reflect.Array.getLength(value);
        if (length > BINDER_WIRE_MAX_OBJECTS - count[0])
            throw new IllegalArgumentException("Binder array limit exceeded");
        count[0] += length;
        int kind = value instanceof boolean[] ? 0 : value instanceof short[] ? 1 :
            value instanceof char[] ? 2 : value instanceof int[] ? 3 : value instanceof long[] ? 4 :
            value instanceof float[] ? 5 : value instanceof double[] ? 6 : 7;
        out.writeByte(16); out.writeByte(kind); out.writeInt(length);
        for (int i = 0; i < length; i++) {
            switch (kind) {
            case 0: out.writeBoolean(((boolean[]) value)[i]); break;
            case 1: out.writeShort(((short[]) value)[i]); break;
            case 2: out.writeChar(((char[]) value)[i]); break;
            case 3: out.writeInt(((int[]) value)[i]); break;
            case 4: out.writeLong(((long[]) value)[i]); break;
            case 5: out.writeInt(Float.floatToRawIntBits(((float[]) value)[i])); break;
            case 6: out.writeLong(Double.doubleToRawLongBits(((double[]) value)[i])); break;
            case 7:
                String s = ((String[]) value)[i];
                out.writeBoolean(s != null);
                if (s != null) writeWireString(out, s);
                break;
            }
        }
    }

    private static Object readWireArray(java.io.DataInputStream in, int[] count, boolean validateOnly)
            throws java.io.IOException {
        int kind = in.readUnsignedByte(), length = in.readInt();
        if (kind > 7 || length < 0 || length > BINDER_WIRE_MAX_OBJECTS - count[0] ||
                length > in.available())
            throw new IllegalArgumentException("Invalid Binder array");
        count[0] += length;
        Object array = null;
        if (!validateOnly) {
            switch (kind) {
            case 0: array = new boolean[length]; break;
            case 1: array = new short[length]; break;
            case 2: array = new char[length]; break;
            case 3: array = new int[length]; break;
            case 4: array = new long[length]; break;
            case 5: array = new float[length]; break;
            case 6: array = new double[length]; break;
            case 7: array = new String[length]; break;
            }
        }
        for (int i = 0; i < length; i++) {
            switch (kind) {
            case 0:
                int b = in.readUnsignedByte();
                if (b > 1) throw new IllegalArgumentException("Invalid Binder boolean array");
                if (!validateOnly) ((boolean[]) array)[i] = b != 0;
                break;
            case 1: short s = in.readShort(); if (!validateOnly) ((short[]) array)[i] = s; break;
            case 2: char c = in.readChar(); if (!validateOnly) ((char[]) array)[i] = c; break;
            case 3: int n = in.readInt(); if (!validateOnly) ((int[]) array)[i] = n; break;
            case 4: long l = in.readLong(); if (!validateOnly) ((long[]) array)[i] = l; break;
            case 5: float f = in.readFloat(); if (!validateOnly) ((float[]) array)[i] = f; break;
            case 6: double d = in.readDouble(); if (!validateOnly) ((double[]) array)[i] = d; break;
            case 7:
                int present = in.readUnsignedByte();
                if (present > 1) throw new IllegalArgumentException("Invalid Binder string array");
                String text = present == 0 ? null : readWireString(in);
                if (!validateOnly) ((String[]) array)[i] = text;
                break;
            }
        }
        return array;
    }

    private static String readWireString(java.io.DataInputStream in) throws java.io.IOException {
        int length = in.readInt();
        if (length < 0 || length > in.available() || length > BINDER_WIRE_MAX_BYTES)
            throw new IllegalArgumentException("Invalid Binder string length");
        byte[] bytes = new byte[length];
        in.readFully(bytes);
        return java.nio.charset.StandardCharsets.UTF_8.newDecoder().decode(java.nio.ByteBuffer.wrap(bytes)).toString();
    }

    private static Object readWireValue(java.io.DataInputStream in, MeglerBinderImporter importer,
            boolean validateOnly, int depth, int[] count, boolean inBundle) throws java.io.IOException {
        if (depth > BINDER_WIRE_MAX_DEPTH || ++count[0] > BINDER_WIRE_MAX_OBJECTS)
            throw new IllegalArgumentException("Binder parcel object limit exceeded");
        switch (in.readUnsignedByte()) {
        case 0: return null;
        case 1:
            long handle = in.readLong();
            if (handle <= 0) throw new IllegalArgumentException("Invalid Binder handle");
            if (validateOnly) return null;
            IBinder binder = importer.importBinder(handle);
            if (binder == null) throw new IllegalArgumentException("Unknown Binder handle");
            return binder;
        case 2: return readWireString(in);
        case 3: return in.readInt();
        case 4: return in.readLong();
        case 5:
            int bool = in.readUnsignedByte();
            if (bool > 1) throw new IllegalArgumentException("Invalid Binder boolean");
            return bool != 0;
        case 6:
            int size = in.readInt();
            if (size < 0 || size > in.available() || size > BINDER_WIRE_MAX_BYTES)
                throw new IllegalArgumentException("Invalid Binder byte array");
            byte[] data = new byte[size]; in.readFully(data); return data;
        case 11: return in.readByte();
        case 12: return in.readShort();
        case 13: return in.readChar();
        case 14: return in.readFloat();
        case 15: return in.readDouble();
        case 16: return readWireArray(in, count, validateOnly);
        case 17: return readWireList(in, count, validateOnly);
        case 18:
            if (inBundle) throw new IllegalArgumentException("File descriptor in Binder Bundle is unsupported");
            int index = in.readInt();
            if (index < 0) throw new IllegalArgumentException("Invalid Binder file descriptor");
            if (validateOnly) { importer.validateFileDescriptor(index); return null; }
            ParcelFileDescriptor descriptor = importer.importFileDescriptor(index);
            if (descriptor == null) throw new IllegalArgumentException("Missing Binder file descriptor");
            return new OwnedFileDescriptor(descriptor);
        case 7:
            int length = in.readInt();
            if (length < 0 || length > BINDER_WIRE_MAX_OBJECTS - count[0])
                throw new IllegalArgumentException("Invalid Binder Bundle size");
            Bundle bundle = validateOnly ? null : new Bundle();
            java.util.HashSet<String> keys = new java.util.HashSet<>();
            for (int i = 0; i < length; i++) {
                String key = readWireString(in);
                if (!keys.add(key)) throw new IllegalArgumentException("Duplicate Binder Bundle key");
                Object item = readWireValue(in, importer, validateOnly, depth + 1, count, true);
                if (!validateOnly) putWireBundleValue(bundle, key, item);
            }
            return bundle;
        case 8:
            String name = readWireString(in);
            if (inBundle && !name.equals("android.accounts.Account") &&
                    !name.equals("android.accounts.AccountAuthenticatorResponse"))
                throw new IllegalArgumentException("Parcelable inside Binder Bundle is unsupported");
            int nestedSize = in.readInt();
            if (name.isEmpty() || nestedSize < 12 || nestedSize > in.available())
                throw new IllegalArgumentException("Invalid Binder Parcelable");
            byte[] nestedBytes = new byte[nestedSize];
            in.readFully(nestedBytes);
            Parcel nested = readWireParcel(nestedBytes, importer, validateOnly, depth + 1, count);
            return validateOnly ? null : new WireParcelable(name, nested);
        case 9:
            int arraySize = in.readInt();
            if (arraySize < 0 || arraySize > BINDER_WIRE_MAX_OBJECTS - count[0] || arraySize > in.available())
                throw new IllegalArgumentException("Invalid Binder Parcelable array");
            Object[] array = validateOnly ? null : new Object[arraySize];
            try {
                for (int i = 0; i < arraySize; i++) {
                    in.mark(1);
                    int tag = in.readUnsignedByte();
                    in.reset();
                    if (tag != 0 && tag != 8) throw new IllegalArgumentException("Invalid Binder Parcelable array element");
                    // Bundles may only carry Account[] (microG get_accounts), so elements keep the Bundle rules.
                    Object item = readWireValue(in, importer, validateOnly, depth + 1, count, inBundle);
                    if (!validateOnly) array[i] = item;
                }
            } catch (java.io.IOException | RuntimeException | Error failure) {
                if (array != null) for (Object item : array) closeObject(item);
                throw failure;
            }
            return validateOnly ? null : new WireParcelableArray(array);
        case 10:
            String action = readWireNullableString(in, importer, validateOnly, depth, count);
            String dataString = readWireNullableString(in, importer, validateOnly, depth, count);
            String type = readWireNullableString(in, importer, validateOnly, depth, count);
            String pkg = readWireNullableString(in, importer, validateOnly, depth, count);
            String componentPackage = readWireNullableString(in, importer, validateOnly, depth, count);
            String componentClass = readWireNullableString(in, importer, validateOnly, depth, count);
            String identifier = readWireNullableString(in, importer, validateOnly, depth, count);
            if ((componentPackage == null) != (componentClass == null))
                throw new IllegalArgumentException("Invalid Binder Intent component");
            int flags = in.readInt();
            int categories = in.readInt();
            if (categories < 0 || categories > BINDER_WIRE_MAX_OBJECTS - count[0])
                throw new IllegalArgumentException("Invalid Binder Intent categories");
            java.util.HashSet<String> seen = new java.util.HashSet<>();
            for (int i = 0; i < categories; i++) {
                ++count[0];
                if (!seen.add(readWireString(in))) throw new IllegalArgumentException("Duplicate Binder Intent category");
            }
            in.mark(1);
            int extrasTag = in.readUnsignedByte();
            in.reset();
            if (extrasTag != 0 && extrasTag != 7) throw new IllegalArgumentException("Invalid Binder Intent extras");
            Object extras = readWireValue(in, importer, validateOnly, depth + 1, count, false);
            if (validateOnly) return null;
            android.content.Intent intent = new android.content.Intent(action);
            intent.setDataAndType(dataString == null ? null : android.net.Uri.parse(dataString), type);
            intent.setPackage(pkg);
            if (componentPackage != null)
                intent.setComponent(new android.content.ComponentName(componentPackage, componentClass));
            intent.setIdentifier(identifier);
            intent.setFlags(flags);
            for (String category : seen) intent.addCategory(category);
            if (extras != null) intent.replaceExtras((Bundle) extras);
            return intent;
        default: throw new IllegalArgumentException("Unsupported Binder object type");
        }
    }

    private static String readWireNullableString(java.io.DataInputStream in, MeglerBinderImporter importer,
            boolean validateOnly, int depth, int[] count) throws java.io.IOException {
        in.mark(1);
        int tag = in.readUnsignedByte();
        in.reset();
        if (tag != 0 && tag != 2) throw new IllegalArgumentException("Invalid Binder Intent string");
        return (String) readWireValue(in, importer, validateOnly, depth + 1, count, false);
    }

    private static void putWireBundleValue(Bundle bundle, String key, Object value) {
        if (value == null || value instanceof String) bundle.putString(key, (String) value);
        else if (value instanceof Integer) bundle.putInt(key, (Integer) value);
        else if (value instanceof Long) bundle.putLong(key, (Long) value);
        else if (value instanceof Boolean) bundle.putBoolean(key, (Boolean) value);
        else if (value instanceof Byte) bundle.putByte(key, (Byte) value);
        else if (value instanceof Short) bundle.putShort(key, (Short) value);
        else if (value instanceof Character) bundle.putChar(key, (Character) value);
        else if (value instanceof Float) bundle.putFloat(key, (Float) value);
        else if (value instanceof Double) bundle.putDouble(key, (Double) value);
        else if (value instanceof boolean[]) bundle.putBooleanArray(key, (boolean[]) value);
        else if (value instanceof short[]) bundle.putShortArray(key, (short[]) value);
        else if (value instanceof char[]) bundle.putCharArray(key, (char[]) value);
        else if (value instanceof int[]) bundle.putIntArray(key, (int[]) value);
        else if (value instanceof long[]) bundle.putLongArray(key, (long[]) value);
        else if (value instanceof float[]) bundle.putFloatArray(key, (float[]) value);
        else if (value instanceof double[]) bundle.putDoubleArray(key, (double[]) value);
        else if (value instanceof String[]) bundle.putStringArray(key, (String[]) value);
        else if (value instanceof ArrayList) bundle.putStringArrayList(key, (ArrayList<String>) value);
        else if (value instanceof byte[]) bundle.putByteArray(key, (byte[]) value);
        else if (value instanceof IBinder) bundle.putBinder(key, (IBinder) value);
        else if (value instanceof Bundle) bundle.putBundle(key, (Bundle) value);
        else if (value instanceof android.content.Intent) bundle.putParcelable(key, (android.content.Intent) value);
        else if (value instanceof WireParcelable) {
            WireParcelable item = (WireParcelable) value;
            if (item.name.equals("android.accounts.Account"))
                bundle.putParcelable(key, (android.accounts.Account) adapt(item, android.accounts.Account.CREATOR));
            else if (item.name.equals("android.accounts.AccountAuthenticatorResponse"))
                bundle.putParcelable(key, (android.accounts.AccountAuthenticatorResponse)
                    adapt(item, android.accounts.AccountAuthenticatorResponse.CREATOR));
            else throw new IllegalArgumentException("Unsupported Binder Bundle Parcelable");
        }
        else if (value instanceof WireParcelableArray) {
            Object[] items = ((WireParcelableArray) value).values;
            android.accounts.Account[] accounts = new android.accounts.Account[items.length];
            for (int i = 0; i < items.length; i++)
                accounts[i] = (android.accounts.Account) adapt(items[i], android.accounts.Account.CREATOR);
            bundle.putParcelableArray(key, accounts);
        }
        else throw new IllegalArgumentException("Unsupported Binder Bundle value");
    }

    private static final class WireParcelable {
        final String name;
        final Parcel data;
        WireParcelable(String name, Parcel data) { this.name = name; this.data = data; }
    }

    private static final class WireParcelableArray {
        final Object[] values;
        WireParcelableArray(Object[] values) { this.values = values; }
    }

    private static Object[] arrayValue(Object value) {
        return value instanceof WireParcelableArray ? ((WireParcelableArray) value).values : (Object[]) value;
    }

    private static Parcelable[] readWireParcelableArray(Object value, ClassLoader loader) {
        Object[] values = ((WireParcelableArray) value).values;
        Parcelable[] result = new Parcelable[values.length];
        for (int i = 0; i < values.length; i++)
            result[i] = (Parcelable) adapt(values[i], loader);
        return result;
    }

    /** A bounded wire format for primitives, Binder references and supported Parcel objects. */
    public byte[] meglerMarshallBinders(MeglerBinderExporter exporter) {
        if (exporter == null) throw new IllegalArgumentException("Binder exporter is required");
        try {
            final ArrayList<IBinder> binders = new ArrayList<>();
            final java.util.IdentityHashMap<IBinder, Long> ids = new java.util.IdentityHashMap<>();
            byte[] wire = writeWireParcel(this, new MeglerBinderExporter() {
                @Override public long exportBinder(IBinder binder) {
                    Long id = ids.get(binder);
                    if (id == null) {
                        id = (long) binders.size() + 1;
                        binders.add(binder);
                        ids.put(binder, id);
                    }
                    return id;
                }
                @Override public int exportFileDescriptor(ParcelFileDescriptor fd) {
                    return exporter.exportFileDescriptor(fd);
                }
                @Override public void exportReturningFileDescriptor(ParcelFileDescriptor fd) {
                    exporter.exportReturningFileDescriptor(fd);
                }
            }, 0, new int[] {0});
            for (ParcelFileDescriptor fd : mReturnedFds.keySet()) exporter.exportReturningFileDescriptor(fd);
            long[] handles = new long[binders.size()];
            for (int i = 0; i < binders.size(); i++) {
                handles[i] = exporter.exportBinder(binders.get(i));
                if (handles[i] <= 0) throw new IllegalArgumentException("Invalid exported Binder handle");
            }
            java.io.DataInputStream in = new java.io.DataInputStream(new java.io.ByteArrayInputStream(wire));
            replaceWireHandles(in, wire, handles);
            if (in.available() != 0) throw new IllegalStateException("Invalid encoded Binder parcel");
            return wire;
        } catch (java.io.IOException e) {
            throw new IllegalStateException("Cannot encode Binder parcel", e);
        }
    }

    private static void skipWire(java.io.DataInputStream in, int n) throws java.io.IOException {
        if (n < 0 || n > in.available() || in.skipBytes(n) != n)
            throw new java.io.IOException("Invalid encoded Binder parcel");
    }

    private static void replaceWireHandles(java.io.DataInputStream in, byte[] wire, long[] handles)
            throws java.io.IOException {
        if (in.readInt() != BINDER_WIRE_MAGIC) throw new java.io.IOException("Invalid encoded Binder header");
        int size = in.readInt(), count = in.readInt();
        skipWire(in, size);
        for (int i = 0; i < count; i++) {
            in.readInt();
            replaceWireValueHandles(in, wire, handles);
        }
    }

    private static void replaceWireValueHandles(java.io.DataInputStream in, byte[] wire, long[] handles)
            throws java.io.IOException {
        switch (in.readUnsignedByte()) {
        case 0: return;
        case 1:
            int offset = wire.length - in.available();
            long id = in.readLong();
            if (id <= 0 || id > handles.length) throw new java.io.IOException("Invalid encoded Binder handle");
            java.nio.ByteBuffer.wrap(wire).putLong(offset, handles[(int) id - 1]);
            return;
        case 2: case 6: skipWire(in, in.readInt()); return;
        case 3: skipWire(in, 4); return;
        case 4: skipWire(in, 8); return;
        case 5: skipWire(in, 1); return;
        case 11: skipWire(in, 1); return;
        case 12: case 13: skipWire(in, 2); return;
        case 14: skipWire(in, 4); return;
        case 15: skipWire(in, 8); return;
        case 18: skipWire(in, 4); return;
        case 16:
            int kind = in.readUnsignedByte(), arrayLength = in.readInt();
            if (kind > 7 || arrayLength < 0 || arrayLength > BINDER_WIRE_MAX_OBJECTS)
                throw new java.io.IOException("Invalid encoded Binder array");
            if (kind < 7) skipWire(in, arrayLength * (kind == 0 ? 1 : kind < 3 ? 2 : kind == 3 || kind == 5 ? 4 : 8));
            else for (int i = 0; i < arrayLength; i++) {
                int present = in.readUnsignedByte();
                if (present > 1) throw new java.io.IOException("Invalid encoded Binder string array");
                if (present != 0) skipWire(in, in.readInt());
            }
            return;
        case 17:
            int listKind = in.readUnsignedByte(), listLength = in.readInt();
            if (listKind > 1 || listLength < 0 || listLength > BINDER_WIRE_MAX_OBJECTS)
                throw new java.io.IOException("Invalid encoded Binder list");
            for (int i = 0; i < listLength; i++) {
                int present = in.readUnsignedByte();
                if (present > 1) throw new java.io.IOException("Invalid encoded Binder list element");
                if (present != 0) skipWire(in, listKind == 1 ? 4 : in.readInt());
            }
            return;
        case 7:
            int entries = in.readInt();
            for (int i = 0; i < entries; i++) {
                skipWire(in, in.readInt());
                replaceWireValueHandles(in, wire, handles);
            }
            return;
        case 8:
            skipWire(in, in.readInt());
            int length = in.readInt(), before = in.available();
            replaceWireHandles(in, wire, handles);
            if (before - in.available() != length) throw new java.io.IOException("Invalid nested Binder parcel");
            return;
        case 9:
            int count = in.readInt();
            for (int i = 0; i < count; i++) replaceWireValueHandles(in, wire, handles);
            return;
        case 10:
            for (int i = 0; i < 7; i++) replaceWireValueHandles(in, wire, handles);
            skipWire(in, 4);
            int categories = in.readInt();
            for (int i = 0; i < categories; i++) skipWire(in, in.readInt());
            replaceWireValueHandles(in, wire, handles);
            return;
        default: throw new java.io.IOException("Invalid encoded Binder object");
        }
    }

    private static byte[] writeWireParcel(Parcel parcel, MeglerBinderExporter exporter, int depth, int[] count)
            throws java.io.IOException {
        if (depth > BINDER_WIRE_MAX_DEPTH || parcel.mSize > BINDER_WIRE_MAX_BYTES ||
                parcel.mObjectPositions.size() > BINDER_WIRE_MAX_OBJECTS)
            throw new IllegalArgumentException("Parcel exceeds Binder transport limits");
        WireOutput bytes = new WireOutput();
        java.io.DataOutputStream out = new java.io.DataOutputStream(bytes);
        out.writeInt(BINDER_WIRE_MAGIC);
        out.writeInt(parcel.mSize);
        out.writeInt(parcel.mObjectPositions.size());
        byte[] data = java.util.Arrays.copyOf(parcel.mBuf, parcel.mSize);
        ArrayList<Object> objects = new ArrayList<>();
        for (int pos : parcel.mObjectPositions) {
            if (pos < 0 || pos > parcel.mSize - 8 || word(data, pos) != OBJECT)
                throw new IllegalStateException("Invalid Parcel object position");
            int index = word(data, pos + 4);
            Object object = null;
            if (index != -1) {
                if (index < 0 || index >= parcel.mObjects.size())
                    throw new IllegalArgumentException("Invalid Parcel object reference");
                object = parcel.mObjects.get(index);
            }
            objects.add(object);
            putWord(data, pos + 4, -1);
        }
        out.write(data);
        int i = 0;
        for (int pos : parcel.mObjectPositions) {
            out.writeInt(pos);
            writeWireValue(out, objects.get(i++), exporter, depth, count);
        }
        out.flush();
        return bytes.toByteArray();
    }

    /** Decodes a wire parcel; the importer owns handle lifetime and peer identity. */
    public static Parcel meglerUnmarshallBinders(byte[] wire, MeglerBinderImporter importer) {
        if (wire == null || importer == null || wire.length < 12 ||
                wire.length > BINDER_WIRE_MAX_BYTES)
            throw new IllegalArgumentException("Invalid Binder parcel size");
        try {
            readWireParcel(wire, importer, true, 0, new int[] {0});
            importer.finishValidation();
            return readWireParcel(wire, importer, false, 0, new int[] {0});
        } catch (java.io.IOException e) {
            throw new IllegalArgumentException("Invalid Binder parcel", e);
        }
    }

    private static Parcel readWireParcel(byte[] wire, MeglerBinderImporter importer, boolean validateOnly,
            int depth, int[] count)
            throws java.io.IOException {
        if (depth > BINDER_WIRE_MAX_DEPTH) throw new IllegalArgumentException("Binder parcel nesting limit exceeded");
        java.io.DataInputStream in = new java.io.DataInputStream(new java.io.ByteArrayInputStream(wire));
        int magic = in.readInt(), size = in.readInt(), objects = in.readInt();
        if (magic != BINDER_WIRE_MAGIC || size < 0 || size > in.available() ||
                objects < 0 || objects > BINDER_WIRE_MAX_OBJECTS)
            throw new IllegalArgumentException("Invalid Binder parcel header");
        Parcel parcel = obtain();
        try {
            parcel.grow(size);
            in.readFully(parcel.mBuf, 0, size);
            parcel.mSize = size;
            int previous = -8;
            for (int i = 0; i < objects; i++) {
                int pos = in.readInt();
                if (pos < 0 || pos > size - 8 || pos < previous + 8 ||
                        word(parcel.mBuf, pos) != OBJECT || word(parcel.mBuf, pos + 4) != -1)
                    throw new IllegalArgumentException("Invalid Binder parcel reference");
                Object value = readWireValue(in, importer, validateOnly, depth, count, false);
                if (!validateOnly) {
                    int index = -1;
                    if (value != null) { index = parcel.mObjects.size(); parcel.mObjects.add(value); }
                    putWord(parcel.mBuf, pos + 4, index);
                    parcel.mObjectPositions.add(pos);
                }
                previous = pos;
            }
            if (in.available() != 0) throw new IllegalArgumentException("Trailing Binder parcel data");
            return parcel;
        } catch (java.io.IOException | RuntimeException | Error failure) {
            parcel.recycle();
            throw failure;
        }
    }

    /** Whether what comes next is a reference into the table (else it is written out in place, as Android lays it out). */
    private boolean objectNext() {
        int a = mPos;
        if (a + 4 > mSize) return false;
        return ((mBuf[a] & 255) | (mBuf[a + 1] & 255) << 8 | (mBuf[a + 2] & 255) << 16 | (mBuf[a + 3] & 255) << 24) == OBJECT;
    }
    public void writeBundle(Bundle b) { writeObj(b == null ? null : withOwnDescriptors(b)); }

    /*
     * The bundle as a transaction delivers it: its descriptors -- ParcelFileDescriptors in it, or in the Parcelables, arrays and
     * lists it holds -- duplicates the copy owns, as the kernel's binder gives the receiver descriptors of its own. Here a
     * transaction hands the bundle over in place, and its Parcelables were the sender's objects: Chromium's browser gives its
     * renderer the Mojo channel's socket in a FileDescriptorInfo of the Bundle of setupConnection and closes its own copy once
     * the renderer has answered (IParentProcess, called back within that same call here), and the renderer's descriptor was
     * that one: the browser's end of the channel saw it closed, took the renderer for dead and stopped it ("crash detected",
     * the WebView's renderer in a process of its own). A value with no descriptor in it stays itself.
     */
    private static Bundle withOwnDescriptors(Bundle b) {
        Bundle copy = new Bundle(b);
        for (String k : b.keySet()) {
            Object v = b.get(k), d = ownDescriptors(v, 0);
            if (d == v) continue;
            if (d instanceof Bundle) copy.putBundle(k, (Bundle) d);
            else if (d instanceof Parcelable) copy.putParcelable(k, (Parcelable) d);
            else if (d instanceof Parcelable[]) copy.putParcelableArray(k, (Parcelable[]) d);
            else if (d instanceof ArrayList) copy.putParcelableArrayList(k, (ArrayList<Parcelable>) d);
        }
        return copy;
    }

    /* `v` with duplicates of the descriptors in it, or `v` itself when it holds none (or cannot be made again). */
    private static Object ownDescriptors(Object v, int depth) {
        if (v == null || depth > 4) return v;
        try {
            if (v instanceof ParcelFileDescriptor) return ((ParcelFileDescriptor) v).dup();
            if (v instanceof java.io.FileDescriptor) return ParcelFileDescriptor.dup((java.io.FileDescriptor) v);
            if (v instanceof Bundle) {
                Bundle b = (Bundle) v, c = withOwnDescriptors(b);
                return c.keySet().stream().anyMatch(k -> c.get(k) != b.get(k)) ? c : v;
            }
            if (v instanceof Object[] && !(v instanceof String[])) {
                Object[] a = (Object[]) v, c = null;
                for (int i = 0; i < a.length; i++) {
                    Object d = ownDescriptors(a[i], depth + 1);
                    if (d != a[i]) { if (c == null) c = a.clone(); c[i] = d; }
                }
                return c != null ? c : v;
            }
            if (v instanceof ArrayList) {
                ArrayList<?> a = (ArrayList<?>) v;
                ArrayList<Object> c = null;
                for (int i = 0; i < a.size(); i++) {
                    Object d = ownDescriptors(a.get(i), depth + 1);
                    if (d != a.get(i)) { if (c == null) c = new ArrayList<>(a); c.set(i, d); }
                }
                return c != null ? c : v;
            }
            if (v instanceof Parcelable) {
                // Written out through its own writeToParcel; made again through its creator only when a descriptor was in it.
                Parcel q = obtain();
                ((Parcelable) v).writeToParcel(q, 0);
                boolean any = false;
                for (int i = 0; i < q.mObjects.size(); i++) {
                    Object o = q.mObjects.get(i), d = ownDescriptors(o, depth + 1);
                    if (d != o) { q.mObjects.set(i, d); any = true; }
                }
                if (!any) return v;
                Parcelable.Creator<?> c = creator(v.getClass().getName(), v.getClass().getClassLoader());
                if (c == null) return v;
                q.setDataPosition(0);
                Object made = c.createFromParcel(q);
                return made != null ? made : v;
            }
        } catch (Throwable t) {
            android.util.Log.w("Megler", "parcel: the descriptors of a " + v.getClass().getName() + " are handed over as they are (" + t + ")");
        }
        return v;
    }
    public Bundle readBundle() { return (Bundle) readObj(); }
    public Bundle readBundle(ClassLoader l) { Bundle b = readBundle(); if (b != null && l != null) b.setClassLoader(l); return b; }
    public void writePersistableBundle(PersistableBundle b) { writeObj(b); }
    public PersistableBundle readPersistableBundle() { return (PersistableBundle) readObj(); }
    public PersistableBundle readPersistableBundle(ClassLoader l) { return readPersistableBundle(); }
    public void writeParcelable(Parcelable p, int flags) { writeParcelableObject(p, flags); }
    public <T extends Parcelable> T readParcelable(ClassLoader l) { return (T) (objectNext() ? adapt(readObj(), l) : readWrittenParcelable(l)); }
    public <T> T readParcelable(ClassLoader l, Class<T> c) { return (T) (objectNext() ? adapt(readObj(), l) : readWrittenParcelable(l)); }
    public Parcelable.Creator<?> readParcelableCreator(ClassLoader l) { return null; }
    public <T> Parcelable.Creator<T> readParcelableCreator(ClassLoader l, Class<T> c) { return null; }
    public void writeParcelableCreator(Parcelable p) { writeString(p == null ? null : p.getClass().getName()); }
    public <T extends Parcelable> void writeTypedObject(T v, int flags) { writeParcelableObject(v, flags); }
    public <T> T readTypedObject(Parcelable.Creator<T> c) {
        if (objectNext()) return (T) adapt(readObj(), c);
        return readInt() != 0 ? c.createFromParcel(this) : null;
    }
    public <T extends Parcelable> void writeTypedList(List<T> v) { writeObj(v == null ? null : new ArrayList<>(v)); }
    public <T extends Parcelable> void writeTypedList(List<T> v, int flags) { writeTypedList(v); }
    public <T> ArrayList<T> createTypedArrayList(Parcelable.Creator<T> c) {
        if (!objectNext()) return writtenList(c);
        List<T> v = (List<T>) readObj();
        return v == null ? null : (ArrayList<T>) adaptAll(v, c);
    }
    public <T> void readTypedList(List<T> o, Parcelable.Creator<T> c) {
        List<T> v = objectNext() ? (List<T>) readObj() : writtenList(c);
        o.clear();
        if (v != null) o.addAll((List<T>) adaptAll(v, c));
    }
    public <T extends Parcelable> void writeTypedArray(T[] v, int flags) {
        writeObj(v == null || flags == 0 ? v : new ParcelableArrayWithFlags(v, flags));
    }
    public <T> T[] createTypedArray(Parcelable.Creator<T> c) {
        if (!objectNext()) return writtenArray(c);
        return (T[]) adaptArray(arrayValue(readObj()), c);
    }
    public <T> void readTypedArray(T[] o, Parcelable.Creator<T> c) {
        T[] v = objectNext() ? (T[]) adaptArray(arrayValue(readObj()), c) : writtenArray(c);
        if (v != null) System.arraycopy(v, 0, o, 0, Math.min(v.length, o.length));
    }
    public void writeParcelableArray(Parcelable[] v, int flags) {
        writeObj(v == null || flags == 0 ? v : new ParcelableArrayWithFlags(v, flags));
    }
    public <T> T[] readParcelableArray(ClassLoader l, Class<T> c) {
        Object value = readObj();
        if (!(value instanceof WireParcelableArray)) return (T[]) adaptArray((Object[]) value, l);
        Parcelable[] values = readWireParcelableArray(value, l);
        T[] result = (T[]) java.lang.reflect.Array.newInstance(c, values.length);
        System.arraycopy(values, 0, result, 0, values.length);
        return result;
    }
    public Parcelable[] readParcelableArray(ClassLoader l) {
        Object value = readObj();
        return value instanceof WireParcelableArray ? readWireParcelableArray(value, l) :
            (Parcelable[]) adaptArray((Object[]) value, l);
    }
    public void writeParcelableList(List<? extends Parcelable> v, int flags) { writeObj(v == null ? null : new ArrayList<>(v)); }
    public <T extends Parcelable> List<T> readParcelableList(List<T> o, ClassLoader l) { List<T> v = (List<T>) readObj(); o.clear(); if (v != null) for (T t : v) o.add((T) adapt(t, l)); return o; }
    public List readParcelableList(List o, ClassLoader l, Class c) { return readParcelableList(o, l); }
    public void writeSerializable(java.io.Serializable s) { writeObj(s); }
    public java.io.Serializable readSerializable() {
        return (java.io.Serializable) adaptSerializable(readObj(), dalvik.system.VMStack.getClosestUserClassLoader());
    }
    public Object readSerializable(ClassLoader l, Class c) {
        if (l == null && c != null) l = c.getClassLoader();
        if (l == null) l = dalvik.system.VMStack.getClosestUserClassLoader();
        Object value = adaptSerializable(readObj(), l);
        if (value != null && (!(value instanceof java.io.Serializable) || (c != null && !c.isInstance(value))))
            throw new BadParcelableException("Unexpected Serializable type: " + value.getClass().getName());
        return value;
    }
    public void writeValue(Object v) { writeObj(v); } public void writeValue(int type, Object v) { writeObj(v); }
    public Object readValue(ClassLoader l) {
        Object v = readObj();
        if (v instanceof WireParcelableArray) return readWireParcelableArray(v, l);
        return v instanceof Parcelable[] ? adaptArray((Object[]) v, l) : adapt(v, l);
    }
    public void writeMap(Map v) { writeObj(v == null ? null : new java.util.HashMap(v)); }
    public void readMap(Map o, ClassLoader l) { Map v = (Map) readObj(); if (v != null) o.putAll(v); }
    public void readMap(Map o, ClassLoader l, Class k, Class v) { readMap(o, l); }
    public java.util.HashMap readHashMap(ClassLoader l) { Map v = (Map) readObj(); return v == null ? null : new java.util.HashMap(v); }
    public java.util.HashMap readHashMap(ClassLoader l, Class k, Class v) { return readHashMap(l); }
    public void writeList(List v) { writeObj(v == null ? null : new ArrayList(v)); }
    public void readList(List o, ClassLoader l) { List v = (List) readObj(); if (v != null) o.addAll(v); }
    public void readList(List o, ClassLoader l, Class c) { readList(o, l); }
    public ArrayList readArrayList(ClassLoader l) { List v = (List) readObj(); if (v == null) return null; ArrayList out = new ArrayList(v.size()); for (Object o : v) out.add(adapt(o, l)); return out; }
    public ArrayList readArrayList(ClassLoader l, Class c) { return readArrayList(l); }
    public void writeArray(Object[] v) { writeObj(v); } public Object[] readArray(ClassLoader l) { return (Object[]) readObj(); } public Object[] readArray(ClassLoader l, Class c) { return readArray(l); }
    public void writeArrayMap(android.util.ArrayMap v) { writeObj(v); } public void readArrayMap(android.util.ArrayMap o, ClassLoaderProvider p) { Map v = (Map) readObj(); if (v != null) o.putAll(v); }
    public void writeArraySet(android.util.ArraySet v) { writeObj(v); } public android.util.ArraySet readArraySet(ClassLoader l) { return (android.util.ArraySet) readObj(); }
    public void writeTypedArrayMap(android.util.ArrayMap v, int f) { writeObj(v); } public android.util.ArrayMap createTypedArrayMap(Parcelable.Creator c) { return (android.util.ArrayMap) readObj(); }
    public void writeTypedSparseArray(android.util.SparseArray v, int f) { writeObj(v); } public android.util.SparseArray createTypedSparseArray(Parcelable.Creator c) { return (android.util.SparseArray) readObj(); }
    public void writeSparseArray(android.util.SparseArray v) { writeObj(v); } public android.util.SparseArray readSparseArray(ClassLoader l) { return (android.util.SparseArray) readObj(); }
    public android.util.SparseArray readSparseArray(ClassLoader l, Class c) { return readSparseArray(l); }
    public void writeSparseBooleanArray(android.util.SparseBooleanArray v) { writeObj(v); } public android.util.SparseBooleanArray readSparseBooleanArray() { return (android.util.SparseBooleanArray) readObj(); }
    public void writeStrongBinder(IBinder b) { writeObj(b); } public IBinder readStrongBinder() { return (IBinder) readObj(); }
    public void writeStrongInterface(IInterface i) { writeStrongBinder(i == null ? null : i.asBinder()); }
    public void writeBinderArray(IBinder[] v) { writeObj(v); } public IBinder[] createBinderArray() { return (IBinder[]) readObj(); } public void readBinderArray(IBinder[] o) { IBinder[] v = createBinderArray(); if (v != null) System.arraycopy(v, 0, o, 0, Math.min(v.length, o.length)); }
    public void writeBinderList(List v) { writeObj(v == null ? null : new ArrayList(v)); } public ArrayList createBinderArrayList() { List v = (List) readObj(); return v == null ? null : new ArrayList(v); } public void readBinderList(List o) { List v = (List) readObj(); o.clear(); if (v != null) o.addAll(v); }
    public void writeInterfaceArray(IInterface[] v) { writeObj(v); } public IInterface[] createInterfaceArray(java.util.function.IntFunction f, java.util.function.Function g) { return (IInterface[]) readObj(); } public void readInterfaceArray(IInterface[] o, java.util.function.Function g) { IInterface[] v = (IInterface[]) readObj(); if (v != null) System.arraycopy(v, 0, o, 0, Math.min(v.length, o.length)); }
    public void writeInterfaceList(List v) { writeObj(v == null ? null : new ArrayList(v)); } public ArrayList createInterfaceArrayList(java.util.function.Function f) { List v = (List) readObj(); return v == null ? null : new ArrayList(v); } public void readInterfaceList(List o, java.util.function.Function f) { List v = (List) readObj(); o.clear(); if (v != null) o.addAll(v); }
    public void writeFileDescriptor(java.io.FileDescriptor fd) { writeRawFileDescriptor(fd); }
    public ParcelFileDescriptor readFileDescriptor() {
        Object value = readObj();
        java.io.FileDescriptor fd = value instanceof OwnedFileDescriptor ? ((OwnedFileDescriptor) value).value.getFileDescriptor() :
            value instanceof ParcelFileDescriptor ? ((ParcelFileDescriptor) value).getFileDescriptor() :
            value instanceof java.io.FileDescriptor ? (java.io.FileDescriptor) value : null;
        if (fd == null) return null;
        try { return ParcelFileDescriptor.dup(fd); }
        catch (java.io.IOException e) { throw new IllegalStateException("Could not duplicate Parcel descriptor", e); }
    }
    public void writeRawFileDescriptor(java.io.FileDescriptor fd) {
        if (fd == null) { writeObj(null); return; }
        try { writeObj(new OwnedFileDescriptor(ParcelFileDescriptor.dup(fd))); }
        catch (java.io.IOException e) { throw new IllegalStateException("Could not duplicate Parcel descriptor", e); }
    }
    public java.io.FileDescriptor readRawFileDescriptor() {
        ParcelFileDescriptor copy = readFileDescriptor();
        if (copy == null) return null;
        return ParcelFileDescriptor.meglerOf(copy.detachFd());
    }
    public Parcelable readCreator(Parcelable.Creator c, ClassLoader l) { return (Parcelable) c.createFromParcel(this); }

    // ---- binder headers and exceptions, as AIDL code writes and reads them
    public void writeInterfaceToken(String t) { writeInt(0); writeInt(-1); writeInt(0x53595354 /* 'SYST' */); writeString(t); }
    public void enforceInterface(String t) { readInt(); readInt(); readInt(); if (t == null || !t.equals(readString())) throw new SecurityException("Binder interface mismatch"); }
    public void enforceNoDataAvail() {}
    public void writeNoException() { writeInt(0); }
    public static int getExceptionCode(Throwable e) {
        return e instanceof SecurityException ? -1 : e instanceof BadParcelableException ? -2 : e instanceof IllegalArgumentException ? -3 : e instanceof NullPointerException ? -4
            : e instanceof IllegalStateException ? -5 : e instanceof NetworkOnMainThreadException ? -6 : e instanceof UnsupportedOperationException ? -7 : e instanceof ServiceSpecificException ? -8 : 0;
    }
    public void writeException(Exception e) {
        int code = getExceptionCode(e);
        if (code == 0) { if (e instanceof RuntimeException) throw (RuntimeException) e; throw new RuntimeException(e); }
        writeInt(code); writeString(e.getMessage()); writeInt(0);
        if (code == -8) writeInt(((ServiceSpecificException) e).errorCode);
    }
    public void writeStackTrace(Throwable t) { writeInt(0); }
    public int readExceptionCode() { int code = readInt(); if (code == -128 /* EX_HAS_REPLY_HEADER */) { int size = readInt(); if (size != 0) setDataPosition(dataPosition() + size - 4); code = 0; } return code; }
    public void readException() { int code = readExceptionCode(); if (code != 0) readException(code, readString()); }
    public Exception createExceptionOrNull(int code, String msg) {
        switch (code) {
        case -1: return new SecurityException(msg);
        case -2: return new BadParcelableException(msg);
        case -3: return new IllegalArgumentException(msg);
        case -4: return new NullPointerException(msg);
        case -5: return new IllegalStateException(msg);
        case -6: return new NetworkOnMainThreadException();
        case -7: return new UnsupportedOperationException(msg);
        case -8: readInt(); return new ServiceSpecificException(readInt(), msg);
        default: return null;
        }
    }
    public void readException(int code, String msg) {
        readInt();                                                          /* the stack trace header */
        Exception e = createExceptionOrNull(code, msg);
        if (e instanceof RuntimeException) throw (RuntimeException) e;
        throw new RuntimeException("Unknown exception code: " + code + " msg " + msg);
    }
    public static boolean compareData(Parcel a, int ao, Parcel b, int bo, int len) {
        if (ao + len > a.mSize || bo + len > b.mSize) return false;
        for (int i = 0; i < len; i++) if (a.mBuf[ao + i] != b.mBuf[bo + i]) return false;
        return true;
    }
    public int compareData(Parcel o) { return compareData(this, 0, o, 0, Math.max(mSize, o.mSize)) ? 0 : 1; }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public static final int EX_HAS_NOTED_APPOPS_REPLY_HEADER = -127;
    public static final int FLAG_IS_REPLY_FROM_BLOCKING_ALLOWED_OBJECT = 1;
    public static final int FLAG_PROPAGATE_ALLOW_BLOCKING = 2;
    public static android.os.Parcelable.Creator STRING_CREATOR;
    public static long getGlobalAllocCount() { return 0L; }
    public static long getGlobalAllocSize() { return 0L; }
    public static int getValueType(java.lang.Object p0) { return 0; }
    public static boolean hasFileDescriptors(java.lang.Object p0) { return false; }
    protected static android.os.Parcel obtain(int p0) { return null; }
    protected static android.os.Parcel obtain(long p0) { return null; }
    public static void setStackTraceParceling(boolean p0) {}
    public void addFlags(int p0) {}
    public void adoptClassCookies(android.os.Parcel p0) {}
    public boolean allowSquashing() { return false; }
    public java.util.Map copyClassCookies() { return new java.util.HashMap(); }
    public java.lang.Object createFixedArray(java.lang.Class p0, android.os.Parcelable.Creator p1, int[] p2) { return null; }
    public java.lang.Object createFixedArray(java.lang.Class p0, java.util.function.Function p1, int[] p2) { return null; }
    public java.lang.Object createFixedArray(java.lang.Class p0, int[] p1) { return null; }
    public java.io.FileDescriptor[] createRawFileDescriptorArray() { return null; }
    public void destroy() {}
    public java.lang.Object getClassCookie(java.lang.Class p0) { return null; }
    public int getFlags() { return (megler.Fill.get(meglerFill, "Flags") instanceof Integer ? (Integer) megler.Fill.get(meglerFill, "Flags") : 0); }
    public long getOpenAshmemSize() { return 0L; }
    public boolean hasBinders() { return false; }
    public boolean hasBinders(int p0, int p1) { return false; }
    public boolean hasClassCookie(java.lang.Class p0) { return false; }
    public boolean hasReadWriteHelper() { return false; }
    public boolean isForRpc() { return false; }
    public void markSensitive() {}
    public boolean maybeWriteSquashed(android.os.Parcelable p0) { return false; }
    public boolean pushAllowFds(boolean p0) { return false; }
    public void putClassCookies(java.util.Map p0) {}
    public int readCallingWorkSourceUid() { return 0; }
    public void readFixedArray(java.lang.Object p0) {}
    public void readFixedArray(java.lang.Object p0, android.os.Parcelable.Creator p1) {}
    public void readFixedArray(java.lang.Object p0, java.util.function.Function p1) {}
    public void readRawFileDescriptorArray(java.io.FileDescriptor[] p0) {}
    public android.os.Parcelable readSquashed(android.os.Parcel.SquashReadHelper p0) { return null; }
    public void removeClassCookie(java.lang.Class p0, java.lang.Object p1) {}
    public boolean replaceCallingWorkSourceUid(int p0) { return false; }
    public void restoreAllowFds(boolean p0) {}
    public void restoreAllowSquashing(boolean p0) {}
    public void setClassCookie(java.lang.Class p0, java.lang.Object p1) {}
    public void setFlags(int p0) { meglerFill = megler.Fill.put(meglerFill, "Flags", Integer.valueOf(p0)); }
    public void setPropagateAllowBlocking() {}
    public void setReadWriteHelper(android.os.Parcel.ReadWriteHelper p0) {}
    public void writeFixedArray(java.lang.Object p0, int p1, int[] p2) {}
    public void writeRawFileDescriptorArray(java.io.FileDescriptor[] p0) {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public interface ClassLoaderProvider {
        java.lang.ClassLoader getClassLoader();
    }
    public static class ReadWriteHelper {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public static android.os.Parcel.ReadWriteHelper DEFAULT;
        public ReadWriteHelper() {}
        public java.lang.String readString16(android.os.Parcel p0) { return null; }
        public java.lang.String readString8(android.os.Parcel p0) { return null; }
        public void writeString16(android.os.Parcel p0, java.lang.String p1) {}
        public void writeString8(android.os.Parcel p0, java.lang.String p1) {}
    }
    public interface SquashReadHelper {
        java.lang.Object readRawParceled(android.os.Parcel p0);
    }
    // ---- end of generated nested classes

    // ---- Android's layout, where a writer wrote items out in place (see the overlay's note at the top)

    private <T> T[] writtenArray(Parcelable.Creator<T> c) {
        int n = readInt();
        if (n < 0) return null;
        T[] out = c.newArray(n);
        for (int i = 0; i < n; i++) out[i] = readTypedObject(c);
        return out;
    }
    private <T> ArrayList<T> writtenList(Parcelable.Creator<T> c) {
        int n = readInt();
        if (n < 0) return null;
        if (n > dataAvail() / 4) throw new BadParcelableException("Invalid typed list size");
        ArrayList<T> out = new ArrayList<>(n);
        for (int i = 0; i < n; i++) out.add(readTypedObject(c));
        return out;
    }
    /** A Parcelable as Android's writeParcelable lays it out: its class's name, then itself through its CREATOR. */
    private Object readWrittenParcelable(ClassLoader l) {
        String name = readString();
        if (name == null) return null;
        Parcelable.Creator<?> c = creator(name, l != null ? l : Parcel.class.getClassLoader());
        if (c == null) throw new BadParcelableException("ClassNotFoundException when unmarshalling: " + name);
        if (c instanceof Parcelable.ClassLoaderCreator) return ((Parcelable.ClassLoaderCreator<?>) c).createFromParcel(this, l);
        return c.createFromParcel(this);
    }

    // ---- a Parcelable read as the reader's class (see the overlay's note at the top)

    /** The object as the reader's creator makes it: itself when it is of the creator's class already. */
    private static Object adapt(Object o, Parcelable.Creator<?> c) {
        if (o instanceof WireParcelable) {
            WireParcelable value = (WireParcelable) o;
            if (c == null) throw new BadParcelableException("Parcelable creator is required: " + value.name);
            Class<?> expected = c.newArray(0).getClass().getComponentType();
            if (expected == null || !expected.getName().equals(value.name))
                throw new BadParcelableException("Parcelable type mismatch: " + value.name);
            value.data.setDataPosition(0);
            return c.createFromParcel(value.data);
        }
        if (!(o instanceof Parcelable) || c == null) return o;
        Class<?> want = c.newArray(0).getClass().getComponentType();
        if (want == null || want.isInstance(o)) return o;
        Parcel p = obtain();
        try {
            ((Parcelable) o).writeToParcel(p, 0);
            p.setDataPosition(0);
            return c.createFromParcel(p);
        } finally { p.recycle(); }
    }
    /** The object as the class loader's class of its name makes it, when that is another class than its own. */
    private static Object adapt(Object o, ClassLoader l) {
        if (o instanceof WireParcelable) {
            WireParcelable value = (WireParcelable) o;
            ClassLoader loader = l != null ? l : Parcel.class.getClassLoader();
            Parcelable.Creator<?> c = creator(value.name, loader);
            if (c == null) throw new BadParcelableException("Parcelable creator not found: " + value.name);
            value.data.setDataPosition(0);
            if (c instanceof Parcelable.ClassLoaderCreator)
                return ((Parcelable.ClassLoaderCreator<?>) c).createFromParcel(value.data, loader);
            return c.createFromParcel(value.data);
        }
        if (!(o instanceof Parcelable)) return adaptSerializable(o, l);
        if (l == null) return o;
        Class<?> have = o.getClass();
        ClassLoader own = have.getClassLoader();
        if (own == null || own == l) return o;
        Parcelable.Creator<?> c = creator(have.getName(), l);
        return c == null ? o : adapt(o, c);
    }

    // Reconstitute a live in-process object only when the reader defines a different class of the same name.
    // The wire codec neither accepts Serializable bytes nor calls this helper recursively on wire values.
    private static Object adaptSerializable(Object value, ClassLoader loader) {
        if (!(value instanceof java.io.Serializable) || loader == null) return value;
        Class<?> source = value.getClass();
        if (source.getClassLoader() == null || source.getClassLoader() == loader) return value;
        final Class<?> target;
        try {
            target = Class.forName(source.getName(), false, loader);
        } catch (ClassNotFoundException e) {
            throw new BadParcelableException(e);
        }
        if (target == source) return value;
        if (!java.io.Serializable.class.isAssignableFrom(target))
            throw new BadParcelableException("Reader's class is not Serializable: " + target.getName());
        try {
            java.io.ByteArrayOutputStream bytes = new java.io.ByteArrayOutputStream();
            try (java.io.ObjectOutputStream out = new java.io.ObjectOutputStream(bytes)) {
                out.writeObject(value);
            }
            try (java.io.ObjectInputStream in = new java.io.ObjectInputStream(new java.io.ByteArrayInputStream(bytes.toByteArray())) {
                @Override protected Class<?> resolveClass(java.io.ObjectStreamClass descriptor)
                        throws java.io.IOException, ClassNotFoundException {
                    String name = descriptor.getName();
                    switch (name) {
                    case "boolean": case "byte": case "char": case "short": case "int":
                    case "long": case "float": case "double": case "void":
                        return super.resolveClass(descriptor);
                    default:
                        return Class.forName(name, false, loader);
                    }
                }
            }) {
                Object copy = in.readObject();
                if (!target.isInstance(copy))
                    throw new BadParcelableException("Serializable resolved to an unexpected type: " + target.getName());
                return copy;
            }
        } catch (java.io.IOException | ClassNotFoundException e) {
            throw new BadParcelableException(e);
        }
    }
    private static Parcelable.Creator<?> creator(String name, ClassLoader l) {
        try {
            Class<?> k = Class.forName(name, true, l);
            return (Parcelable.Creator<?>) k.getField("CREATOR").get(null);
        } catch (Throwable t) { return null; }
    }
    private static List<?> adaptAll(List<?> v, Parcelable.Creator<?> c) {
        ArrayList<Object> out = new ArrayList<>(v.size());
        for (Object o : v) out.add(adapt(o, c));
        return out;
    }
    private static Object[] adaptArray(Object[] v, Parcelable.Creator<?> c) {
        if (v == null || c == null) return v;
        Object[] out = c.newArray(v.length);
        if (out.getClass().getComponentType().isAssignableFrom(v.getClass().getComponentType())) return v;
        for (int i = 0; i < v.length; i++) out[i] = adapt(v[i], c);
        return out;
    }
    private static Object[] adaptArray(Object[] v, ClassLoader l) {
        if (v == null || l == null) return v;
        boolean same = true;
        Object[] out = v.clone();
        for (int i = 0; i < v.length; i++) { out[i] = adapt(v[i], l); same &= out[i] == v[i]; }
        if (same) return v;
        // An array of the reader's class, as Android's readParcelableArray(loader, class) makes one; Parcelable[] otherwise.
        Class<?> k = null;
        for (Object o : out) if (o != null) { if (k == null) k = o.getClass(); else if (k != o.getClass()) { k = Parcelable.class; break; } }
        Object[] typed = (Object[]) java.lang.reflect.Array.newInstance(k != null ? k : Parcelable.class, out.length);
        System.arraycopy(out, 0, typed, 0, out.length);
        return typed;
    }
}
