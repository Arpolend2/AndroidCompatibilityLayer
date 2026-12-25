package megler;

/** android.graphics' natives (core/src/drivers/mg_java_gfx.c). Handles are native pointers. */
public final class Gfx {
    private Gfx() {}
    public static final int CONTROL_BUTTON = 1, CONTROL_SWITCH = 2, CONTROL_RADIO = 3, CONTROL_CHECKBOX = 4,
        CONTROL_PROGRESS = 5, CONTROL_SLIDER = 6, CONTROL_TEXT_FIELD = 7, CONTROL_COMBOBOX = 8, CONTROL_BACKGROUND = 9,
        CONTROL_BUSY = 10, SEMANTIC_BEGIN = 11, SEMANTIC_END = 12,
        CONTROL_REFRESH_TARGET = 13, CONTROL_REFRESH_TARGET_END = 14, CONTROL_PANEL = 16,
        CONTROL_PANEL_HIGHLIGHT = 17, CONTROL_WIDGET_BUSY = 18, CONTROL_WIDGET_PROGRESS = 19,
        CONTROL_WIDGET_PROGRESS_CIRCLE = 20, CONTROL_WEBVIEW = 21;
    public static final int SEMANTIC_PAGE_TITLE = 1, SEMANTIC_SECTION_TITLE = 2,
        SEMANTIC_BUTTON_TEXT = 3, SEMANTIC_EDIT_TEXT = 4, SEMANTIC_TOP_PANEL = 5,
        SEMANTIC_BOTTOM_PANEL = 6, SEMANTIC_PANEL_ICON = 7, SEMANTIC_PANEL_ICON_ACTIVE = 8,
        SEMANTIC_PANEL_TEXT = 9, SEMANTIC_PANEL_RIPPLE = 10, SEMANTIC_PANEL_PAGE_TITLE = 11;
    public static final int CONTROL_ENABLED = 1, CONTROL_ACTIVE = 2, CONTROL_CHECKED = 4, CONTROL_RTL = 8,
        CONTROL_FALLBACK_COLOR = 16, CONTROL_FALLBACK_SHAPE = 32, CONTROL_FALLBACK_UNDERLINE = 64,
        CONTROL_FALLBACK_SCENE = 128;
    public static native long bmNew(int w, int h);
    /** A screen-only bitmap handle backed by the native scene, or 0 when unavailable. */
    public static native long bmNewScene(int w, int h);
    public static native void bmFree(long bm);
    public static native void bmErase(long bm, int argb);
    /** The memory itself, never through a canvas of it (the WebView's bitmap, which Chromium draws into directly). */
    public static native void bmEraseMemory(long bm, int argb);
    public static native int bmGetPixel(long bm, int x, int y);
    public static native void bmSetPixel(long bm, int x, int y, int argb);
    public static native void bmPixels(long bm, int[] px, int offset, int stride, int x, int y, int w, int h, boolean set);
    public static native void bmRaw(long bm, long address, boolean set);
    /** Every pixel's alpha 255, its colours as they are: a frame an opaque TextureView shows. */
    public static native void bmOpaque(long bm);
    public static native long bmAddress(long bm);
    public static native long bmDecode(byte[] data, int offset, int length, int sample, int[] outWH, boolean boundsOnly);
    public static native byte[] bmCompress(long bm, int format, int quality);
    public static native long bmCopy(long bm, int x, int y, int w, int h, float[] matrix, boolean filter);

