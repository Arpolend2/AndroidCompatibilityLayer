package org.megler.droid;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.BitmapShader;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffColorFilter;
import android.graphics.PorterDuffXfermode;
import android.graphics.RadialGradient;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Region;
import android.graphics.Shader;
import android.graphics.SweepGradient;
import android.graphics.Typeface;
import android.os.Build;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.text.BreakIterator;
import java.util.LinkedHashMap;
import java.util.Map;

/**
 * Megler's drawing contract (megler_gfx_host, core/include/megler.h) done by this device's own android.graphics: the
 * native half (jni/droid_gfx.c) calls these from the app's threads, one canvas at a time, several canvases at once.
 * Each canvas of the core is a {@link Surface}: a Bitmap and a Canvas on it.
 *
 * Where the contract and Android differ, the contract is kept here: restore leaves the matrix as it was set (Android's
 * brings back the saved one), a layer's blend is its paint's, a paint arrives as its fields.
 *
 * Android's BlendModes past PorterDuff's (megler.h's 19 COLOR_DODGE to 28 LUMINOSITY: VK's frosted fields and buttons) are
 * the device's own from Android 10 (Paint.setBlendMode). Before it android.graphics has no such mode, so they are done
 * here: what such a call draws is drawn into a bitmap of its own, put on what is under it by the core's formulas
 * (mg_gfx_blend_pixel, blendPixels in droid_gfx.c) and written back through the clip. That needs what is under it in
 * pixels, so there a layer is a bitmap of its own too (Layer) rather than Canvas.saveLayer's, which cannot be read.
 */
final class HostGfx {
    private HostGfx() {}

    /** Whether the BlendModes past PorterDuff's are done here (before Android 10) rather than by the device's Skia. */
    private static final boolean SOFT = Build.VERSION.SDK_INT < 29;

    static boolean advanced(int blend) { return blend >= 19 && blend <= 28; }

    /**
     * A layer done as a bitmap of its own -- every layer before Android 10 (SOFT), and a blurred one always -- as the core's
     * saves nest; a plain save is null in Surface.saves, a layer of Canvas.saveLayer's NATIVE.
     */
    static final class Layer {
        Bitmap bitmap;
        Canvas canvas;
        int ox, oy;                     // where its bitmap lies on the surface's
        int alpha, blend;
        Layer outer;                    // the layer it is drawn in, null for the surface's own bitmap
        boolean blur, clamp;            // blurred as it is put on what is under it (save_layer_blur)
        float sigmaX, sigmaY;           // ... by these standard deviations, in pixels
    }
    private static final Layer NATIVE = new Layer();

    /** A canvas of the core's. */
    static final class Surface {
        final Bitmap bitmap;
        final Canvas base;
        /** Where drawing goes now: the base's, or the innermost layer's (SOFT). */
        Canvas canvas;
        Layer top;
        final java.util.ArrayList<Layer> saves = new java.util.ArrayList<Layer>();
        final Matrix matrix = new Matrix();
        final Matrix placed = new Matrix();
        final float[] values = new float[9];

        Surface(int width, int height) {
            bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
            base = new Canvas(bitmap);
            canvas = base;
        }

        Bitmap target() { return top != null ? top.bitmap : bitmap; }
        int tx() { return top != null ? top.ox : 0; }
        int ty() { return top != null ? top.oy : 0; }

        /** The matrix set, on the canvas drawn into now (a layer's is moved by where its bitmap lies). */
        void place() {
            if (top == null) {
                canvas.setMatrix(matrix);
                return;
            }
            placed.set(matrix);
            placed.postTranslate(-top.ox, -top.oy);
            canvas.setMatrix(placed);
        }
    }

    // ------------------------------------------------- BlendModes (API 29)

    /** Android 10's BlendModes, apart, so that an older Android never loads their classes. */
    @android.annotation.TargetApi(29)
    static final class Api29 {
        private static final android.graphics.BlendMode[] MODES = {
            android.graphics.BlendMode.MULTIPLY, android.graphics.BlendMode.COLOR_DODGE, android.graphics.BlendMode.COLOR_BURN,
            android.graphics.BlendMode.HARD_LIGHT, android.graphics.BlendMode.SOFT_LIGHT, android.graphics.BlendMode.DIFFERENCE,
            android.graphics.BlendMode.EXCLUSION, android.graphics.BlendMode.HUE, android.graphics.BlendMode.SATURATION,
            android.graphics.BlendMode.COLOR, android.graphics.BlendMode.LUMINOSITY,
        };
        static android.graphics.BlendMode of(int blend) { return MODES[blend - 18]; }
        static void blend(Paint p, int blend) { p.setBlendMode(of(blend)); }
        static void filter(Paint p, int color, int blend) { p.setColorFilter(new android.graphics.BlendModeColorFilter(color, of(blend))); }
        static void drawColor(Canvas c, int color, int blend) { c.drawColor(color, of(blend)); }
    }

    // ------------------------------------------------ blending (before 29)

