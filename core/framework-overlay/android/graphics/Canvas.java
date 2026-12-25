// Overlay of core/framework/src/android/graphics/Canvas.java (tools/build-framework.sh).
// It reports color preservation and says, with the flag trace-readbacks, who made a canvas on a large bitmap or drew one
// (Bitmap.meglerTraceRead): the core reads back what other canvases drew there first (bm_settle); and with the flag
// trace-colors, who fills with a translucent colour or with opaque black (meglerTraceColor); with the flag trace-text, who
// is told by getClipBounds that nothing is left of the clip (meglerTraceNoClip); and in drawColor(long,
// BlendMode), which draws, where the original's was a signature alone; and in drawMesh, which Android 14 has and the
// original lacked (it draws nothing and says so); and in drawing an ALPHA_8 bitmap as a mask in the paint's colour
// (meglerMaskPaint).
package android.graphics;

/** Drawing into a Bitmap through megler.Gfx. The view system draws the window through one of these each frame. */
public class Canvas {
    static {
        int accent = megler.Native.accentColor();
        megler.Gfx.auroraSeed(accent != 0 ? accent | 0xFF000000 : 0xFF1B6EF3);
    }

    public static final int ALL_SAVE_FLAG = 0x1F, MATRIX_SAVE_FLAG = 1, CLIP_SAVE_FLAG = 2, HAS_ALPHA_LAYER_SAVE_FLAG = 4, FULL_COLOR_LAYER_SAVE_FLAG = 8,
        CLIP_TO_LAYER_SAVE_FLAG = 16;
    public enum EdgeType { BW, AA }
    public enum VertexMode { TRIANGLES, TRIANGLE_STRIP, TRIANGLE_FAN }

    private long mNative;
    private Bitmap mBitmap;
    private int mDensity = Bitmap.DENSITY_NONE;
    private final float[] mAff = new float[6];
    private final int[] mClip = new int[4];
    private static final Paint sBitmapPaint = null;

    public Canvas() {}
    public Canvas(Bitmap b) { attachBitmap(b); }
    public long meglerNative() { return mNative; }
    public boolean drawAuroraNativeControl(int kind, float left, float top, float width, float height,
                                            float value, float secondary, int flags, int color) {
        return mNative != 0
                && (kind == megler.Gfx.CONTROL_WEBVIEW ? isHardwareAccelerated() : megler.NativeUi.enabled())
                && megler.Gfx.cvNativeControl(mNative, kind, left, top, width, height,
                                              value, secondary, flags, color);
    }
    public boolean beginAuroraNativeFallback(int kind, float left, float top, float width, float height,
                                              float value, float secondary, int flags, int color) {
        return mNative != 0 && megler.NativeUi.enabled() && megler.Gfx.cvBeginNativeFallback(mNative, kind, left, top, width, height,
                                                                 value, secondary, flags, color);
    }
    public void endAuroraNativeFallback() {
        if (mNative != 0) megler.Gfx.cvEndNativeFallback(mNative);
    }

    public void setBitmap(Bitmap b) { attachBitmap(b); }
    private void attachBitmap(Bitmap b) {
        if (mNative != 0) { megler.Gfx.cvFree(mNative); mNative = 0; }
        mBitmap = b;
        if (b != null) {
            if (!b.isMutable() && false) throw new IllegalStateException("Immutable bitmap passed to Canvas constructor");
            Bitmap.meglerTraceRead(b, "a Canvas on it");
            mNative = megler.Gfx.cvNew(b.meglerNative());
            mDensity = b.getDensity();
        }
    }
    /** Megler: done with this canvas (its native state is freed; the bitmap is kept). */
    public void meglerRelease() { attachBitmap(null); }
    @Override protected void finalize() throws Throwable { if (mNative != 0) megler.Gfx.cvFree(mNative); mNative = 0; super.finalize(); }

    public boolean isHardwareAccelerated() { return false; }
    public boolean isOpaque() { return false; }
    public int getWidth() { return mBitmap == null ? 0 : mBitmap.getWidth(); }
    public int getHeight() { return mBitmap == null ? 0 : mBitmap.getHeight(); }
    public int getDensity() { return mDensity; }
    public void setDensity(int d) { mDensity = d; }
    public void setScreenDensity(int d) {}
    public int getMaximumBitmapWidth() { return 16384; }
    public int getMaximumBitmapHeight() { return 16384; }
    public void enableZ() {}
    public void disableZ() {}
    public DrawFilter getDrawFilter() { return null; }
    public void setDrawFilter(DrawFilter f) {}