    public static native long cvNew(long bm);
    public static native void cvFree(long cv);
    public static native int cvSave(long cv);
    public static native int cvSaveLayer(long cv, float l, float t, float r, float b, int alpha);
    public static native int cvSaveLayerMode(long cv, float l, float t, float r, float b, int alpha, int mode);
    public static native void cvRestore(long cv);
    public static native void cvRestoreTo(long cv, int count);
    public static native int cvSaveCount(long cv);
    public static native void cvMatrix(long cv, float[] affine, boolean set);
    public static native void cvGetMatrix(long cv, float[] affine);
    public static native boolean cvClipRect(long cv, float l, float t, float r, float b, int op);
    public static native boolean cvClipPath(long cv, float[] path, int n, int fill, int op);
    public static native boolean cvClipBounds(long cv, int[] out);
    public static native void cvDrawColor(long cv, int color, int mode);
    public static native boolean cvNativeControl(long cv, int kind, float left, float top, float width, float height,
                                                  float value, float secondary, int flags, int color);
    public static native boolean cvBeginNativeFallback(long cv, int kind, float left, float top, float width, float height,
                                                        float value, float secondary, int flags, int color);
    public static native void cvEndNativeFallback(long cv);
    public static native void cvDrawRect(long cv, float l, float t, float r, float b, int[] paint, long shader);
    public static native void cvDrawRRect(long cv, float l, float t, float r, float b, float rx, float ry, int[] paint, long shader);
    public static native void cvDrawOval(long cv, float l, float t, float r, float b, int[] paint, long shader);
    public static native void cvDrawArc(long cv, float l, float t, float r, float b, float start, float sweep, boolean center, int[] paint, long shader);
    public static native void cvDrawPath(long cv, float[] path, int n, int fill, int[] paint, long shader);
    public static native void cvDrawLines(long cv, float[] pts, int offset, int count, int[] paint, long shader, boolean points);
    public static native void cvDrawBitmap(long cv, long bm, float sl, float st, float sr, float sb, float dl, float dt, float dr, float db, int[] paint);
    public static native void cvDrawBitmapM(long cv, long bm, float[] affine, int[] paint);
    public static native void cvDrawText(long cv, String s, int start, int end, float x, float y, int[] paint, long typeface, long shader);

    public static native float txMeasure(String s, int start, int end, int[] paint, long typeface);
    public static native float txMetrics(int[] paint, long typeface, float[] out);
    public static native void txBounds(String s, int start, int end, int[] paint, long typeface, int[] out);
    public static native int txBreak(String s, int start, int end, float maxWidth, int[] paint, long typeface, boolean words);
    public static native void txWidths(String s, int start, int end, int[] paint, long typeface, float[] out);
    /** The outlines of the run's glyphs where cvDrawText would put it, as Path's own stream (verbs 0 move, 1 line, 2 quad, 3 cubic,
        4 close); null when the shell has none to give. */
    public static native float[] txPath(String s, int start, int end, float x, float y, int[] paint, long typeface);

    public static native long tfCreate(String family, int style);
    public static native long tfDefault();
    public static native long tfDerive(long tf, int style, int weight);
    public static native long tfFromData(byte[] data);
    /** A face from a font file by its path, through a view of it; 0 where it cannot be read or is no font (mg_java_gfx.c). */
    public static native long tfFromFile(String path);
    public static native int tfWeight(long tf);

    public static native long shLinear(float x0, float y0, float x1, float y1, int[] colors, float[] pos, int tile);
    public static native long shRadial(float cx, float cy, float r, int[] colors, float[] pos, int tile);
    public static native long shSweep(float cx, float cy, int[] colors, float[] pos);
    public static native long shBitmap(long bm, int tile);
    public static native void shMatrix(long sh, float[] affine);
    public static native void shFree(long sh);
    /* android.graphics.RuntimeShader's program, run here (core/src/drivers/mg_agsl.c): a handle, 0 where it is not understood */
    public static native long rsNew(String sksl);
    public static native void rsFree(long rs);
    public static native int rsKind(long rs, String name);
    public static native boolean rsFloats(long rs, String name, float[] values);
    public static native boolean rsInts(long rs, String name, int[] values);
    public static native boolean rsColor(long rs, String name, int argb);
    public static native boolean rsChildBitmap(long rs, String name, long bm, int tileX, int tileY, boolean filter, float[] inverse);
    public static native boolean rsChildShader(long rs, String name, long child, float[] inverse);
    public static native long rsSerial(long rs);
    public static native boolean rsRender(long rs, long bm, float[] affine);

    public static native void pathBounds(float[] path, int n, float[] out);
    /** The path as it is drawn: verbs 0 move, 1 line, 2 quad, 3 cubic, 4 close, each with its coordinates after it. */
    public static native float[] pathSegments(float[] path, int n);
    public static native boolean pathContains(float[] path, int n, int fill, float x, float y);
    public static native float pathLength(float[] path, int n, float[] out);

    /** The window's views, drawn: Megler's render thread puts them on screen over the app's GL. 0: nothing to show. */
    public static native void present(long bm);
}