    /** A Gaussian blur of a bitmap's pixels (three box blurs an axis), what lies outside them transparent or, with clamp, its edge (droid_gfx.c). */
    static native void blurPixels(Bitmap bitmap, float sigmaX, float sigmaY, boolean clamp);
    /** S (a bitmap's pixels, times alpha / 255) put on D (dst's at dx, dy) by `mode`, the result written into S (droid_gfx.c). */
    static native void blendPixels(Bitmap src, Bitmap dst, int dx, int dy, int mode, int alpha);
    /** A colour filter of a BlendMode on a bitmap's pixels: the colour put on each by `mode` (droid_gfx.c). */
    static native void filterPixels(Bitmap bitmap, int color, int mode);

    /** Bitmaps for layers and for what one call draws, kept for the next of the same size. */
    private static final java.util.ArrayList<Bitmap> POOL = new java.util.ArrayList<Bitmap>();

    static Bitmap obtain(int w, int h) {
        synchronized (POOL) {
            for (int i = POOL.size() - 1; i >= 0; i--) {
                Bitmap b = POOL.get(i);
                if (b.getWidth() == w && b.getHeight() == h) {
                    POOL.remove(i);
                    b.eraseColor(0);
                    return b;
                }
            }
        }
        return Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
    }

    static void release(Bitmap b) {
        if (b == null) return;
        synchronized (POOL) {
            POOL.add(b);
            while (POOL.size() > 8) POOL.remove(0).recycle();
        }
    }

    private static final Paint COPY = new Paint();
    static {
        COPY.setXfermode(new PorterDuffXfermode(PorterDuff.Mode.SRC));
        COPY.setFilterBitmap(false);
    }

    /** The clip's box on the bitmap drawn into now, in its pixels. */
    private static boolean clipBox(Surface s, Rect out) {
        s.canvas.save();
        s.canvas.setMatrix(null);
        boolean any = s.canvas.getClipBounds(out);
        s.canvas.restore();
        return any && !out.isEmpty();
    }

    /** What one call draws, drawn again into a bitmap of its own. */
    interface Draw {
        void on(Canvas c, Paint p);
    }

    /**
     * A drawing call whose blend or colour filter is a BlendMode this Android lacks: drawn with neither into a bitmap of the
     * box it can touch (`local`, in the matrix of now, or the whole clip), filtered and blended here, and written back
     * through the clip -- what is outside the shape comes out as it was.
     */
    private static void soft(Surface s, RectF local, float outset, Paint p, int blend, int filterMode, int filterColor, Draw draw) {
        Rect box = IRECTS.get();
        if (!clipBox(s, box)) return;
        if (local != null) {
            RectF r = RECTS2.get();
            r.set(local);
            r.inset(-outset, -outset);
            s.canvas.getMatrix(TMP.get());
            TMP.get().mapRect(r);
            Rect shape = new Rect((int) Math.floor(r.left) - 1, (int) Math.floor(r.top) - 1, (int) Math.ceil(r.right) + 1, (int) Math.ceil(r.bottom) + 1);
            if (!box.intersect(shape)) return;
        }
        Bitmap out = obtain(box.width(), box.height());
        Canvas c = new Canvas(out);
        Matrix m = TMP.get();
        s.canvas.getMatrix(m);
        m.postTranslate(-box.left, -box.top);
        c.setMatrix(m);
        boolean filterHere = advanced(filterMode);
        if (filterHere) p.setColorFilter(null);
        if (advanced(blend)) p.setXfermode(null);
        draw.on(c, p);
        if (filterHere) filterPixels(out, filterColor, filterMode);
        s.canvas.save();
        s.canvas.setMatrix(null);
        if (advanced(blend)) {
            blendPixels(out, s.target(), box.left, box.top, blend, 255);
            s.canvas.drawBitmap(out, box.left, box.top, COPY);
        } else {
            Paint q = PLAIN.get();
            q.reset();
            if (blend != 3) q.setXfermode(XFERMODES[blend >= 0 && blend < XFERMODES.length ? blend : 3]);
            s.canvas.drawBitmap(out, box.left, box.top, q);
        }
        s.canvas.restore();
        release(out);
    }

    private static final ThreadLocal<RectF> RECTS2 = new ThreadLocal<RectF>() {
        @Override protected RectF initialValue() { return new RectF(); }
    };
    private static final ThreadLocal<Matrix> TMP = new ThreadLocal<Matrix>() {
        @Override protected Matrix initialValue() { return new Matrix(); }
    };

    // ------------------------------------------------------------ paints