    private void touched() { if (mBitmap != null) mBitmap.meglerTouched(); }

    // ---- state
    public int save() { return mNative == 0 ? 1 : megler.Gfx.cvSave(mNative); }
    public int save(int flags) { return save(); }
    public int saveLayer(RectF b, Paint p, int flags) { return saveLayer(b, p); }
    public int saveLayer(RectF b, Paint p) { return b == null ? saveLayer(0, 0, 0, 0, p) : saveLayer(b.left, b.top, b.right, b.bottom, p); }
    /* the layer is composited with the paint's alpha and blend mode (Lottie's mattes and masks restore with DST_IN / DST_OUT) */
    public int saveLayer(float l, float t, float r, float b, Paint p, int flags) {
        if (mNative == 0) return 1;
        return megler.Gfx.cvSaveLayerMode(mNative, l, t, r, b, p == null ? 255 : p.getAlpha(), p == null ? 3 : p.meglerXfer());
    }
    public int saveLayer(float l, float t, float r, float b, Paint p) { return saveLayer(l, t, r, b, p, ALL_SAVE_FLAG); }
    public int saveLayerAlpha(RectF b, int alpha, int flags) { return saveLayerAlpha(b, alpha); }
    public int saveLayerAlpha(RectF b, int alpha) { return b == null ? saveLayerAlpha(0, 0, 0, 0, alpha) : saveLayerAlpha(b.left, b.top, b.right, b.bottom, alpha); }
    public int saveLayerAlpha(float l, float t, float r, float b, int alpha, int flags) { return saveLayerAlpha(l, t, r, b, alpha); }
    public int saveLayerAlpha(float l, float t, float r, float b, int alpha) { return mNative == 0 ? 1 : megler.Gfx.cvSaveLayer(mNative, l, t, r, b, Math.max(0, Math.min(255, alpha))); }
    public void restore() { if (mNative != 0) megler.Gfx.cvRestore(mNative); }
    public int getSaveCount() { return mNative == 0 ? 1 : megler.Gfx.cvSaveCount(mNative); }
    public void restoreToCount(int n) { if (mNative != 0) megler.Gfx.cvRestoreTo(mNative, Math.max(1, n)); }

    // ---- matrix
    private void concat6(float a, float b, float c, float d, float e, float f) {
        if (mNative == 0) return;
        mAff[0] = a; mAff[1] = b; mAff[2] = c; mAff[3] = d; mAff[4] = e; mAff[5] = f;
        megler.Gfx.cvMatrix(mNative, mAff, false);
    }
    public void translate(float dx, float dy) { if (dx != 0 || dy != 0) concat6(1, 0, dx, 0, 1, dy); }
    public void scale(float sx, float sy) { if (sx != 1 || sy != 1) concat6(sx, 0, 0, 0, sy, 0); }
    public final void scale(float sx, float sy, float px, float py) { translate(px, py); scale(sx, sy); translate(-px, -py); }
    public void rotate(float deg) { if (deg != 0) { double r = Math.toRadians(deg); float c = (float) Math.cos(r), s = (float) Math.sin(r); concat6(c, -s, 0, s, c, 0); } }
    public final void rotate(float deg, float px, float py) { translate(px, py); rotate(deg); translate(-px, -py); }
    public void skew(float sx, float sy) { concat6(1, sx, 0, sy, 1, 0); }
    public void concat(Matrix m) { if (m != null && !m.isIdentity() && mNative != 0) megler.Gfx.cvMatrix(mNative, m.meglerAffine(), false); }
    public void setMatrix(Matrix m) { if (mNative != 0) megler.Gfx.cvMatrix(mNative, (m == null ? new Matrix() : m).meglerAffine(), true); }
    public void getMatrix(Matrix m) {
        if (mNative == 0) { m.reset(); return; }
        megler.Gfx.cvGetMatrix(mNative, mAff);
        m.setValues(new float[] { mAff[0], mAff[1], mAff[2], mAff[3], mAff[4], mAff[5], 0, 0, 1 });
    }
    public final Matrix getMatrix() { Matrix m = new Matrix(); getMatrix(m); return m; }

