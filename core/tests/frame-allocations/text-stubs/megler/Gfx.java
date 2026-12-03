package megler;

/** Monospaced break provider; captures the exact range crossing the existing JNI contract. */
public final class Gfx {
    public static String lastText;
    public static int lastStart, lastEnd, calls;
    public static boolean refuseWords;
    public static int txBreak(String text, int start, int end, float width, int[] paint, long face, boolean words) {
        lastText = text; lastStart = start; lastEnd = end; calls++;
        if (words && refuseWords) return 0;
        return Math.min(end - start, Math.max(0, (int) width));
    }
}