    /** Android's PorterDuff modes by Megler's numbers (MEGLER_GFX_BLEND_*): 13 MODULATE is PorterDuff's MULTIPLY, 18
     *  (BlendMode.MULTIPLY, which keeps more of the alpha) has no mode before Android 10 and is drawn as 13. */
    private static final PorterDuff.Mode[] MODES = {
        PorterDuff.Mode.CLEAR, PorterDuff.Mode.SRC, PorterDuff.Mode.DST, PorterDuff.Mode.SRC_OVER, PorterDuff.Mode.DST_OVER,
        PorterDuff.Mode.SRC_IN, PorterDuff.Mode.DST_IN, PorterDuff.Mode.SRC_OUT, PorterDuff.Mode.DST_OUT, PorterDuff.Mode.SRC_ATOP,
        PorterDuff.Mode.DST_ATOP, PorterDuff.Mode.XOR, PorterDuff.Mode.ADD, PorterDuff.Mode.MULTIPLY, PorterDuff.Mode.SCREEN,
        PorterDuff.Mode.OVERLAY, PorterDuff.Mode.DARKEN, PorterDuff.Mode.LIGHTEN, PorterDuff.Mode.MULTIPLY,
    };
    private static final PorterDuffXfermode[] XFERMODES = new PorterDuffXfermode[MODES.length];
    static {
        for (int i = 0; i < MODES.length; i++) XFERMODES[i] = new PorterDuffXfermode(MODES[i]);
    }

    private static PorterDuff.Mode mode(int blend) {
        return blend >= 0 && blend < MODES.length ? MODES[blend] : PorterDuff.Mode.SRC_OVER;
    }

    /** Colour filters are few (an app tints its icons with a handful of colours): kept, most recent last. */
    private static final Map<Long, PorterDuffColorFilter> FILTERS = new LinkedHashMap<Long, PorterDuffColorFilter>(64, 0.75f, true) {
        @Override protected boolean removeEldestEntry(Map.Entry<Long, PorterDuffColorFilter> e) { return size() > 256; }
    };

    private static PorterDuffColorFilter filter(int color, int blend) {
        Long key = ((long) blend << 32) | (color & 0xffffffffL);
        synchronized (FILTERS) {
            PorterDuffColorFilter f = FILTERS.get(key);
            if (f == null) {
                f = new PorterDuffColorFilter(color, mode(blend));
                FILTERS.put(key, f);
            }
            return f;
        }
    }

    private static final ThreadLocal<Paint> PAINTS = new ThreadLocal<Paint>() {
        @Override protected Paint initialValue() { return new Paint(); }
    };
    private static final ThreadLocal<Paint> PLAIN = new ThreadLocal<Paint>() {
        @Override protected Paint initialValue() { return new Paint(); }
    };

    private static final Paint.Cap[] CAPS = { Paint.Cap.BUTT, Paint.Cap.ROUND, Paint.Cap.SQUARE };
    private static final Paint.Join[] JOINS = { Paint.Join.MITER, Paint.Join.ROUND, Paint.Join.BEVEL };
    private static final Paint.Align[] ALIGNS = { Paint.Align.LEFT, Paint.Align.CENTER, Paint.Align.RIGHT };
    private static final Paint.Style[] STYLES = { Paint.Style.FILL, Paint.Style.STROKE, Paint.Style.FILL_AND_STROKE };

    /** This thread's paint, made what megler_gfx_paint says (its fields in droid_gfx.c's PAINT_ARGS order). */
    private static Paint paint(int color, int style, float strokeWidth, int flags, int cap, int join, float miter, float textSize, int align,
                               float scaleX, float skewX, float spacing, int blend, int filterMode, int filterColor, float shadowRadius,
                               float shadowDx, float shadowDy, int shadowColor, Typeface typeface, Shader shader) {
        Paint p = PAINTS.get();
        p.reset();
        p.setColor(color);
        p.setStyle(STYLES[style < 0 || style > 2 ? 0 : style]);
        p.setStrokeWidth(strokeWidth);
        p.setAntiAlias((flags & 1) != 0);
        p.setFilterBitmap((flags & 2) != 0);
        p.setFakeBoldText((flags & 4) != 0);
        p.setStrokeCap(CAPS[cap < 0 || cap > 2 ? 0 : cap]);
        p.setStrokeJoin(JOINS[join < 0 || join > 2 ? 0 : join]);
        p.setStrokeMiter(miter);
        p.setTextSize(textSize);
        p.setTextAlign(ALIGNS[align < 0 || align > 2 ? 0 : align]);
        p.setTextScaleX(scaleX);
        p.setTextSkewX(skewX);
        // (Letter spacing has a setter from Android 5.0; before it the runs are drawn without it.) Set every time, 0 too: Android
        // 5's reset() leaves the native paint's letter spacing as it was (it is not SkPaint's), so a run without spacing was
        // measured and drawn with the last spaced run's on this thread -- VK's titles and chips wider than the width they were
        // measured at, cut off at both sides when centred.
        if (Build.VERSION.SDK_INT >= 21) p.setLetterSpacing(spacing);
        if (blend >= 18 && blend <= 28 && !SOFT) Api29.blend(p, blend);
        else if (blend != 3 && !advanced(blend)) p.setXfermode(XFERMODES[blend >= 0 && blend < XFERMODES.length ? blend : 3]);
        if (advanced(filterMode)) {
            if (!SOFT) Api29.filter(p, filterColor, filterMode);
        } else if (filterMode >= 0) {
            p.setColorFilter(filter(filterColor, filterMode));
        }
        if (shadowRadius > 0) p.setShadowLayer(shadowRadius, shadowDx, shadowDy, shadowColor);
        if (typeface != null) p.setTypeface(typeface);
        if (shader != null) p.setShader(shader);
        // (A shader's colours are multiplied by the paint's alpha alone: its colour's red, green and blue are not used.)
        if (shader != null) p.setColor(color | 0x00ffffff);
        return p;
    }

