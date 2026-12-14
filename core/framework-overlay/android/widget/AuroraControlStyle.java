package android.widget;

import android.content.Context;
import android.content.res.Resources;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.util.TypedValue;

/** Canvas fallbacks inspired by Silica, within the Android view's existing bounds. */
final class AuroraControlStyle {
    private AuroraControlStyle() {}
    private static boolean sGeometryLogged, sTintedButtonLogged;

    private static int controlFlags(boolean enabled, boolean active, boolean checked, boolean rtl) {
        return (enabled ? megler.Gfx.CONTROL_ENABLED : 0) |
               (active ? megler.Gfx.CONTROL_ACTIVE : 0) |
               (checked ? megler.Gfx.CONTROL_CHECKED : 0) |
               (rtl ? megler.Gfx.CONTROL_RTL : 0);
    }

    static int minimumControlSize(Context context, int existing) {
        if (!megler.NativeUi.enabled()) return existing;
        int size = Math.max(existing, (int) Math.ceil(48 * context.getResources().getDisplayMetrics().density));
        if (size > existing && !sGeometryLogged) {
            sGeometryLogged = true;
            android.util.Log.i("AuroraStyle", "ACL aurora-style: controls silica geometry");
        }
        return size;
    }

    static int accent(Context context) {
        TypedValue value = new TypedValue();
        if (context.getTheme().resolveAttribute(android.R.attr.colorAccent, value, true)) {
            if (value.type >= TypedValue.TYPE_FIRST_COLOR_INT && value.type <= TypedValue.TYPE_LAST_COLOR_INT)
                return value.data;
            if (value.resourceId != 0) {
                try { return context.getColor(value.resourceId); }
                catch (Resources.NotFoundException ignored) {}
            }
        }
        return 0xff6750a4;
    }

    private static int opacity(int color, float opacity) {
        return (color & 0x00ffffff) | (Math.round((color >>> 24) * opacity) << 24);
    }

    private static int contrasting(int color) {
        int r = (color >> 16) & 255, g = (color >> 8) & 255, b = color & 255;
        return 299 * r + 587 * g + 114 * b >= 160000 ? 0xff000000 : 0xffffffff;
    }

    static boolean drawSwitch(Canvas c, Paint p, float left, float top, float width, float height, float density,
                              float position, boolean enabled, boolean highlighted, int accent, int foreground) {
        if (!megler.NativeUi.enabled()) return false;
        if (c.drawAuroraNativeControl(megler.Gfx.CONTROL_SWITCH, left, top, width, height, position, 0,
                controlFlags(enabled, highlighted, position > 0.5f, false), accent)) return true;
        float radius = Math.min(16 * density, Math.min(width, height) / 2);
        if (radius <= 0) return false;
        float x = left + width / 2, y = top + height / 2;
        float stroke = Math.min(2 * density, radius / 2);
        boolean checked = position > 0.5f;
        int color = checked && enabled ? accent : foreground;
        if (!enabled) color = opacity(color, 0.4f);
        if (!checked && enabled && highlighted) color = accent;
        p.setColor(color);
        p.setStyle(checked ? Paint.Style.FILL : Paint.Style.STROKE);
        p.setStrokeWidth(stroke);
        c.drawCircle(x, y, radius - (checked ? 0 : stroke / 2), p);
        if (checked) {
            p.setColor(contrasting(color));
            if (!enabled) p.setColor(opacity(p.getColor(), 0.4f));
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeCap(Paint.Cap.ROUND);
            p.setStrokeWidth(stroke);
            c.drawLine(x - radius * 0.48f, y, x - radius * 0.12f, y + radius * 0.32f, p);
            c.drawLine(x - radius * 0.12f, y + radius * 0.32f, x + radius * 0.5f, y - radius * 0.35f, p);
            p.setStrokeCap(Paint.Cap.BUTT);
        }
        p.setStyle(Paint.Style.FILL);
        return true;
    }

