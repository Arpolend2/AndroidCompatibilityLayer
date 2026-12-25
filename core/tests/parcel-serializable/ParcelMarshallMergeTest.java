import android.os.BadParcelableException;
import android.os.Parcel;
import android.os.Parcelable;
import java.nio.file.Files;
import java.nio.file.Paths;

public class ParcelMarshallMergeTest {
    private static final class DescriptorValue implements Parcelable {
        public int describeContents() { return Parcelable.CONTENTS_FILE_DESCRIPTOR; }
        public void writeToParcel(Parcel parcel, int flags) {}
    }
    private static void check(boolean value) {
        if (!value) throw new AssertionError();
    }

    private static int word(byte[] data, int at) {
        return (data[at] & 255) | (data[at + 1] & 255) << 8 |
                (data[at + 2] & 255) << 16 | (data[at + 3] & 255) << 24;
    }

    private static void putWord(byte[] data, int at, int value) {
        for (int i = 0; i < 4; i++) data[at + i] = (byte) (value >>> (i * 8));
    }

    private static byte[] makeBytes() {
        Parcel p = Parcel.obtain();
        p.writeInt(0x8c0ffee1);
        p.writeInt(0);
        p.writeValue("persistent value");
        byte[] bytes = p.marshall();
        p.recycle();
        return bytes;
    }

    private static void verify(byte[] bytes) {
        Parcel p = Parcel.obtain();
        p.unmarshall(bytes, 0, bytes.length);
        check(p.dataSize() == 16);
        check(p.readValue(null) == null);
        check("persistent value".equals(p.readValue(null)));
        Parcel dst = Parcel.obtain();
        dst.writeValue("other");
        dst.appendFrom(p, 0, p.dataSize());
        dst.setDataPosition(0);
        check("other".equals(dst.readValue(null)));
        check(dst.readValue(null) == null);
        check("persistent value".equals(dst.readValue(null)));
        dst.recycle();
        p.recycle();
    }

    private static void reject(byte[] bytes) {
        boolean rejected = false;
        try { Parcel.obtain().unmarshall(bytes, 0, bytes.length); }
        catch (BadParcelableException expected) { rejected = true; }
        check(rejected);
    }

    private static void rejectIpc(Parcel target, byte[] raw, byte[] table) {
        boolean rejected = false;
        try { megler.Flat.restoreParcel(target, raw, table, 0, table.length, null, null); }
        catch (BadParcelableException expected) { rejected = true; }
        check(rejected);
        target.setDataPosition(8);
        check("ipc value".equals(target.readValue(null)));
    }