    // --------------------------------------------------------- canvases

    static Surface canvasNew(int width, int height) {
        try {
            return new Surface(width, height);
        } catch (OutOfMemoryError e) {
            return null;
        }
    }

    static void save(Surface s) {
        s.canvas.save();
        s.saves.add(null);
    }

    @SuppressWarnings("deprecation")
    static void saveLayer(Surface s, boolean bounded, float l, float t, float r, float b, int alpha, int blend) {
        if (!SOFT) {
            Paint p = PLAIN.get();
            p.reset();
            p.setAlpha(alpha);
            if (blend >= 18 && blend <= 28) Api29.blend(p, blend);
            else if (blend != 3) p.setXfermode(XFERMODES[blend >= 0 && blend < XFERMODES.length ? blend : 3]);
            s.canvas.saveLayer(bounded ? new RectF(l, t, r, b) : null, p, Canvas.ALL_SAVE_FLAG);
            s.saves.add(NATIVE);
            return;
        }
        pushLayer(s, bounded, l, t, r, b, alpha, blend);
    }

    /**
     * save_layer_blur: a layer blurred as it is put on what is under it -- a view with RenderEffect.createBlurEffect, VK's
     * soft light over its buttons (without it a sharp white half). A bitmap of its own on every Android: a software canvas
     * has no blur of its own. The radii are Android's, in the matrix's units: a standard deviation of 0.57735 r + 0.5.
     */
    static void saveLayerBlur(Surface s, boolean bounded, float l, float t, float r, float b, int alpha, float radiusX, float radiusY, boolean clamp) {
        // (The matrix's own values: a canvas the core never set one on is identity, its values array still zeros.)
        float[] v = new float[9];
        s.matrix.getValues(v);
        float scaleX = (float) Math.hypot(v[0], v[3]), scaleY = (float) Math.hypot(v[1], v[4]);
        Layer layer = pushLayer(s, bounded, l, t, r, b, alpha, 3);
        layer.blur = radiusX > 0 || radiusY > 0;
        layer.clamp = clamp;
        layer.sigmaX = radiusX > 0 ? (0.57735f * radiusX + 0.5f) * scaleX : 0;
        layer.sigmaY = radiusY > 0 ? (0.57735f * radiusY + 0.5f) * scaleY : 0;
    }

    /** A layer as a bitmap of its own, over what it can cover: its bounds in the matrix of now, within the clip. */
    @SuppressWarnings("deprecation")
    private static Layer pushLayer(Surface s, boolean bounded, float l, float t, float r, float b, int alpha, int blend) {
        Rect box = new Rect();
        boolean any = clipBox(s, box);
        if (any && bounded) {
            RectF r2 = new RectF(l, t, r, b);
            Matrix m = TMP.get();
            s.canvas.getMatrix(m);
            m.mapRect(r2);
            any = box.intersect((int) Math.floor(r2.left), (int) Math.floor(r2.top), (int) Math.ceil(r2.right), (int) Math.ceil(r2.bottom));
        }
        Layer layer = new Layer();
        layer.alpha = alpha;
        layer.blend = blend;
        layer.outer = s.top;
        layer.ox = s.tx() + (any ? box.left : 0);
        layer.oy = s.ty() + (any ? box.top : 0);
        layer.bitmap = obtain(any ? box.width() : 1, any ? box.height() : 1);
        layer.canvas = new Canvas(layer.bitmap);
        if (!any) layer.canvas.clipRect(0, 0, 0, 0);
        s.canvas.save();
        s.saves.add(layer);
        s.top = layer;
        s.canvas = layer.canvas;
        s.place();
        return layer;
    }

