// Added by the overlay (the original has no such class): Android's android.text.TextLine, a hidden class of the platform
// that lays out one line of styled text for Layout. Megler's layouts do not use it; it is here for the apps that reach into
// it by reflection, as Android's has it. The common one is the workaround for TextLine's cache leaking the last texts
// drawn (Android 4 to 9): a class initializer takes Class.forName("android.text.TextLine").getDeclaredField("sCached")
// and empties the array -- Apple Music's com.apple.android.music.k.e does, and logged ClassNotFoundException at each start
// (0.1.0.826). So: Android 9's `private static final TextLine[] sCached = new TextLine[3]`, its obtain() and recycle()
// keeping three lines there as Android's do, and the line's fields that recycle() clears. What draws and measures a line
// is not here: nothing in Megler calls it.
package android.text;

/** @hide on Android: one line of styled text, laid out for drawing and measuring. */
public class TextLine {
    private TextPaint mPaint;
    private CharSequence mText;
    private int mStart;
    private int mLen;
    private int mDir;
    private boolean mHasTabs;
    private boolean mCharsValid;
    private Spanned mSpanned;
    private char[] mChars;

    private static final TextLine[] sCached = new TextLine[3];

    /** A line from the cache, or a new one where the cache is empty. */
    public static TextLine obtain() {
        synchronized (sCached) {
            for (int i = sCached.length; --i >= 0;) {
                if (sCached[i] != null) {
                    TextLine tl = sCached[i];
                    sCached[i] = null;
                    return tl;
                }
            }
        }
        return new TextLine();
    }

    /** Puts the line back into the cache, with what it held of its text let go of; returns null, as Android's. */
    public static TextLine recycle(TextLine tl) {
        tl.mText = null;
        tl.mPaint = null;
        tl.mSpanned = null;
        tl.mChars = null;
        tl.mStart = tl.mLen = tl.mDir = 0;
        tl.mHasTabs = tl.mCharsValid = false;
        synchronized (sCached) {
            for (int i = 0; i < sCached.length; ++i) {
                if (sCached[i] == null) {
                    sCached[i] = tl;
                    break;
                }
            }
        }
        return null;
    }
}