    static boolean drawRadio(Canvas c, Paint p, float left, float top, float width, float height, float density,
                             boolean checked, boolean enabled, boolean highlighted, int accent, int foreground) {
        if (!megler.NativeUi.enabled()) return false;
        if (c.drawAuroraNativeControl(megler.Gfx.CONTROL_RADIO, left, top, width, height, checked ? 1 : 0, 0,
                controlFlags(enabled, highlighted, checked, false), accent)) return true;
        float radius = Math.min(16 * density, Math.min(width, height) / 2);
        if (radius <= 0) return false;
        float x = left + width / 2, y = top + height / 2;
        float stroke = Math.min(2 * density, radius / 2);
        int color = enabled && (checked || highlighted) ? accent : foreground;
        p.setColor(enabled ? color : opacity(color, 0.4f));
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(stroke);
        c.drawCircle(x, y, radius - stroke / 2, p);
        if (checked) {
            p.setStyle(Paint.Style.FILL);
            c.drawCircle(x, y, radius * 0.5f, p);
        }
        p.setStyle(Paint.Style.FILL);
        return true;
    }

    static boolean drawCheckMark(Canvas c, Paint p, float left, float top, float width, float height, float density,
                                 boolean checked, boolean enabled, int accent, int foreground) {
        if (!megler.NativeUi.enabled()) return false;
        if (c.drawAuroraNativeControl(megler.Gfx.CONTROL_CHECKBOX, left, top, width, height, checked ? 1 : 0, 0,
                controlFlags(enabled, false, checked, false), accent)) return true;
        float radius = Math.min(12 * density, Math.min(width, height) / 2);
        if (radius <= 0) return false;
        float x = left + width / 2, y = top + height / 2;
        p.setColor(opacity(checked ? accent : foreground, (checked ? 1f : 0.35f) * (enabled ? 1f : 0.4f)));
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeCap(Paint.Cap.ROUND);
        p.setStrokeWidth(Math.min(2 * density, radius / 2));
        c.drawLine(x - radius * 0.48f, y, x - radius * 0.12f, y + radius * 0.32f, p);
        c.drawLine(x - radius * 0.12f, y + radius * 0.32f, x + radius * 0.5f, y - radius * 0.35f, p);
        p.setStrokeCap(Paint.Cap.BUTT);
        p.setStyle(Paint.Style.FILL);
        return true;
    }

    static boolean drawProgress(Canvas c, Paint p, float width, float height, float density, float progress,
                                float secondary, boolean enabled, int accent, int foreground) {
        if (!megler.NativeUi.enabled()) return false;
        return drawProgress(c, p, width, height, density, progress, secondary, enabled, accent, foreground, true);
    }

    static boolean drawProgress(Canvas c, Paint p, float width, float height, float density, float progress,
                                float secondary, boolean enabled, int accent, int foreground, boolean nativeControl) {
        if (!megler.NativeUi.enabled()) return false;
        if (nativeControl && c.drawAuroraNativeControl(megler.Gfx.CONTROL_PROGRESS, 0, 0, width, height, progress, secondary,
                controlFlags(enabled, false, false, false), accent)) return true;
        float thickness = Math.min(height, 6 * density);
        if (width <= 0 || thickness <= 0) return false;
        float top = (height - thickness) / 2, radius = thickness / 2;
        float alpha = enabled ? 1f : 0.4f;
        p.setStyle(Paint.Style.FILL);
        p.setColor(opacity(foreground, 0.2f * alpha));
        c.drawRoundRect(0, top, width, top + thickness, radius, radius, p);
        float second = Math.max(0, Math.min(1, secondary)) * width;
        if (second > 0) {
            p.setColor(opacity(accent, 0.5f * alpha));
            c.drawRoundRect(0, top, second, top + thickness, Math.min(radius, second / 2), radius, p);
        }
        float primary = Math.max(0, Math.min(1, progress)) * width;
        if (primary > 0) {
            p.setColor(opacity(accent, alpha));
            c.drawRoundRect(0, top, primary, top + thickness, Math.min(radius, primary / 2), radius, p);
        }
        return true;
    }

