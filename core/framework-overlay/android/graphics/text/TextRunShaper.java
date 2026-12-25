// Megler: replaces the generated stub of gen-src (each shapeTextRun answered null). Android 12's TextRunShaper: a run of
// text shaped with a paint, as PositionedGlyphs (which says how Megler places the glyphs: a code point each, by the paint's
// advances). Google's Calculator ended on the null as it started (AndroidX shapes a character with a text appearance's font).
package android.graphics.text;

import android.graphics.Paint;
import android.graphics.fonts.Font;

public class TextRunShaper {
    protected TextRunShaper() {}

    public static PositionedGlyphs shapeTextRun(char[] text, int start, int count, int contextStart, int contextCount, float xOffset,
                                                float yOffset, boolean isRtl, Paint paint) {
        if (text == null || paint == null) throw new NullPointerException();
        if (start < 0 || count < 0 || start + count > text.length) throw new IndexOutOfBoundsException();
        return shape(new String(text, start, count), xOffset, yOffset, isRtl, paint);
    }

    public static PositionedGlyphs shapeTextRun(CharSequence text, int start, int count, int contextStart, int contextCount, float xOffset,
                                                float yOffset, boolean isRtl, Paint paint) {
        if (text == null || paint == null) throw new NullPointerException();
        if (start < 0 || count < 0 || start + count > text.length()) throw new IndexOutOfBoundsException();
        return shape(text.subSequence(start, start + count).toString(), xOffset, yOffset, isRtl, paint);
    }

    private static PositionedGlyphs shape(String run, float xOffset, float yOffset, boolean isRtl, Paint paint) {
        int n = run.length();
        float[] widths = new float[n];
        if (n > 0) paint.getTextWidths(run, 0, n, widths);
        int glyphs = run.codePointCount(0, n);
        float[] x = new float[glyphs];
        int[] ids = new int[glyphs];
        float advance = 0f;
        for (int i = 0; i < n; i++) advance += widths[i];
        // Each code point at its start, left to right; a run right to left goes from its right end.
        float at = 0f;
        for (int i = 0, g = 0; i < n; g++) {
            int cp = run.codePointAt(i), units = Character.charCount(cp);
            float w = 0f;
            for (int k = 0; k < units; k++) w += widths[i + k];
            x[g] = xOffset + (isRtl ? advance - at - w : at);
            ids[g] = paint.hasGlyph(new String(Character.toChars(cp))) ? cp : 0;
            at += w;
            i += units;
        }
        Paint.FontMetrics m = paint.getFontMetrics();
        return new PositionedGlyphs(x, ids, new Font(0L), advance, m.ascent, m.descent, xOffset, yOffset);
    }
}
