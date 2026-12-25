import android.os.Parcel;
import java.nio.file.Files;
import java.nio.file.Paths;

public class ParcelIpcCompatibilityTest {
    public static void main(String[] args) throws Exception {
        if ("new-write".equals(args[0])) {
            Parcel p = Parcel.obtain();
            p.writeValue("value");
            Files.write(Paths.get(args[1]), megler.Flat.parcelObjects(p, null));
        } else if ("old-read".equals(args[0])) {
            byte[] table = Files.readAllBytes(Paths.get(args[1]));
            Object[] values = megler.Flat.objects(table, 0, table.length, null);
            if (values.length != 1 || !"value".equals(values[0])) throw new AssertionError();
        } else if ("old-write".equals(args[0])) {
            Files.write(Paths.get(args[1]), megler.Flat.objects(new Object[] {"value"}));
        } else if ("new-read".equals(args[0])) {
            byte[] table = Files.readAllBytes(Paths.get(args[1]));
            Parcel source = Parcel.obtain();
            source.writeValue("value");
            Parcel restored = Parcel.obtain();
            megler.Flat.restoreParcel(restored, source.meglerBytes(), table, 0, table.length, null, null);
            if (!"value".equals(restored.readValue(null))) throw new AssertionError();
        } else {
            throw new IllegalArgumentException(args[0]);
        }
    }
}