    static boolean drawSeekBar(Canvas c, Paint p, float left, float width, float centerY,
                               float thumbWidth, float thumbHeight, float density, float progress, float secondary,
                               boolean enabled, boolean highlighted, int accent, int foreground) {
        if (!megler.NativeUi.enabled()) return false;
        if (c.drawAuroraNativeControl(megler.Gfx.CONTROL_SLIDER, left, centerY - thumbHeight / 2,
                width, thumbHeight, progress, secondary, controlFlags(enabled, highlighted, false, false), accent))
            return true;
        float radius = Math.min(18 * density, Math.min(thumbWidth, thumbHeight) / 2);
        float thickness = Math.min(6 * density, thumbHeight);
        if (width <= 0 || radius <= 0 || thickness <= 0) return false;
        float x = left + width * Math.max(0, Math.min(1, progress));
        float alpha = enabled ? 1f : 0.4f;
        float right = left + width;
        float before = Math.max(left, x - radius);
        float after = Math.min(right, x + radius);
        p.setStyle(Paint.Style.FILL);
        p.setColor(opacity(foreground, 0.2f * alpha));
        if (after < right)
            c.drawRoundRect(after, centerY - thickness / 2, right, centerY + thickness / 2,
                    Math.min(thickness / 2, (right - after) / 2), thickness / 2, p);
        float second = left + width * Math.max(0, Math.min(1, secondary));
        if (second > after) {
            p.setColor(opacity(accent, 0.5f * alpha));
            c.drawRoundRect(after, centerY - thickness / 2, second, centerY + thickness / 2,
                    Math.min(thickness / 2, (second - after) / 2), thickness / 2, p);
        }
        if (before > left) {
            p.setColor(opacity(accent, alpha));
            c.drawRoundRect(left, centerY - thickness / 2, before, centerY + thickness / 2,
                    Math.min(thickness / 2, (before - left) / 2), thickness / 2, p);
        }
        float stroke = Math.min((highlighted ? 7 : 6) * density, radius);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(stroke);
        p.setColor(opacity(accent, alpha));
        c.drawCircle(x, centerY, radius - stroke / 2, p);
        p.setStyle(Paint.Style.FILL);
        return true;
    }

    static boolean drawButton(Canvas c, Drawable background, float width, float height,
                              boolean enabled, boolean highlighted, int accent) {
        if (!megler.NativeUi.enabled()) return false;
        if (background == null || width <= 0 || height <= 0) return false;
        Drawable current = background.getClass() == StateListDrawable.class ? background.getCurrent() : background;
        if (background.getColorFilter() != null || background.meglerTintList() != null ||
                current != null && (current.getColorFilter() != null || current.meglerTintList() != null)) {
            boolean drawn = c.drawAuroraNativeControl(megler.Gfx.CONTROL_BUTTON, 0, 0, width, height,
                    0, 0, controlFlags(enabled, highlighted, false, false), accent);
            if (drawn && !sTintedButtonLogged) {
                sTintedButtonLogged = true;
                android.util.Log.i("AuroraStyle", "ACL aurora-style: tinted button native");
            }
            return drawn;
        }
        if (current == null || current.getColorFilter() != null || current.meglerTintList() != null ||
                current.getBounds().left != 0 || current.getBounds().top != 0 ||
                current.getBounds().right != width || current.getBounds().bottom != height) return false;
        int color;
        float value, secondary;
        int fallback;
        int payload;
        if (current.getClass() == ColorDrawable.class) {
            color = ((ColorDrawable) current).getColor();
            value = (color >>> 16) & 0xffff;
            secondary = color & 0xffff;
            fallback = megler.Gfx.CONTROL_FALLBACK_COLOR;
            payload = accent;
        } else if (current.getClass() == GradientDrawable.class &&
                ((GradientDrawable) current).meglerSimpleButtonBackground()) {
            GradientDrawable shape = (GradientDrawable) current;
            color = shape.meglerSimpleButtonColor();
            value = Math.min(shape.getCornerRadius(), Math.min(width, height) / 2);
            secondary = 0;
            fallback = megler.Gfx.CONTROL_FALLBACK_SHAPE;
            payload = color;
        } else {
            return false;
        }
        if ((color >>> 24) == 0) return false;
        if (!c.beginAuroraNativeFallback(megler.Gfx.CONTROL_BUTTON, 0, 0, width, height,
                value, secondary, controlFlags(enabled, highlighted, false, false) | fallback, payload)) return false;
        try {
            background.draw(c);
        } finally {
            c.endAuroraNativeFallback();
        }
        return true;
    }

    static boolean drawNativeHighlight(Canvas c, float left, float top, float right, float bottom, int accent) {
        if (!megler.NativeUi.enabled()) return false;
        return right > left && bottom > top &&
                c.drawAuroraNativeControl(megler.Gfx.CONTROL_BACKGROUND, left, top, right - left, bottom - top,
                        0, 0, controlFlags(true, true, false, false), accent);
    }