    // ---- clip
    public boolean clipRect(float l, float t, float r, float b) { return mNative == 0 || megler.Gfx.cvClipRect(mNative, l, t, r, b, 1); }
    public boolean clipRect(int l, int t, int r, int b) { return clipRect((float) l, t, r, b); }
    public boolean clipRect(RectF r) { return clipRect(r.left, r.top, r.right, r.bottom); }
    public boolean clipRect(Rect r) { return clipRect((float) r.left, r.top, r.right, r.bottom); }
    public boolean clipRect(RectF r, Region.Op op) { return op == Region.Op.DIFFERENCE ? clipOutRect(r) : clipRect(r); }
    public boolean clipRect(Rect r, Region.Op op) { return op == Region.Op.DIFFERENCE ? clipOutRect(r) : clipRect(r); }
    public boolean clipRect(float l, float t, float r, float b, Region.Op op) { return op == Region.Op.DIFFERENCE ? clipOutRect(l, t, r, b) : clipRect(l, t, r, b); }
    public boolean clipOutRect(float l, float t, float r, float b) { return mNative == 0 || megler.Gfx.cvClipRect(mNative, l, t, r, b, 0); }
    public boolean clipOutRect(int l, int t, int r, int b) { return clipOutRect((float) l, t, r, b); }
    public boolean clipOutRect(RectF r) { return clipOutRect(r.left, r.top, r.right, r.bottom); }
    public boolean clipOutRect(Rect r) { return clipOutRect((float) r.left, r.top, r.right, r.bottom); }
    public boolean clipPath(Path p) { return mNative == 0 || megler.Gfx.cvClipPath(mNative, p.ops, p.n, p.meglerFill(), 1); }
    public boolean clipPath(Path p, Region.Op op) { return op == Region.Op.DIFFERENCE ? clipOutPath(p) : clipPath(p); }
    public boolean clipOutPath(Path p) { return mNative == 0 || megler.Gfx.cvClipPath(mNative, p.ops, p.n, p.meglerFill(), 0); }
    public boolean getClipBounds(Rect r) {
        boolean ok = mNative != 0 && megler.Gfx.cvClipBounds(mNative, mClip);
        if (r != null) r.set(mClip[0], mClip[1], mClip[2], mClip[3]);
        if (!ok) meglerTraceNoClip();
        return ok;
    }
    /*
     * trace-text (LocalState\flags): who was told the clip has nothing left in it -- each caller once, forty at most, with its
     * stack, in the log (MeglerText). Compose draws a paragraph only where getClipBounds says there is a clip (its TextLayout's
     * paint), and the core's own half of the flag (mg_java_gfx.c, trace_text) says what reached the shell.
     */
    private static volatile Boolean sTraceText;
    private static final java.util.HashSet<String> sNoClipTraced = new java.util.HashSet<>();
    private void meglerTraceNoClip() {
        Boolean on = sTraceText;
        if (on == null) { on = megler.Native.flag("trace-text"); sTraceText = on; }
        if (!on) return;
        Throwable t = new Throwable("getClipBounds: nothing left of the clip, on " + getClass().getName() + (mNative == 0 ? " without a canvas of the core's" : ""));
        StackTraceElement[] st = t.getStackTrace();
        String key = st.length > 2 ? st[2].toString() : "";
        synchronized (sNoClipTraced) { if (sNoClipTraced.size() >= 40 || !sNoClipTraced.add(key)) return; }
        android.util.Log.i("MeglerText", t.getMessage(), t);
    }
    public final Rect getClipBounds() { Rect r = new Rect(); getClipBounds(r); return r; }
    public boolean quickReject(RectF r, EdgeType t) { return quickReject(r.left, r.top, r.right, r.bottom); }
    public boolean quickReject(RectF r) { return quickReject(r.left, r.top, r.right, r.bottom); }
    public boolean quickReject(Path p, EdgeType t) { return false; }
    public boolean quickReject(Path p) { return false; }
    public boolean quickReject(float l, float t, float r, float b, EdgeType e) { return quickReject(l, t, r, b); }
    public boolean quickReject(float l, float t, float r, float b) {
        // only when the matrix is a translation and scale: the clip bounds are in the current coordinates
        if (mNative == 0 || !megler.Gfx.cvClipBounds(mNative, mClip)) return true;
        return r <= mClip[0] || l >= mClip[2] || b <= mClip[1] || t >= mClip[3];
    }

