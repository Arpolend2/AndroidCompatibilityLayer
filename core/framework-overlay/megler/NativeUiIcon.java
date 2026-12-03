package megler;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import java.util.Arrays;

/** Renders a bounded drawable for transport to native UI. */
public final class NativeUiIcon {
    private NativeUiIcon() {}

    public static String appBarThemeSource(Drawable icon) {
        String name = android.content.res.AuroraThemeIcons.systemIconName(icon);
        return name == null ? null : "image://theme/" + name;
    }

    public static String encode(Drawable icon, int maxEdge) {
        return encode(icon, maxEdge, null);
    }

    private static String encode(Drawable icon, int maxEdge, Cache cache) {
        if (icon == null || maxEdge <= 0) throw new IllegalArgumentException("Invalid native UI icon");
        Bitmap image = null;
        Canvas canvas = null;
        Rect bounds = icon.copyBounds();
        try {
            if (icon instanceof BitmapDrawable) {
                Bitmap source = ((BitmapDrawable) icon).getBitmap();
                if (source == null || source.isRecycled()) {
                    android.util.Log.w("AuroraStyle", "Native UI icon rendering failed: invalid bitmap");
                    return null;
                }
            }
            int width = icon.getIntrinsicWidth(), height = icon.getIntrinsicHeight();
            if (width <= 0 || height <= 0) width = height = maxEdge;
            int longest = Math.max(width, height);
            width = Math.max(1, (int) ((long) width * maxEdge / longest));
            height = Math.max(1, (int) ((long) height * maxEdge / longest));
            image = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
            canvas = new Canvas(image);
            if (canvas.meglerNative() == 0) {
                android.util.Log.w("AuroraStyle", "Native UI icon rendering failed: no canvas");
                return null;
            }
            if (cache != null) cache.suppressBoundsInvalidation = true;
            try {
                icon.setBounds(0, 0, width, height);
            } finally {
                if (cache != null) cache.suppressBoundsInvalidation = false;
            }
            icon.draw(canvas);
            java.io.ByteArrayOutputStream output = new java.io.ByteArrayOutputStream();
            if (!image.compress(Bitmap.CompressFormat.PNG, 100, output)) {
                android.util.Log.w("AuroraStyle", "Native UI icon rendering failed: PNG encoding failed");
                return null;
            }
            return "data:image/png;base64," + android.util.Base64.encodeToString(output.toByteArray(), android.util.Base64.NO_WRAP);
        } catch (RuntimeException e) {
            android.util.Log.w("AuroraStyle", "Native UI icon rendering failed", e);
            return null;
        } finally {
            try {
                if (cache != null) cache.suppressBoundsInvalidation = true;
                try {
                    icon.setBounds(bounds);
                } finally {
                    if (cache != null) cache.suppressBoundsInvalidation = false;
                }
            } finally {
                try {
                    if (canvas != null) canvas.meglerRelease();
                } finally {
                    if (image != null) image.recycle();
                }
            }
        }
    }

    public static final class Cache implements Drawable.Callback {
        private Drawable icon;
        private Drawable.Callback originalCallback;
        private Key key;
        private String encoded;
        private long revision;
        private boolean suppressBoundsInvalidation;

        public String encode(Drawable drawable, int maxEdge) {
            if (drawable == null || maxEdge <= 0) throw new IllegalArgumentException("Invalid native UI icon");
            if (icon != drawable || drawable.getCallback() != this) {
                clear();
                icon = drawable;
                originalCallback = drawable.getCallback();
                drawable.setCallback(this);
            }
            Key current = new Key(drawable, maxEdge, revision);
            if (encoded != null && current.sameAs(key)) return encoded;
            String result = NativeUiIcon.encode(drawable, maxEdge, this);
            if (result != null && current.sameAs(new Key(drawable, maxEdge, revision))) {
                key = current;
                encoded = result;
            } else {
                key = null;
                encoded = null;
            }
            return result;
        }

        public void clear() {
            if (icon != null && icon.getCallback() == this) icon.setCallback(originalCallback);
            icon = null;
            originalCallback = null;
            key = null;
            encoded = null;
        }

        @Override public void invalidateDrawable(Drawable who) {
            if (suppressBoundsInvalidation && who == icon) return;
            revision++;
            if (originalCallback != null) originalCallback.invalidateDrawable(who);
        }

        @Override public void scheduleDrawable(Drawable who, Runnable what, long when) {
            if (originalCallback != null) originalCallback.scheduleDrawable(who, what, when);
        }

        @Override public void unscheduleDrawable(Drawable who, Runnable what) {
            if (originalCallback != null) originalCallback.unscheduleDrawable(who, what);
        }
    }

    private static final class Key {
        final Drawable.ConstantState constantState;
        final Object colorFilter, tint, tintMode;
        final Bitmap bitmap;
        final int generation, width, height, level, alpha, layoutDirection, maxEdge;
        final int[] state;
        final boolean visible, recycled;
        final long revision;

        Key(Drawable icon, int maxEdge, long revision) {
            constantState = icon.getConstantState();
            colorFilter = icon.getColorFilter();
            tint = icon.meglerTintList();
            tintMode = icon.meglerTintMode();
            bitmap = icon instanceof BitmapDrawable ? ((BitmapDrawable) icon).getBitmap() : null;
            recycled = bitmap != null && bitmap.isRecycled();
            generation = bitmap == null || recycled ? 0 : bitmap.getGenerationId();
            width = icon.getIntrinsicWidth();
            height = icon.getIntrinsicHeight();
            level = icon.getLevel();
            alpha = icon.getAlpha();
            layoutDirection = icon.getLayoutDirection();
            int[] drawableState = icon.getState();
            state = drawableState == null ? null : drawableState.clone();
            visible = icon.isVisible();
            this.maxEdge = maxEdge;
            this.revision = revision;
        }

        boolean sameAs(Key other) {
            return other != null && constantState == other.constantState && colorFilter == other.colorFilter
                    && tint == other.tint && tintMode == other.tintMode && bitmap == other.bitmap
                    && generation == other.generation && recycled == other.recycled
                    && width == other.width && height == other.height && level == other.level
                    && alpha == other.alpha && layoutDirection == other.layoutDirection
                    && visible == other.visible && maxEdge == other.maxEdge && revision == other.revision
                    && Arrays.equals(state, other.state);
        }
    }
}
