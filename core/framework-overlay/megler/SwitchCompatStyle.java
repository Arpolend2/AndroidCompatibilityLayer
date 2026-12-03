package megler;

import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import android.util.Log;
import android.widget.CompoundButton;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Member;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.util.ArrayList;

/*
 * Megler: AppCompat's SwitchCompat -- and Material's SwitchMaterial and MaterialSwitch, which keep its onDraw -- drawn as
 * Aurora's Switch. SwitchCompat is the app's own class, not the framework's Switch: its onDraw (CompoundButton's, then the
 * track and the thumb) is hooked, and the hook has CompoundButton draw the text and the native switch where SwitchCompat
 * placed its drawables. Touch, drag, the checked state and accessibility stay SwitchCompat's. Anything not recognised --
 * a class R8 renamed or reshaped, the on/off text inside the thumb -- keeps SwitchCompat's own drawing.
 */
final class SwitchCompatStyle {
    static final String[] CLASSES = {
        "androidx.appcompat.widget.SwitchCompat",
        "android.support.v7.widget.SwitchCompat",
    };
    private static boolean sKeptLogged;

    final Method onDraw;
    private final Field first, second;
    private final Field[] layouts;
    private final Method showText;
    Method original;

    private SwitchCompatStyle(Method onDraw, Field first, Field second, Field[] layouts, Method showText) {
        this.onDraw = onDraw;
        this.first = first;
        this.second = second;
        this.layouts = layouts;
        this.showText = showText;
    }

    static void install(ClassLoader loader) {
        for (String name : CLASSES) install(loader, name);
    }

    private static void install(ClassLoader loader, String name) {
        Class<?> type;
        try {
            type = Class.forName(name, false, loader);
        } catch (ClassNotFoundException | LinkageError absent) {
            return;
        }
        Member hooked = null;
        try {
            SwitchCompatStyle style = schema(type);
            if (style == null) {
                kept("unrecognised " + name);
                return;
            }
            Method callback = SwitchCompatStyle.class.getDeclaredMethod("callback", Object[].class);
            style.original = Hooks.hook0(style, style.onDraw, callback);
            if (style.original == null) {
                kept("hook unavailable");
                return;
            }
            hooked = style.onDraw;
            style.original.setAccessible(true);
            Log.i("AuroraStyle", "ACL aurora-style: switchcompat hook ready");
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            if (hooked != null && !Hooks.unhook0(hooked))
                Log.e("AuroraStyle", "ACL aurora-style: switchcompat hook cleanup failed");
            kept(failure.getClass().getSimpleName());
        }
    }

    /** The class's own onDraw and its two drawables (the track and the thumb, in either order); null when it differs. */
    static SwitchCompatStyle schema(Class<?> type) throws ReflectiveOperationException {
        if (!CompoundButton.class.isAssignableFrom(type)) return null;
        Method onDraw;
        try {
            onDraw = type.getDeclaredMethod("onDraw", Canvas.class);
        } catch (NoSuchMethodException reshaped) {
            return null;
        }
        if (Modifier.isStatic(onDraw.getModifiers()) || Modifier.isAbstract(onDraw.getModifiers())) return null;
        ArrayList<Field> drawables = new ArrayList<>(), layouts = new ArrayList<>();
        for (Field field : type.getDeclaredFields()) {
            if (Modifier.isStatic(field.getModifiers())) continue;
            if (field.getType() == Drawable.class) drawables.add(field);
            else if (field.getType() == android.text.Layout.class) layouts.add(field);
        }
        if (drawables.size() != 2) return null;
        for (Field field : drawables) field.setAccessible(true);
        for (Field field : layouts) field.setAccessible(true);
        Method showText = null;
        try {
            showText = type.getMethod("getShowText");
            if (showText.getReturnType() != boolean.class) showText = null;
        } catch (NoSuchMethodException renamed) {
            // R8 removed or renamed it: the on/off layouts tell instead.
        }
        return new SwitchCompatStyle(onDraw, drawables.get(0), drawables.get(1),
                layouts.toArray(new Field[0]), showText);
    }

    Object callback(Object[] arguments) throws Throwable {
        Object view = arguments[0];
        Canvas canvas = (Canvas) arguments[1];
        if (draw(view, canvas)) return null;
        try {
            original.invoke(view, canvas);
        } catch (InvocationTargetException failure) {
            throw failure.getCause();
        }
        return null;
    }

    /** The native switch drawn in place of the class's own track and thumb; false when its own drawing must stay. */
    boolean draw(Object view, Canvas canvas) {
        if (!(view instanceof CompoundButton) || canvas == null) return false;
        Drawable a, b;
        try {
            if (textShown(view)) {
                kept("on/off text");
                return false;
            }
            a = (Drawable) first.get(view);
            b = (Drawable) second.get(view);
        } catch (ReflectiveOperationException | RuntimeException failure) {
            kept(failure.getClass().getSimpleName());
            return false;
        }
        if (((CompoundButton) view).meglerDrawNativeSwitch(canvas, a, b)) return true;
        kept("geometry");
        return false;
    }

    private boolean textShown(Object view) throws ReflectiveOperationException {
        if (showText != null) return (Boolean) showText.invoke(view);
        for (Field layout : layouts) if (layout.get(view) != null) return true;
        return false;
    }

    private static void kept(String reason) {
        if (sKeptLogged) return;
        sKeptLogged = true;
        Log.i("AuroraStyle", "ACL aurora-style: switchcompat kept Android: " + reason);
    }
}