    /*
     * trace-colors (LocalState\flags): who fills with a translucent colour, or with opaque black -- each caller and colour
     * once, sixty at most, with its stack, in the log (MeglerColors); a paint with a shader is left out. YouTube's buttons
     * under a video are black in its light theme, where their colour is 5% black (#0d000000).
     */
    private static volatile Boolean sTraceColors;
    private static final java.util.HashSet<String> sColorsTraced = new java.util.HashSet<>();
    private static void meglerTraceColor(int color, Paint p, String what) {
        Boolean on = sTraceColors;
        if (on == null) { on = megler.Native.flag("trace-colors"); sTraceColors = on; }
        if (!on || (p != null && p.getShader() != null)) return;
        int a = color >>> 24;
        if (a == 0 || (a == 255 && (color & 0xFFFFFF) != 0)) return;
        Throwable t = new Throwable(what + " #" + Integer.toHexString(color) + (p != null && p.getColorFilter() != null ? " filtered" : ""));
        StackTraceElement[] st = t.getStackTrace();
        String key = Integer.toHexString(color) + (st.length > 2 ? st[2].toString() : "");
        synchronized (sColorsTraced) { if (sColorsTraced.size() >= 60 || !sColorsTraced.add(key)) return; }
        android.util.Log.i("MeglerColors", t.getMessage(), t);
    }
    // ---- drawing
    public void drawColor(int c) { meglerTraceColor(c, null, "drawColor"); if (mNative != 0) { megler.Gfx.cvDrawColor(mNative, c, 3); touched(); } }
    public void drawColor(long c) { drawColor(Color.toArgb(c)); }
    public void drawColor(int c, PorterDuff.Mode m) { if (mNative != 0) { megler.Gfx.cvDrawColor(mNative, c, m.nativeInt); touched(); } }
    public void drawColor(int c, BlendMode m) { if (mNative != 0) { megler.Gfx.cvDrawColor(mNative, c, m.n); touched(); } }
    /* (Generated as a signature that drew nothing, here and in BaseRecordingCanvas: a long colour of any space, by the int it is in sRGB.) */
    public void drawColor(long c, BlendMode m) { drawColor(Color.toArgb(c), m); }
    public void drawRGB(int r, int g, int b) { drawColor(Color.rgb(r, g, b)); }
    public void drawARGB(int a, int r, int g, int b) { drawColor(Color.argb(a, r, g, b)); }
    public void drawPaint(Paint p) {
        meglerTraceColor(p.getColor(), p, "drawPaint");
        if (mNative == 0) return;
        megler.Gfx.cvClipBounds(mNative, mClip);
        megler.Gfx.cvDrawRect(mNative, mClip[0], mClip[1], mClip[2], mClip[3], p.mP, p.meglerShader(this, mClip[0], mClip[1], mClip[2], mClip[3]));
        touched();
    }
    public void drawRect(float l, float t, float r, float b, Paint p) { meglerTraceColor(p.getColor(), p, "drawRect"); if (mNative != 0) { megler.Gfx.cvDrawRect(mNative, l, t, r, b, p.mP, p.meglerShader(this, l, t, r, b)); touched(); } }
    public void drawRect(RectF r, Paint p) { drawRect(r.left, r.top, r.right, r.bottom, p); }
    public void drawRect(Rect r, Paint p) { drawRect(r.left, r.top, r.right, r.bottom, p); }
    public void drawRoundRect(float l, float t, float r, float b, float rx, float ry, Paint p) { meglerTraceColor(p.getColor(), p, "drawRoundRect"); if (mNative != 0) { megler.Gfx.cvDrawRRect(mNative, l, t, r, b, rx, ry, p.mP, p.meglerShader(this, l, t, r, b)); touched(); } }
    public void drawRoundRect(RectF r, float rx, float ry, Paint p) { drawRoundRect(r.left, r.top, r.right, r.bottom, rx, ry, p); }
    public void drawDoubleRoundRect(RectF outer, float orx, float ory, RectF inner, float irx, float iry, Paint p) {
        Path path = new Path();
        path.addRoundRect(outer, orx, ory, Path.Direction.CW);
        path.addRoundRect(inner, irx, iry, Path.Direction.CCW);
        path.setFillType(Path.FillType.EVEN_ODD);
        drawPath(path, p);
    }
    public void drawOval(float l, float t, float r, float b, Paint p) { meglerTraceColor(p.getColor(), p, "drawOval"); if (mNative != 0) { megler.Gfx.cvDrawOval(mNative, l, t, r, b, p.mP, p.meglerShader(this, l, t, r, b)); touched(); } }
    public void drawOval(RectF r, Paint p) { drawOval(r.left, r.top, r.right, r.bottom, p); }
    public void drawCircle(float cx, float cy, float radius, Paint p) { drawOval(cx - radius, cy - radius, cx + radius, cy + radius, p); }
    public void drawArc(float l, float t, float r, float b, float start, float sweep, boolean useCenter, Paint p) {
        if (mNative != 0) { megler.Gfx.cvDrawArc(mNative, l, t, r, b, start, sweep, useCenter, p.mP, p.meglerShader(this, l, t, r, b)); touched(); }
    }
    public void drawArc(RectF o, float start, float sweep, boolean useCenter, Paint p) { drawArc(o.left, o.top, o.right, o.bottom, start, sweep, useCenter, p); }
    public void drawPath(Path path, Paint p) { meglerTraceColor(p.getColor(), p, "drawPath"); if (mNative != 0 && path.n > 0) { megler.Gfx.cvDrawPath(mNative, path.ops, path.n, path.meglerFill(), p.mP, meglerShaderOver(p, path)); touched(); } }
    /* The paint's shader for a path or for lines: a RuntimeShader is run over their bounds (Paint.meglerShader). */
    private long meglerShaderOver(Paint p, Path path) {
        if (!p.meglerShaderWantsBounds()) return p.meglerShader();
        float[] b = new float[4];
        megler.Gfx.pathBounds(path.ops, path.n, b);
        return p.meglerShader(this, b[0], b[1], b[2], b[3]);
    }
    private long meglerShaderOver(Paint p, float[] pts, int offset, int count) {
        if (!p.meglerShaderWantsBounds()) return p.meglerShader();
        float l = Float.MAX_VALUE, t = Float.MAX_VALUE, r = -Float.MAX_VALUE, b = -Float.MAX_VALUE;
        for (int i = offset; i + 1 < offset + count && i + 1 < pts.length; i += 2) {
            l = Math.min(l, pts[i]); r = Math.max(r, pts[i]); t = Math.min(t, pts[i + 1]); b = Math.max(b, pts[i + 1]);
        }
        return l <= r ? p.meglerShader(this, l, t, r, b) : p.meglerShader(this, Float.NaN, Float.NaN, Float.NaN, Float.NaN);
    }
    /* For a RuntimeShader: the clip's bounds in the canvas's coordinates, quietly (false: none known), and the matrix. */
    boolean meglerClipBounds(int[] out) { return mNative != 0 && megler.Gfx.cvClipBounds(mNative, out); }
    boolean meglerMatrix(float[] out) { if (mNative == 0) return false; megler.Gfx.cvGetMatrix(mNative, out); return true; }
    public void drawLine(float x0, float y0, float x1, float y1, Paint p) { drawLines(new float[] { x0, y0, x1, y1 }, 0, 4, p); }
    public void drawLines(float[] pts, int offset, int count, Paint p) { if (mNative != 0) { megler.Gfx.cvDrawLines(mNative, pts, offset, count, p.mP, meglerShaderOver(p, pts, offset, count), false); touched(); } }
    public void drawLines(float[] pts, Paint p) { drawLines(pts, 0, pts.length, p); }
    public void drawPoint(float x, float y, Paint p) { drawPoints(new float[] { x, y }, 0, 2, p); }
    public void drawPoints(float[] pts, int offset, int count, Paint p) { if (mNative != 0) { megler.Gfx.cvDrawLines(mNative, pts, offset, count, p.mP, meglerShaderOver(p, pts, offset, count), true); touched(); } }
    public void drawPoints(float[] pts, Paint p) { drawPoints(pts, 0, pts.length, p); }

