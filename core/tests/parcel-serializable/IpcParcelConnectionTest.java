import android.os.BadParcelableException;
import android.os.Parcel;
import java.io.ByteArrayOutputStream;
import java.io.DataOutputStream;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;

public class IpcParcelConnectionTest {
    public static void main(String[] args) throws Exception {
        try { android.os.Looper.prepare(); } catch (UnsatisfiedLinkError expected) {}
        android.os.Looper.prepareMainLooper();
        Class<?> unsafeClass = Class.forName("sun.misc.Unsafe");
        Field singleton = unsafeClass.getDeclaredField("theUnsafe");
        singleton.setAccessible(true);
        Object unsafe = singleton.get(null);
        Class<?> connectionClass = Class.forName("megler.Ipc$Connection");
        Object connection = unsafeClass.getMethod("allocateInstance", Class.class).invoke(unsafe, connectionClass);
        Method write = connectionClass.getDeclaredMethod("writeParcel", DataOutputStream.class, Parcel.class);
        Method read = connectionClass.getDeclaredMethod("readParcel", byte[].class, int.class, Parcel.class, ClassLoader.class);
        write.setAccessible(true);
        read.setAccessible(true);

        Parcel source = Parcel.obtain();
        source.writeInt(0x8c0ffee1);
        source.writeInt(0);
        source.writeValue("wire value");
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        DataOutputStream stream = new DataOutputStream(output);
        stream.writeByte(7);
        write.invoke(connection, stream, source);
        byte[] wire = output.toByteArray();
        Parcel received = Parcel.obtain();
        read.invoke(connection, wire, 1, received, IpcParcelConnectionTest.class.getClassLoader());

        Parcel destination = Parcel.obtain();
        destination.writeValue("prior");
        destination.appendFrom(received, 0, received.dataSize());
        destination.setDataPosition(0);
        if (!"prior".equals(destination.readValue(null)) || destination.readInt() != 0x8c0ffee1 ||
                destination.readInt() != 0 || !"wire value".equals(destination.readValue(null)))
            throw new AssertionError("incorrect IPC reference positions");

        wire[wire.length - 1] = 1;
        try {
            read.invoke(connection, wire, 1, received, IpcParcelConnectionTest.class.getClassLoader());
            throw new AssertionError("invalid position accepted");
        } catch (InvocationTargetException e) {
            if (!(e.getCause() instanceof BadParcelableException)) throw e;
        }
        output.reset();
        write.invoke(connection, stream, (Object) null);
        Parcel empty = Parcel.obtain();
        read.invoke(connection, output.toByteArray(), 0, empty, IpcParcelConnectionTest.class.getClassLoader());
        if (empty.dataSize() != 0) throw new AssertionError("null IPC parcel");
        empty.recycle();
        source.recycle();
        received.recycle();
        destination.recycle();
    }
}
