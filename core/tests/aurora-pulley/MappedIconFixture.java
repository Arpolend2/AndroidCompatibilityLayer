package megler;

import android.graphics.Bitmap;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.VectorDrawable;
import android.view.View;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;

public final class MappedIconFixture {
    public static Drawable search() throws Exception {
        Constructor<Bitmap> bitmapConstructor = Bitmap.class.getDeclaredConstructor(
                long.class, int.class, int.class, Bitmap.Config.class, boolean.class);
        bitmapConstructor.setAccessible(true);
        Bitmap bitmap = bitmapConstructor.newInstance(1L, 24, 24, Bitmap.Config.ARGB_8888, false);
        VectorDrawable original = new VectorDrawable();
        for (String name : new String[] {"mW", "mH"}) {
            Field size = VectorDrawable.class.getDeclaredField(name);
            size.setAccessible(true);
            size.setInt(original, 24);
        }
        original.setAlpha(128);
        original.setAutoMirrored(true);
        original.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        Constructor<?> constructor = Class.forName("android.content.res.AuroraThemeIcons$IconVector")
                .getDeclaredConstructor(VectorDrawable.class, Bitmap.class, boolean.class, String.class);
        constructor.setAccessible(true);
        return (Drawable) constructor.newInstance(original, bitmap, false, SystemThemeIcons.SEARCH);
    }
}
