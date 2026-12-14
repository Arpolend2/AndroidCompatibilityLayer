import android.os.BadParcelableException;
import android.os.Parcel;
import dalvik.system.VMStack;
import java.io.Serializable;
import java.net.URL;
import java.net.URLClassLoader;
import java.nio.file.Paths;

public final class ParcelSerializableTest {
    private static void check(boolean ok, String detail) {
        if (!ok) throw new AssertionError(detail);
    }

    public static void main(String[] args) throws Exception {
        URL fixture = Paths.get(args[0]).toUri().toURL();
        try (URLClassLoader writer = new URLClassLoader(new URL[] {fixture}, null);
             URLClassLoader reader = new URLClassLoader(new URL[] {fixture}, null)) {
            Serializable message = (Serializable) writer.loadClass("guest.Message").getConstructor().newInstance();
            Class<?> expected = reader.loadClass("guest.Message");
            Parcel p = Parcel.obtain();
            try {
                p.writeSerializable(message);
                p.writeValue(message);
                p.writeSerializable(null);
                p.setDataPosition(0);
                Object copy = p.readSerializable(null, expected);
                check(expected.isInstance(copy) && copy != message, "typed read uses recipient class");
                Object command = expected.getField("command").get(copy);
                check(command.getClass().getClassLoader() == reader && ((Enum<?>) command).name().equals("SEND"),
                    "nested enum uses recipient class");
                check(expected.getField("payloadType").get(copy) == int.class, "primitive class survives");
                check(expected.isInstance(p.readValue(reader)), "generic read uses recipient class");
                check(p.readSerializable(reader, expected) == null, "null survives");
                p.setDataPosition(0);
                VMStack.caller = reader;
                check(expected.isInstance(p.readSerializable()), "legacy read uses caller loader");
                p.setDataPosition(0);
                VMStack.caller = writer;
                check(p.readSerializable() == message, "same class retains identity");
                p.setDataPosition(0);
                try {
                    p.readSerializable(reader, String.class);
                    throw new AssertionError("typed Serializable read accepted the wrong type");
                } catch (BadParcelableException expectedFailure) {
                    // Report bad input at the Parcel boundary, not as a later ClassCastException.
                }
                try {
                    p.meglerMarshallBinders(binder -> 1L);
                    throw new AssertionError("an application Serializable entered the Binder wire format");
                } catch (IllegalArgumentException expectedFailure) {
                    check(expectedFailure.getMessage().contains("cannot encode this Parcel object"), "wire rejected the Serializable value");
                }
            } finally {
                p.recycle();
            }
        }
    }
}