    // ---- bitmaps
    private static int[] paintOf(Paint p) { return p == null ? null : p.mP; }
    /*
     * The packet a bitmap is drawn with. An ALPHA_8 bitmap is a mask on Android: Skia draws its alpha in the paint's colour (opaque
     * black for no paint), through the paint's colour filter. Every bitmap here keeps four bytes a pixel and the colours drawn into
     * it, so such a bitmap drew the colours it was drawn with: Instagram Lite and Facebook Lite rasterise their icon font's glyphs
     * into ALPHA_8 bitmaps with a black paint and draw them in the colour of the text, and on a dark theme they were black on black
     * (the bottom bar's and the top bar's icons). A copy of the packet says so to the core (Paint.PF_ALPHA_MASK), which draws the
     * bitmap's alpha in the paint's colour (mg_java_gfx.c, bitmap_paint).
     */
    private int[] mMaskPaint;
    private static final Paint sMaskDefault = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private int[] meglerMaskPaint(Bitmap b, Paint p) {
        if (b.getConfig() != Bitmap.Config.ALPHA_8) return paintOf(p);
        int[] m = mMaskPaint;
        if (m == null) mMaskPaint = m = new int[Paint.P_COUNT];
        System.arraycopy((p == null ? sMaskDefault : p).mP, 0, m, 0, Paint.P_COUNT);
        m[Paint.P_FLAGS] |= Paint.PF_ALPHA_MASK;
        return m;
    }
    public void drawBitmap(Bitmap b, float left, float top, Paint p) {
        if (mNative == 0 || b == null || b.isRecycled()) return;
        Bitmap.meglerTraceRead(b, "drawBitmap");
        float w = b.getWidth(), h = b.getHeight();
        if (mDensity != 0 && b.getDensity() != 0 && mDensity != b.getDensity()) { w = b.getScaledWidth(mDensity); h = b.getScaledHeight(mDensity); }
        megler.Gfx.cvDrawBitmap(mNative, b.meglerNative(), 0, 0, b.getWidth(), b.getHeight(), left, top, left + w, top + h, meglerMaskPaint(b, p));
        touched();
    }
    public void drawBitmap(Bitmap b, Rect src, RectF dst, Paint p) {
        if (mNative == 0 || b == null || b.isRecycled()) return;
        Bitmap.meglerTraceRead(b, "drawBitmap");
        float sl = 0, st = 0, sr = b.getWidth(), sb = b.getHeight();
        if (src != null) { sl = src.left; st = src.top; sr = src.right; sb = src.bottom; }
        megler.Gfx.cvDrawBitmap(mNative, b.meglerNative(), sl, st, sr, sb, dst.left, dst.top, dst.right, dst.bottom, meglerMaskPaint(b, p));
        touched();
    }
    public void drawBitmap(Bitmap b, Rect src, Rect dst, Paint p) { drawBitmap(b, src, new RectF(dst), p); }
    public void drawBitmap(Bitmap b, Matrix m, Paint p) {
        if (mNative == 0 || b == null || b.isRecycled()) return;
        Bitmap.meglerTraceRead(b, "drawBitmap");
        megler.Gfx.cvDrawBitmapM(mNative, b.meglerNative(), (m == null ? new Matrix() : m).meglerAffine(), meglerMaskPaint(b, p));
        touched();
    }
    public void drawBitmap(int[] colors, int offset, int stride, float x, float y, int w, int h, boolean alpha, Paint p) {
        if (w <= 0 || h <= 0) return;
        Bitmap b = Bitmap.createBitmap(colors, offset, stride, w, h, Bitmap.Config.ARGB_8888);
        drawBitmap(b, x, y, p);
        b.recycle();
    }
    public void drawBitmap(int[] colors, int offset, int stride, int x, int y, int w, int h, boolean alpha, Paint p) { drawBitmap(colors, offset, stride, (float) x, (float) y, w, h, alpha, p); }
    public void drawBitmapMesh(Bitmap b, int mw, int mh, float[] verts, int vo, int[] colors, int co, Paint p) { drawBitmap(b, 0, 0, p); }
    public void drawPicture(Picture pic) { if (pic != null) pic.draw(this); }
    public void drawPicture(Picture pic, RectF dst) { save(); translate(dst.left, dst.top); if (pic.getWidth() > 0 && pic.getHeight() > 0) scale(dst.width() / pic.getWidth(), dst.height() / pic.getHeight()); drawPicture(pic); restore(); }
    public void drawPicture(Picture pic, Rect dst) { drawPicture(pic, new RectF(dst)); }
    public void drawVertices(VertexMode mode, int vc, float[] verts, int vo, float[] tex, int to, int[] colors, int co, short[] idx, int io, int ic, Paint p) {}
    public void drawRenderNode(android.graphics.RenderNode n) { if (n != null) n.meglerDraw(this); }