    static void restore(Surface s) {
        if (!s.saves.isEmpty()) {
            Layer layer = s.saves.remove(s.saves.size() - 1);
            if (layer != null && layer != NATIVE) {
                // The layer put on what it was drawn in, by its alpha and blend, through that one's clip.
                s.top = layer.outer;
                s.canvas = layer.outer != null ? layer.outer.canvas : s.base;
                Canvas c = s.canvas;
                int x = layer.ox - s.tx(), y = layer.oy - s.ty();
                c.setMatrix(null);
                if (layer.blur) blurPixels(layer.bitmap, layer.sigmaX, layer.sigmaY, layer.clamp);
                if (layer.blend == 2) {
                    // (DST: the layer is thrown away.)
                } else if (advanced(layer.blend)) {
                    blendPixels(layer.bitmap, s.target(), x, y, layer.blend, layer.alpha);
                    c.drawBitmap(layer.bitmap, x, y, COPY);
                } else {
                    Paint p = PLAIN.get();
                    p.reset();
                    p.setAlpha(layer.alpha);
                    if (layer.blend != 3) p.setXfermode(XFERMODES[layer.blend >= 0 && layer.blend < XFERMODES.length ? layer.blend : 3]);
                    c.drawBitmap(layer.bitmap, x, y, p);
                }
                release(layer.bitmap);
                layer.bitmap = null;
            }
        }
        s.canvas.restore();
        // (The contract's restore brings back the clip alone: the matrix stays the one last set.)
        s.place();
    }

    static void setMatrix(Surface s, float a, float b, float c, float d, float e, float f) {
        float[] v = s.values;
        v[0] = a; v[1] = b; v[2] = c;
        v[3] = d; v[4] = e; v[5] = f;
        v[6] = 0; v[7] = 0; v[8] = 1;
        s.matrix.setValues(v);
        s.place();
    }

    @SuppressWarnings("deprecation")
    static void clipRect(Surface s, float l, float t, float r, float b, int op) {
        s.canvas.clipRect(l, t, r, b, op == 0 ? Region.Op.DIFFERENCE : Region.Op.INTERSECT);
    }

    @SuppressWarnings("deprecation")
    static void clipPath(Surface s, float[] stream, int count, int fill, int op) {
        s.canvas.clipPath(path(stream, count, fill), op == 0 ? Region.Op.DIFFERENCE : Region.Op.INTERSECT);
    }

    static void drawColor(Surface s, final int color, int blend) {
        if (advanced(blend) || blend == 18) {
            if (!SOFT) {
                Api29.drawColor(s.canvas, color, blend);
                return;
            }
            if (blend == 18) {
                s.canvas.drawColor(color, PorterDuff.Mode.MULTIPLY);
                return;
            }
            Paint p = PLAIN.get();
            p.reset();
            soft(s, null, 0, p, blend, -1, 0, new Draw() {
                @Override public void on(Canvas c, Paint q) { c.drawColor(color); }
            });
            return;
        }
        s.canvas.drawColor(color, mode(blend));
    }

    /** A path out of the contract's stream: verbs and absolute points, as floats. */
    private static Path path(float[] v, int count, int fill) {
        Path p = new Path();
        p.setFillType(fill == 1 ? Path.FillType.EVEN_ODD : Path.FillType.WINDING);
        int i = 0;
        while (i < count) {
            int verb = (int) v[i++];
            switch (verb) {
                case 0: if (i + 2 > count) return p; p.moveTo(v[i], v[i + 1]); i += 2; break;
                case 1: if (i + 2 > count) return p; p.lineTo(v[i], v[i + 1]); i += 2; break;
                case 2: if (i + 4 > count) return p; p.quadTo(v[i], v[i + 1], v[i + 2], v[i + 3]); i += 4; break;
                case 3: if (i + 6 > count) return p; p.cubicTo(v[i], v[i + 1], v[i + 2], v[i + 3], v[i + 4], v[i + 5]); i += 6; break;
                case 4: p.close(); break;
                default: return p;
            }
        }
        return p;
    }

    private static final ThreadLocal<RectF> RECTS = new ThreadLocal<RectF>() {
        @Override protected RectF initialValue() { return new RectF(); }
    };
    private static final ThreadLocal<Rect> IRECTS = new ThreadLocal<Rect>() {
        @Override protected Rect initialValue() { return new Rect(); }
    };

    static void drawShape(Surface s, int kind, float l, float t, float r, float b, float rx, float ry, int color, int style, float strokeWidth,
                          int flags, int cap, int join, float miter, float textSize, int align, float scaleX, float skewX, float spacing,
                          int blend, int filterMode, int filterColor, float shadowRadius, float shadowDx, float shadowDy, int shadowColor,
                          Shader shader) {
        Paint p = paint(color, style, strokeWidth, flags, cap, join, miter, textSize, align, scaleX, skewX, spacing, blend, filterMode, filterColor,
                        shadowRadius, shadowDx, shadowDy, shadowColor, null, shader);
        final RectF rect = RECTS.get();
        rect.set(l, t, r, b);
        if (SOFT && (advanced(blend) || advanced(filterMode))) {
            final int k = kind;
            final float frx = rx, fry = ry;
            synchronized (shader != null ? shader : rect) {
                soft(s, rect, (style != 0 ? strokeWidth : 0) + shadowRadius * 2 + Math.abs(shadowDx) + Math.abs(shadowDy), p, blend, filterMode,
                     filterColor, new Draw() {
                         @Override public void on(Canvas c, Paint q) { shape(c, k, rect, frx, fry, q); }
                     });
            }
            return;
        }
        if (shader != null) {
            synchronized (shader) { shape(s.canvas, kind, rect, rx, ry, p); }
        } else {
            shape(s.canvas, kind, rect, rx, ry, p);
        }
    }

