package megler;

import android.content.Intent;
import java.io.IOException;

/** Shared persistence API; payload validation and bounds live in PersistentIntent. */
public final class PersistentIntentCodec {
    private PersistentIntentCodec() {}

    public static byte[] encode(Intent intent) {
        try { return PersistentIntent.encode(intent); }
        catch (IOException invalid) { throw new IllegalArgumentException("Invalid persistent Intent", invalid); }
    }

    public static Intent decode(byte[] bytes) {
        try { return PersistentIntent.decode(bytes); }
        catch (IOException invalid) { throw new IllegalArgumentException("Invalid persistent Intent", invalid); }
    }
}