    private static void ipcPositions() {
        Parcel source = Parcel.obtain();
        source.writeInt(0x8c0ffee1);
        source.writeInt(0);
        source.writeValue("ipc value");
        byte[] raw = source.meglerBytes();
        byte[] table = megler.Flat.parcelObjects(source, null);
        Object[] legacy = megler.Flat.objects(table, 0, table.length, null);
        check(legacy.length == 1 && "ipc value".equals(legacy[0]));
        Parcel restored = Parcel.obtain();
        megler.Flat.restoreParcel(restored, raw, table, 0, table.length, null, null);
        Parcel dst = Parcel.obtain();
        dst.writeValue("existing");
        dst.appendFrom(restored, 0, restored.dataSize());
        dst.setDataPosition(0);
        check("existing".equals(dst.readValue(null)));
        check(dst.readInt() == 0x8c0ffee1);
        check(dst.readInt() == 0);
        check("ipc value".equals(dst.readValue(null)));
        byte[] invalid = table.clone();
        invalid[invalid.length - 1] = 1;
        rejectIpc(restored, raw, invalid);
        invalid = table.clone();
        invalid[invalid.length - 12] ^= 1;
        rejectIpc(restored, raw, invalid);
        invalid = table.clone();
        invalid[invalid.length - 5] = 2;
        rejectIpc(restored, raw, invalid);
        rejectIpc(restored, raw, java.util.Arrays.copyOf(table, table.length + 1));
        rejectIpc(restored, raw, java.util.Arrays.copyOf(table, table.length - 1));
        byte[] oldTable = megler.Flat.objects(source.meglerObjects());
        Parcel old = Parcel.obtain();
        megler.Flat.restoreParcel(old, raw, oldTable, 0, oldTable.length, null, null);
        check("ipc value".equals(old.meglerObjects()[0]));
        source.recycle();
        restored.recycle();

        final android.os.IBinder binder = (android.os.IBinder) java.lang.reflect.Proxy.newProxyInstance(
                android.os.IBinder.class.getClassLoader(), new Class<?>[] {android.os.IBinder.class},
                (proxy, method, args) -> null);
        megler.Flat.Live live = new megler.Flat.Live() {
            public void writeBinder(java.io.DataOutputStream out, android.os.IBinder value) throws java.io.IOException {
                check(value == binder);
                out.writeInt(7);
            }
            public android.os.IBinder readBinder(java.io.DataInputStream in) throws java.io.IOException {
                check(in.readInt() == 7);
                return binder;
            }
            public void writePending(java.io.DataOutputStream out, android.app.PendingIntent value) {
                throw new AssertionError();
            }
            public android.app.PendingIntent readPending(java.io.DataInputStream in) {
                throw new AssertionError();
            }
        };
        source = Parcel.obtain();
        source.writeStrongBinder(binder);
        table = megler.Flat.parcelObjects(source, live);
        check(megler.Flat.objects(table, 0, table.length, null, live)[0] == binder);
        restored = Parcel.obtain();
        megler.Flat.restoreParcel(restored, source.meglerBytes(), table, 0, table.length, null, live);
        check(restored.readStrongBinder() == binder);
        source.recycle();
        restored.recycle();

        source = Parcel.obtain();
        source.writeInt(5);
        table = megler.Flat.parcelObjects(source, null);
        restored = Parcel.obtain();
        megler.Flat.restoreParcel(restored, source.meglerBytes(), table, 0, table.length, null, null);
        check(restored.readInt() == 5 && restored.meglerObjectPositions().length == 0);
        source.recycle();
        restored.recycle();
        dst.recycle();
        old.recycle();

        source = Parcel.obtain();
        source.writeInt(0x8c0ffee1);
        source.writeInt(-1);
        source.writeValue(null);
        raw = source.meglerBytes();
        table = megler.Flat.parcelObjects(source, null);
        restored = Parcel.obtain();
        megler.Flat.restoreParcel(restored, raw, table, 0, table.length, null, null);
        check(restored.meglerObjectPositions().length == 1 && restored.meglerObjectPositions()[0] == 8);
        source.recycle();
        restored.recycle();
    }

    public static void main(String[] args) throws Exception {
        if (args[0].equals("write")) {
            ipcPositions();
            byte[] bytes = makeBytes();
            verify(bytes);
            Parcel descriptor = Parcel.obtain();
            descriptor.writeValue(new DescriptorValue());
            boolean refused = false;
            try { descriptor.marshall(); }
            catch (IllegalStateException expected) { refused = true; }
            check(refused);
            descriptor.recycle();
            Parcel nullValue = Parcel.obtain();
            nullValue.writeValue(null);
            byte[] nullBytes = nullValue.marshall();
            nullValue.unmarshall(nullBytes, 0, nullBytes.length);
            check(nullValue.readValue(null) == null);
            nullValue.recycle();
            int trailer = bytes.length - 24;
            Object[] table = megler.Flat.objects(bytes, 16, word(bytes, trailer + 16), null);
            check(table.length == 1 && "persistent value".equals(table[0]));
            byte[] corrupt = bytes.clone();
            putWord(corrupt, 16 + word(corrupt, trailer + 16) - 12, 1);
            reject(corrupt);
            Files.write(Paths.get(args[1]), bytes);
        } else {
            byte[] bytes = Files.readAllBytes(Paths.get(args[1]));
            verify(bytes);
            int trailer = bytes.length - 24;
            int flatLength = word(bytes, trailer + 16);
            int positions = 16 + flatLength - 12;
            putWord(bytes, positions, 1);
            reject(bytes);
        }
        System.out.println("Parcel marshalling merge checks passed");
    }
}