    private static void shape(Canvas c, int kind, RectF rect, float rx, float ry, Paint p) {
        if (kind == 1) c.drawRoundRect(rect, rx, ry, p);
        else if (kind == 2) c.drawOval(rect, p);
        else c.drawRect(rect, p);
    }

    static void drawPath(Surface s, float[] stream, int count, int fill, int color, int style, float strokeWidth, int flags, int cap, int join,
                         float miter, float textSize, int align, float scaleX, float skewX, float spacing, int blend, int filterMode,
                         int filterColor, float shadowRadius, float shadowDx, float shadowDy, int shadowColor, Shader shader) {
        Paint p = paint(color, style, strokeWidth, flags, cap, join, miter, textSize, align, scaleX, skewX, spacing, blend, filterMode, filterColor,
                        shadowRadius, shadowDx, shadowDy, shadowColor, null, shader);
        final Path path = path(stream, count, fill);
        if (SOFT && (advanced(blend) || advanced(filterMode))) {
            RectF bounds = new RectF();
            path.computeBounds(bounds, true);
            synchronized (shader != null ? shader : path) {
                soft(s, bounds, (style != 0 ? strokeWidth * miter : 0) + shadowRadius * 2 + Math.abs(shadowDx) + Math.abs(shadowDy), p, blend,
                     filterMode, filterColor, new Draw() {
                         @Override public void on(Canvas c, Paint q) { c.drawPath(path, q); }
                     });
            }
            return;
        }
        if (shader != null) {
            synchronized (shader) { s.canvas.drawPath(path, p); }
        } else {
            s.canvas.drawPath(path, p);
        }
    }

    static void drawBitmap(Surface s, Bitmap image, float sl, float st, float sr, float sb, float dl, float dt, float dr, float db, int color,
                           int style, float strokeWidth, int flags, int cap, int join, float miter, float textSize, int align, float scaleX,
                           float skewX, float spacing, int blend, int filterMode, int filterColor, float shadowRadius, float shadowDx,
                           float shadowDy, int shadowColor) {
        Paint p = paint(color, 0, 0, flags, 0, 0, 4, 12, 0, 1, 0, 0, blend, filterMode, filterColor, 0, 0, 0, 0, null, null);
        final Rect src = new Rect(Math.round(sl), Math.round(st), Math.round(sr), Math.round(sb));
        final RectF dst = new RectF(dl, dt, dr, db);
        if (SOFT && (advanced(blend) || advanced(filterMode))) {
            final Bitmap img = image;
            soft(s, dst, 0, p, blend, filterMode, filterColor, new Draw() {
                @Override public void on(Canvas c, Paint q) { c.drawBitmap(img, src, dst, q); }
            });
            return;
        }
        s.canvas.drawBitmap(image, src, dst, p);
    }

    static void drawText(Surface s, char[] text, int count, float x, float y, int color, int style, float strokeWidth, int flags, int cap, int join,
                         float miter, float textSize, int align, float scaleX, float skewX, float spacing, int blend, int filterMode,
                         int filterColor, float shadowRadius, float shadowDx, float shadowDy, int shadowColor, Typeface typeface,
                         Shader shader) {
        Paint p = paint(color, style, strokeWidth, flags, cap, join, miter, textSize, align, scaleX, skewX, spacing, blend, filterMode, filterColor,
                        shadowRadius, shadowDx, shadowDy, shadowColor, typeface, shader);
        if (SOFT && (advanced(blend) || advanced(filterMode))) {
            final char[] t = text;
            final int n = count;
            final float fx = x, fy = y;
            float w = p.measureText(text, 0, count);
            float left = align == 1 ? x - w / 2 : align == 2 ? x - w : x;
            RectF bounds = new RectF(left, y - textSize * 1.5f, left + w, y + textSize * 0.6f);
            synchronized (shader != null ? shader : bounds) {
                soft(s, bounds, (style != 0 ? strokeWidth : 0) + shadowRadius * 2 + Math.abs(shadowDx) + Math.abs(shadowDy) + textSize * 0.25f, p, blend,
                     filterMode, filterColor, new Draw() {
                         @Override public void on(Canvas c, Paint q) { c.drawText(t, 0, n, fx, fy, q); }
                     });
            }
            return;
        }
        if (shader != null) {
            synchronized (shader) { s.canvas.drawText(text, 0, count, x, y, p); }
        } else {
            s.canvas.drawText(text, 0, count, x, y, p);
        }
    }

    // -------------------------------------------------------------- text

    static float textMeasure(char[] text, int count, int color, int style, float strokeWidth, int flags, int cap, int join, float miter,
                             float textSize, int align, float scaleX, float skewX, float spacing, int blend, int filterMode, int filterColor,
                             float shadowRadius, float shadowDx, float shadowDy, int shadowColor, Typeface typeface) {
        Paint p = paint(color, style, strokeWidth, flags, cap, join, miter, textSize, align, scaleX, skewX, spacing, blend, filterMode, filterColor,
                        0, 0, 0, 0, typeface, null);
        return p.measureText(text, 0, count);
    }

