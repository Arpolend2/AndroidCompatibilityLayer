package megler;

import android.speech.tts.TextToSpeech;
import java.util.Locale;

/* The system text-to-speech engine (upstream Megler 5367b12d) as Aurora has it: run against a stand-in megler.Native. */
public final class SpeechTest {
    private static int failures;
    private static void check(boolean ok, String what) {
        if (!ok) { failures++; System.out.println("FAIL: " + what); }
    }

    private static void voices(String lines) throws Exception {
        Native.voices = lines;
        java.lang.reflect.Field f = Speech.class.getDeclaredField("sVoices");
        f.setAccessible(true);
        f.set(null, null);
    }

    public static void main(String[] args) throws Exception {
        voices(null);
        check(Speech.availability(Locale.US) == TextToSpeech.LANG_NOT_SUPPORTED, "no host speech: English not supported, not missing data");
        check(Speech.voiceFor(Locale.US) == null, "no host speech: no voice");

        voices("v1\tElena\tru-RU\t2\t1\nbad\n");
        check(Speech.availability(new Locale("ru", "RU")) == TextToSpeech.LANG_COUNTRY_AVAILABLE, "Russian voice country-available");
        check(Speech.availability(new Locale("ru")) == TextToSpeech.LANG_AVAILABLE, "Russian language available");
        check(Speech.availability(Locale.US) == TextToSpeech.LANG_MISSING_DATA, "host with speech: English missing data");
        check(Speech.voiceFor(new Locale("ru")) != null, "Russian voice found");

        if (failures != 0) System.exit(1);
        System.out.println("SpeechTest: all passed");
    }
}