    static boolean drawTextField(Canvas c, Paint p, float width, float height, float density,
                                 boolean enabled, boolean focused, int foreground, int accent) {
        if (!megler.NativeUi.enabled()) return false;
        float thickness = Math.min(height, (focused ? 2 : 1) * density);
        if (width <= 0 || height <= 0 || density <= 0 || thickness <= 0 ||
                Float.isNaN(width) || Float.isInfinite(width) || Float.isNaN(height) ||
                Float.isInfinite(height) || Float.isNaN(density) || Float.isInfinite(density)) return false;
        p.setStyle(Paint.Style.FILL);
        p.setColor(opacity(focused ? accent : foreground, enabled ? 0.8f : 0.32f));
        float inset = Math.min(8 * density, width / 4);
        boolean recorded = c.beginAuroraNativeFallback(megler.Gfx.CONTROL_TEXT_FIELD, 0, 0, width, height,
                inset, thickness, controlFlags(enabled, focused, false, false)
                        | megler.Gfx.CONTROL_FALLBACK_UNDERLINE, p.getColor());
        try {
            c.drawRect(inset, height - thickness, width - inset, height, p);
        } finally {
            if (recorded) c.endAuroraNativeFallback();
        }
        return true;
    }

    static boolean drawSpinner(Canvas c, Paint p, float width, float height, float indicatorSpace,
                               float density, boolean rtl, boolean enabled, boolean highlighted, int foreground, int accent) {
        if (!megler.NativeUi.enabled()) return false;
        if (c.drawAuroraNativeControl(megler.Gfx.CONTROL_COMBOBOX, 0, 0, width, height, 0, 0,
                controlFlags(enabled, highlighted, false, rtl), accent)) return true;
        if (width <= 0 || height <= 0 || density <= 0 || indicatorSpace < 8 * density || indicatorSpace > width)
            return false;
        float radius = Math.min(5 * density, Math.min(indicatorSpace / 4, height / 5));
        if (radius <= 0) return false;
        float x = rtl ? indicatorSpace / 2 : width - indicatorSpace / 2, y = height / 2;
        float alpha = enabled ? 1f : 0.4f;
        p.setStyle(Paint.Style.FILL);
        if (highlighted && enabled) {
            p.setColor(opacity(accent, 0.1f));
            c.drawRect(0, 0, width, height, p);
        }
        p.setColor(opacity(highlighted && enabled ? accent : foreground, alpha));
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(Math.min(2 * density, radius / 2));
        p.setStrokeCap(Paint.Cap.ROUND);
        c.drawLine(x - radius, y - radius / 2, x, y + radius / 2, p);
        c.drawLine(x, y + radius / 2, x + radius, y - radius / 2, p);
        p.setStrokeCap(Paint.Cap.BUTT);
        p.setStyle(Paint.Style.FILL);
        return true;
    }

    static boolean drawBusy(Canvas c, Paint p, float width, float height, long elapsed, boolean enabled, int color) {
        if (!megler.NativeUi.enabled()) return false;
        float size = Math.min(width, height);
        if (size <= 0) return false;
        float cx = width / 2, cy = height / 2, orbit = size * 0.34f, dot = size * 0.055f;
        float rotation = (elapsed % 1200L) / 1200f;
        p.setStyle(Paint.Style.FILL);
        for (int i = 0; i < 10; i++) {
            double angle = 2 * Math.PI * (rotation + i / 10f) - Math.PI / 2;
            float alpha = (0.25f + 0.75f * (i + 1) / 10f) * (enabled ? 1f : 0.4f);
            p.setColor(opacity(color, alpha));
            c.drawCircle(cx + orbit * (float) Math.cos(angle), cy + orbit * (float) Math.sin(angle), dot, p);
        }
        return true;
    }

    static boolean drawIndeterminate(Canvas c, Paint p, float width, float height, float density, long elapsed,
                                     boolean enabled, int color) {
        if (!megler.NativeUi.enabled()) return false;
        float thickness = Math.min(height, 6 * density);
        if (width <= 0 || thickness <= 0) return false;
        float top = (height - thickness) / 2, radius = thickness / 2;
        float alpha = enabled ? 1f : 0.4f;
        p.setStyle(Paint.Style.FILL);
        p.setColor(opacity(color, 0.25f * alpha));
        c.drawRoundRect(0, top, width, top + thickness, radius, radius, p);
        float phase = (elapsed % 2000L) / 2000f;
        float start = Math.max(0, (phase * 1.5f - 0.5f) * width);
        float end = Math.min(width, (phase * 1.5f) * width);
        if (end > start) {
            p.setColor(opacity(color, alpha));
            c.drawRoundRect(start, top, end, top + thickness, Math.min(radius, (end - start) / 2), radius, p);
        }
        return true;
    }
}
