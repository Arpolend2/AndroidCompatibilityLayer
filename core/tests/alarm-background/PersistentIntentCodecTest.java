import android.content.ComponentName;
import android.content.Intent;
import android.os.Binder;
import android.os.Bundle;
import java.nio.file.Files;
import java.nio.file.Paths;
import megler.PersistentIntentCodec;

public final class PersistentIntentCodecTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        if ("write".equals(args[0])) {
            Intent intent = new Intent("alarm.action")
                .setComponent(new ComponentName("example.app", "example.app.Receiver"))
                .setIdentifier("alarm-id")
                .addCategory("alarm.category")
                .addFlags(0x20)
                .putExtra("message", "hello")
                .putExtra("number", 42);
            Bundle nested = new Bundle();
            nested.putLong("time", 123456789L);
            intent.putExtra("nested", nested);
            Files.write(Paths.get(args[1]), PersistentIntentCodec.encode(intent));

            Bundle forbidden = new Bundle();
            forbidden.putBinder("binder", new Binder());
            intent.putExtra("forbidden", forbidden);
            try {
                PersistentIntentCodec.encode(intent);
                throw new AssertionError("Binder accepted in a persistent intent");
            } catch (IllegalArgumentException expected) {}
        } else {
            Intent intent = PersistentIntentCodec.decode(Files.readAllBytes(Paths.get(args[1])));
            check("alarm.action".equals(intent.getAction()), "action");
            check(new ComponentName("example.app", "example.app.Receiver").equals(intent.getComponent()), "component");
            check("alarm-id".equals(intent.getIdentifier()), "identifier");
            check(intent.hasCategory("alarm.category") && intent.getFlags() == 0x20, "categories and flags");
            check("hello".equals(intent.getStringExtra("message")) && intent.getIntExtra("number", -1) == 42, "extras");
            check(intent.getBundleExtra("nested").getLong("time") == 123456789L, "nested bundle");
            System.out.println("Persistent intent survived a separate JVM");
        }
    }
}
