package megler;

import android.content.Intent;

public final class AudioOutput {
    public static Intent headsetPlug() {
        return new Intent(android.media.AudioManager.ACTION_HEADSET_PLUG);
    }
}
