package megler;

public final class Native {
    public static int selectedAccent = 0x00123456;
    public static int lastSeed, lastPalette, lastTone;
    public static int logCount;
    public static String lastLogTag, lastLogMessage;

    public static int accentColor() { return selectedAccent; }
    public static int paletteTone(int seed, int palette, int tone) {
        lastSeed = seed;
        lastPalette = palette;
        lastTone = tone;
        return 0xFF35A7D2;
    }
    public static void log(int priority, String tag, String message) {
        logCount++;
        lastLogTag = tag;
        lastLogMessage = message;
    }
}
