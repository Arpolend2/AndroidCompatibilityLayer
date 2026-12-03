import megler.PersistentIntent;
import android.content.ComponentName;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import java.io.IOException;
import java.util.Arrays;

public final class PersistentIntentTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        Intent original = new Intent("alarm").setComponent(new ComponentName("example.app", "example.app.Reminder"))
            .setPackage("example.app").setDataAndType(Uri.parse("content://example.app/1"), "text/plain")
            .setIdentifier("reminder1").addCategory("b").addCategory("a").setFlags(16);
        Bundle nested = new Bundle();
        nested.putString("title", "Reminder");
        original.putExtra("nested", nested);
        original.putExtra("count", 7);
        original.putExtra("data", new byte[] {1, 2, 3});
        original.putExtra("names", new String[] {"a", null, "b"});
        Intent restored = PersistentIntent.decode(PersistentIntent.encode(original));
        check(original.filterEquals(restored), "filter fields preserved");
        check(restored.getIdentifier().equals("reminder1"), "identifier preserved");
        check(restored.getFlags() == 16 && restored.getIntExtra("count", 0) == 7, "flags and scalar extras preserved");
        check(restored.getBundleExtra("nested").getString("title").equals("Reminder"), "nested extras preserved");
        check(Arrays.equals(restored.getByteArrayExtra("data"), new byte[] {1, 2, 3}), "binary payload preserved");
        check(Arrays.equals(restored.getStringArrayExtra("names"), new String[] {"a", null, "b"}), "array preserved");
        String key = PersistentIntent.key(1, 9, "example.app", original);
        Intent update = new Intent(original).putExtra("count", 8).setFlags(32);
        check(key.equals(PersistentIntent.key(1, 9, "example.app", update)), "extras and flags do not change key");
        check(!key.equals(PersistentIntent.key(2, 9, "example.app", update)), "delivery kind changes key");
        original.putExtra("unsupported", new java.util.Date());
        try {
            PersistentIntent.encode(original);
            throw new AssertionError("arbitrary Serializable accepted");
        } catch (IOException expected) {}
        byte[] encoded = PersistentIntent.encode(update);
        try {
            PersistentIntent.decode(Arrays.copyOf(encoded, encoded.length - 1));
            throw new AssertionError("truncated payload accepted");
        } catch (IOException expected) {}
        System.out.println("PersistentIntent OK");
    }
}