    // ---- text
    public void drawText(String s, float x, float y, Paint p) { drawText(s, 0, s.length(), x, y, p); }
    public void drawText(String s, int start, int end, float x, float y, Paint p) {
        if (mNative == 0 || s == null || end <= start) return;
        megler.Gfx.cvDrawText(mNative, s, start, end, x, y, p.mP, p.meglerFace(), p.meglerShader(this, Float.NaN, Float.NaN, Float.NaN, Float.NaN));
        touched();
    }
    public void drawText(CharSequence s, int start, int end, float x, float y, Paint p) { drawText(s.toString(), start, end, x, y, p); }
    public void drawText(char[] t, int index, int count, float x, float y, Paint p) { drawText(new String(t, index, count), x, y, p); }
    public void drawTextRun(CharSequence s, int start, int end, int cs, int ce, float x, float y, boolean rtl, Paint p) { drawText(s.toString(), start, end, x, y, p); }
    public void drawTextRun(char[] t, int index, int count, int cs, int cc, float x, float y, boolean rtl, Paint p) { drawText(t, index, count, x, y, p); }
    public void drawTextOnPath(String s, Path path, float h, float v, Paint p) { drawText(s, h, v, p); }
    public void drawTextOnPath(char[] t, int index, int count, Path path, float h, float v, Paint p) { drawText(t, index, count, h, v, p); }
    public void drawPosText(char[] t, int index, int count, float[] pos, Paint p) { for (int i = 0; i < count; i++) drawText(t, index + i, 1, pos[2 * i], pos[2 * i + 1], p); }
    public void drawPosText(String s, float[] pos, Paint p) { drawPosText(s.toCharArray(), 0, s.length(), pos, p); }
    public void drawGlyphs(int[] ids, int io, float[] pos, int po, int n, android.graphics.fonts.Font font, Paint p) {}
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public Canvas(long p0) { this(); }
    public static void freeCaches() {}
    public static void freeTextLayoutCaches() {}
    public void clipOutShader(android.graphics.Shader p0) {}
    public boolean clipRectUnion(android.graphics.Rect p0) { return false; }
    public boolean clipRegion(android.graphics.Region p0) { return false; }
    public boolean clipRegion(android.graphics.Region p0, android.graphics.Region.Op p1) { return false; }
    public void clipShader(android.graphics.Shader p0) {}
    public void concat(android.graphics.Matrix44 p0) {}
    public void drawDoubleRoundRect(android.graphics.RectF p0, float[] p1, android.graphics.RectF p2, float[] p3, android.graphics.Paint p4) {}
    /* Android 14's custom mesh, drawn by its AGSL program, which is not run here (as a RuntimeShader's): nothing is drawn, and
       the log says so once. Cobo called it through Canvas and ended on a NoSuchMethodError (issue #63). */
    private static boolean sMeshSaid;
    public void drawMesh(android.graphics.Mesh mesh, android.graphics.BlendMode mode, android.graphics.Paint paint) {
        if (!sMeshSaid) {
            sMeshSaid = true;
            android.util.Log.w("Canvas", "a android.graphics.Mesh is not drawn here (its AGSL program is not run): what it covers is left out (said once)");
        }
    }
    public void drawPatch(android.graphics.NinePatch p0, android.graphics.Rect p1, android.graphics.Paint p2) {}
    public void drawPatch(android.graphics.NinePatch p0, android.graphics.RectF p1, android.graphics.Paint p2) {}
    public void drawRegion(android.graphics.Region p0, android.graphics.Paint p1) {}
    public void drawTextRun(android.graphics.text.MeasuredText p0, int p1, int p2, int p3, int p4, float p5, float p6, boolean p7, android.graphics.Paint p8) {}
    public long getNativeCanvasWrapper() { return 0L; }
    public boolean isHighContrastTextEnabled() { return false; }
    public void release() {}
    public void restoreUnclippedLayer(int p0, android.graphics.Paint p1) {}
    public int saveUnclippedLayer(int p0, int p1, int p2, int p3) { return 0; }
    // ---- end of generated members
}
