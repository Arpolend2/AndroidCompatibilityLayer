package android.widget;

import android.content.Context;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.util.TypedValue;

/** Android popup and toast surfaces keep the drawables and colors supplied by their app theme. */
final class AuroraSurfaceStyle {
    private AuroraSurfaceStyle() {}

    static Drawable popup(Context context, Drawable original) {
        return original;
    }

    static Drawable menu(Context context, Drawable original) {
        return original;
    }

    static Drawable toast(Context context) {
        return context.getDrawable(android.R.drawable.toast_frame);
    }

    static int menuTextColor(Context context) {
        TypedValue value = new TypedValue();
        if (context.getTheme().resolveAttribute(android.R.attr.textColorPrimary, value, true)) {
            if (value.type >= TypedValue.TYPE_FIRST_COLOR_INT && value.type <= TypedValue.TYPE_LAST_COLOR_INT)
                return value.data;
            if (value.resourceId != 0) {
                try { return context.getColorStateList(value.resourceId).getDefaultColor(); }
                catch (Resources.NotFoundException ignored) {}
            }
        }
        boolean dark = (context.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
                == Configuration.UI_MODE_NIGHT_YES;
        return dark ? 0xdeffffff : 0xde000000;
    }

    static Drawable menuSelector(Context context) {
        TypedValue value = new TypedValue();
        if (!context.getTheme().resolveAttribute(android.R.attr.selectableItemBackground, value, true)) return null;
        if (value.resourceId != 0) return context.getDrawable(value.resourceId);
        if (value.type >= TypedValue.TYPE_FIRST_COLOR_INT && value.type <= TypedValue.TYPE_LAST_COLOR_INT)
            return new ColorDrawable(value.data);
        return null;
    }
}
