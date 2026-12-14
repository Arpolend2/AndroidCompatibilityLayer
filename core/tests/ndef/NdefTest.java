import android.nfc.FormatException;
import android.nfc.NdefMessage;
import android.nfc.NdefRecord;
import android.os.Parcel;
import java.nio.ByteBuffer;
import java.util.Arrays;

public class NdefTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static void rejects(byte[] bytes, String message) {
        try {
            new NdefMessage(bytes);
            throw new AssertionError(message);
        } catch (FormatException expected) {
            check(expected.getMessage() != null, "format error has a reason");
        }
    }

    public static void main(String[] args) throws Exception {
        NdefRecord text = NdefRecord.createTextRecord("en", "Hello");
        NdefRecord uri = NdefRecord.createUri("https://www.example.org/path");
        NdefMessage message = new NdefMessage(text, uri);
        NdefMessage copy = new NdefMessage(message.toByteArray());
        check(message.equals(copy), "multiple records round-trip");
        check("text/plain".equals(copy.getRecords()[0].toMimeType()), "text MIME type");
        check("https://www.example.org/path".equals(copy.getRecords()[1].toUri().toString()), "URI prefix");
        check(message.getByteArrayLength() == message.toByteArray().length, "serialized length");
        check(text.toString().contains("type=54"), "record diagnostic");
        Parcel parcel = Parcel.obtain();
        message.writeToParcel(parcel, 0);
        parcel.setDataPosition(0);
        check(message.equals(NdefMessage.CREATOR.createFromParcel(parcel)), "parcel round-trip");
        parcel.recycle();

        byte[] longPayload = new byte[256];
        Arrays.fill(longPayload, (byte) 0xa5);
        NdefRecord longRecord = NdefRecord.createMime(" Text/Plain; charset=UTF-8 ", longPayload);
        check("text/plain".equals(longRecord.toMimeType()), "normalized MIME");
        check(Arrays.equals(longPayload, new NdefMessage(new NdefMessage(longRecord).toByteArray())
                .getRecords()[0].getPayload()), "long payload round-trip");

        byte[] chunks = { (byte) 0xb1, 1, 2, 0x54, 'a', 'b', 0x56, 0, 1, 'c' };
        check(Arrays.equals(new byte[] { 'a', 'b', 'c' },
                new NdefMessage(chunks).getRecords()[0].getPayload()), "chunk assembly");
        rejects(new byte[] { 0x51, 1, 0, 0x54 }, "missing MB");
        rejects(new byte[] { (byte) 0xd1, 1, 2, 0x54, 'a' }, "truncated payload");
        rejects(new byte[] { (byte) 0xf1, 1, 0, 0x54 }, "ME and CF together");
        rejects(new byte[] { (byte) 0xd6, 0, 0 }, "unchanged TNF without chunk");
        rejects(new byte[] { (byte) 0xd0, 0, 0, 1 }, "trailing byte");

        int max = 10 * (1 << 20);
        ByteBuffer oversized = ByteBuffer.allocate(max + 11);
        oversized.put((byte) 0xa1).put((byte) 1).putInt(max).put((byte) 0x54);
        oversized.position(7 + max);
        oversized.put((byte) 0x56).put((byte) 0).put((byte) 1).put((byte) 0);
        rejects(oversized.array(), "aggregate chunk limit");
        System.out.println("NDEF host tests passed");
    }
}