    static float textMetrics(float[] out, int color, int style, float strokeWidth, int flags, int cap, int join, float miter, float textSize,
                             int align, float scaleX, float skewX, float spacing, int blend, int filterMode, int filterColor, float shadowRadius,
                             float shadowDx, float shadowDy, int shadowColor, Typeface typeface) {
        Paint p = paint(color, style, strokeWidth, flags, cap, join, miter, textSize, align, scaleX, skewX, spacing, blend, filterMode, filterColor,
                        0, 0, 0, 0, typeface, null);
        Paint.FontMetrics m = p.getFontMetrics();
        out[0] = Math.min(m.top, m.ascent);
        out[1] = m.ascent;
        out[2] = m.descent;
        out[3] = Math.max(m.bottom, m.descent);
        out[4] = Math.max(0, m.leading);
        return -m.ascent + m.descent + Math.max(0, m.leading);
    }

    static void textBounds(char[] text, int count, float[] out, int color, int style, float strokeWidth, int flags, int cap, int join, float miter,
                           float textSize, int align, float scaleX, float skewX, float spacing, int blend, int filterMode, int filterColor,
                           float shadowRadius, float shadowDx, float shadowDy, int shadowColor, Typeface typeface) {
        Paint p = paint(color, style, strokeWidth, flags, cap, join, miter, textSize, 0, scaleX, skewX, spacing, blend, filterMode, filterColor,
                        0, 0, 0, 0, typeface, null);
        Rect r = IRECTS.get();
        p.getTextBounds(text, 0, count, r);
        if (r.isEmpty()) {
            out[0] = out[1] = out[2] = out[3] = 0;
            return;
        }
        // (Wider all round by half the stroke where the style strokes, as the contract asks.)
        float grow = style != 0 ? strokeWidth / 2 : 0;
        out[0] = r.left - grow;
        out[1] = r.top - grow;
        out[2] = r.right + grow;
        out[3] = r.bottom + grow;
    }

    static int textBreak(char[] text, int count, float maxWidth, boolean words, int color, int style, float strokeWidth, int flags, int cap,
                         int join, float miter, float textSize, int align, float scaleX, float skewX, float spacing, int blend, int filterMode,
                         int filterColor, float shadowRadius, float shadowDx, float shadowDy, int shadowColor, Typeface typeface) {
        Paint p = paint(color, style, strokeWidth, flags, cap, join, miter, textSize, align, scaleX, skewX, spacing, blend, filterMode, filterColor,
                        0, 0, 0, 0, typeface, null);
        // A line feed ends the line and is counted in it.
        int limit = count;
        for (int i = 0; i < count; i++) {
            if (text[i] == '\n') {
                limit = i + 1;
                break;
            }
        }
        int chars = p.breakText(text, 0, limit, maxWidth, null);
        if (chars >= limit || !words) return chars >= limit ? limit : clusterEnd(text, chars);
        // Words: the longest start that ends where a line may break and fits, its spaces at the end not counted.
        BreakIterator lines = BreakIterator.getLineInstance();
        lines.setText(new String(text, 0, limit));
        int best = 0;
        for (int b = lines.next(); b != BreakIterator.DONE && b <= limit; b = lines.next()) {
            int end = b;
            while (end > 0 && (text[end - 1] == ' ' || text[end - 1] == '\n')) end--;
            if (p.measureText(text, 0, end) <= maxWidth) best = b;
            else break;
        }
        return best > 0 ? best : clusterEnd(text, chars);
    }

    /** Not inside a surrogate pair. */
    private static int clusterEnd(char[] text, int n) {
        if (n > 0 && Character.isLowSurrogate(text[n]) && Character.isHighSurrogate(text[n - 1])) return n - 1;
        return n;
    }

    static void textWidths(char[] text, int count, float[] out, int color, int style, float strokeWidth, int flags, int cap, int join, float miter,
                           float textSize, int align, float scaleX, float skewX, float spacing, int blend, int filterMode, int filterColor,
                           float shadowRadius, float shadowDx, float shadowDy, int shadowColor, Typeface typeface) {
        Paint p = paint(color, style, strokeWidth, flags, cap, join, miter, textSize, align, scaleX, skewX, spacing, blend, filterMode, filterColor,
                        0, 0, 0, 0, typeface, null);
        p.getTextWidths(text, 0, count, out);
    }

    // --------------------------------------------------------- typefaces

    static Typeface typefaceCreate(String family, int generic, int weight, boolean italic) {
        Typeface base = Typeface.create(family, Typeface.NORMAL);
        if (base == null || (base == Typeface.DEFAULT && !family.startsWith("sans"))) {
            base = generic == 1 ? Typeface.SERIF : generic == 2 ? Typeface.MONOSPACE : Typeface.SANS_SERIF;
        }
        return typefaceDerive(base, weight, italic);
    }

