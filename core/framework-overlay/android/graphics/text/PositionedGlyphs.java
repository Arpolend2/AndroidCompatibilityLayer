// Megler: replaces the generated stub of gen-src (signatures alone, every glyph count 0). A run of text shaped by
// TextRunShaper (Android 12): where each glyph is drawn, its id and its font, the run's advance, ascent and descent.
//
// Why. TextRunShaper.shapeTextRun answered null, and Google's Calculator ended as it started: AndroidX, setting a text
// appearance's font, shapes a character with it and asks the glyphs' count ("glyphCount() on a null object reference",
// 0.1.0.783, HP Elite x3).
//
// Megler shapes no runs of its own: a glyph is a code point, placed by the paint's advances (Paint.getTextWidths, the
// shell's DirectWrite measure), its id the code point where the paint's face has it (0 where it has none, as a font's
// missing glyph), its font the paint's face as an android.graphics.fonts.Font.
package android.graphics.text;

import android.graphics.fonts.Font;

public final class PositionedGlyphs {
    public static final float NO_OVERRIDE = Float.MIN_VALUE;

    private final float[] mX;
    private final int[] mIds;
    private final Font mFont;
    private final float mAdvance, mAscent, mDescent, mOffsetX, mOffsetY;

    PositionedGlyphs(float[] x, int[] ids, Font font, float advance, float ascent, float descent, float offsetX, float offsetY) {
        mX = x;
        mIds = ids;
        mFont = font;
        mAdvance = advance;
        mAscent = ascent;
        mDescent = descent;
        mOffsetX = offsetX;
        mOffsetY = offsetY;
    }

    /** The platform's own constructor (hidden): an empty run. */
    public PositionedGlyphs(long layoutPtr, float xOffset, float yOffset) {
        this(new float[0], new int[0], null, 0f, 0f, 0f, xOffset, yOffset);
    }

    public int glyphCount() { return mIds.length; }
    public float getAdvance() { return mAdvance; }
    public float getAscent() { return mAscent; }
    public float getDescent() { return mDescent; }
    public float getOffsetX() { return mOffsetX; }
    public float getOffsetY() { return mOffsetY; }
    public float getGlyphX(int index) { check(index); return mX[index]; }
    public float getGlyphY(int index) { check(index); return mOffsetY; }
    public int getGlyphId(int index) { check(index); return mIds[index]; }
    public Font getFont(int index) { check(index); return mFont; }
    public boolean getFakeBold(int index) { check(index); return false; }
    public boolean getFakeItalic(int index) { check(index); return false; }
    public float getWeightOverride(int index) { check(index); return NO_OVERRIDE; }
    public float getItalicOverride(int index) { check(index); return NO_OVERRIDE; }

    private void check(int index) {
        if (index < 0 || index >= mIds.length) throw new IllegalArgumentException("invalid glyph index: " + index);
    }
}