    static Typeface typefaceDerive(Typeface typeface, int weight, boolean italic) {
        Typeface base = typeface != null ? typeface : Typeface.DEFAULT;
        if (Build.VERSION.SDK_INT >= 28) return Api28.create(base, weight, italic);
        int style = (weight >= 600 ? Typeface.BOLD : 0) | (italic ? Typeface.ITALIC : 0);
        return Typeface.create(base, style);
    }

    /** (A class of its own, so that the older VMs never resolve what Android 9 added.) */
    private static final class Api28 {
        static Typeface create(Typeface base, int weight, boolean italic) {
            return Typeface.create(base, Math.max(1, Math.min(1000, weight)), italic);
        }
    }

    private static int fontFiles;

    static Typeface typefaceFromData(byte[] data) {
        // Android reads a font out of a file before 8.0 (from a ByteBuffer in 8.0 and later): the app's bytes are put in one.
        try {
            File dir = new File(Native.cacheDir(), "fonts");
            dir.mkdirs();
            File f;
            synchronized (HostGfx.class) { f = new File(dir, "font-" + (fontFiles++) + ".ttf"); }
            FileOutputStream out = new FileOutputStream(f);
            try { out.write(data); } finally { out.close(); }
            return Typeface.createFromFile(f);
        } catch (Throwable t) {
            return null;
        }
    }

    // ----------------------------------------------------------- shaders

    private static final Shader.TileMode[] TILES = { Shader.TileMode.CLAMP, Shader.TileMode.REPEAT, Shader.TileMode.MIRROR };

    private static Shader.TileMode tile(int t) { return TILES[t < 0 || t > 2 ? 0 : t]; }

    static Shader shaderLinear(float x0, float y0, float x1, float y1, int[] colors, float[] positions, int tile) {
        return new LinearGradient(x0, y0, x1, y1, colors, positions, tile(tile));
    }

    static Shader shaderRadial(float cx, float cy, float radius, int[] colors, float[] positions, int tile) {
        return new RadialGradient(cx, cy, Math.max(radius, 1e-3f), colors, positions, tile(tile));
    }

    static Shader shaderSweep(float cx, float cy, int[] colors, float[] positions) {
        return new SweepGradient(cx, cy, colors, positions);
    }

    static Shader shaderBitmap(Bitmap bitmap, int tile) {
        return new BitmapShader(bitmap, tile(tile), tile(tile));
    }

    static void shaderMatrix(Shader shader, boolean has, float a, float b, float c, float d, float e, float f) {
        synchronized (shader) {
            if (!has) {
                shader.setLocalMatrix(null);
                return;
            }
            Matrix m = new Matrix();
            m.setValues(new float[] { a, b, c, d, e, f, 0, 0, 1 });
            shader.setLocalMatrix(m);
        }
    }

    // ------------------------------------------------------------ images

    static int[] imageSize(byte[] data) {
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inJustDecodeBounds = true;
        BitmapFactory.decodeByteArray(data, 0, data.length, o);
        if (o.outWidth <= 0 || o.outHeight <= 0) return null;
        return new int[] { o.outWidth, o.outHeight };
    }

    static Bitmap imageDecode(byte[] data, int width, int height) {
        try {
            BitmapFactory.Options bounds = new BitmapFactory.Options();
            bounds.inJustDecodeBounds = true;
            BitmapFactory.decodeByteArray(data, 0, data.length, bounds);
            BitmapFactory.Options o = new BitmapFactory.Options();
            o.inPreferredConfig = Bitmap.Config.ARGB_8888;
            // (inSampleSize where the core asks for a power of two smaller: the decoder does the halving itself.)
            int sample = 1;
            while (bounds.outWidth / (sample * 2) >= width && bounds.outHeight / (sample * 2) >= height) sample *= 2;
            o.inSampleSize = sample;
            Bitmap b = BitmapFactory.decodeByteArray(data, 0, data.length, o);
            if (b == null) return null;
            if (b.getConfig() != Bitmap.Config.ARGB_8888) b = b.copy(Bitmap.Config.ARGB_8888, false);
            if (b.getWidth() != width || b.getHeight() != height) b = Bitmap.createScaledBitmap(b, width, height, true);
            return b;
        } catch (OutOfMemoryError e) {
            return null;
        }
    }

    static byte[] imageEncode(Bitmap bitmap, int format, int quality) {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        boolean ok = bitmap.compress(format == 1 ? Bitmap.CompressFormat.PNG : Bitmap.CompressFormat.JPEG, Math.max(0, Math.min(100, quality)), out);
        return ok ? out.toByteArray() : null;
    }

    static Bitmap newBitmap(int width, int height) {
        try {
            return Bitmap.createBitmap(Math.max(1, width), Math.max(1, height), Bitmap.Config.ARGB_8888);
        } catch (OutOfMemoryError e) {
            return null;
        }
    }
}
