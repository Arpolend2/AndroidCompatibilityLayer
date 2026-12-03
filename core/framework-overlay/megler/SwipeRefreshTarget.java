package megler;

import android.animation.Animator;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.drawable.Animatable;
import android.graphics.drawable.Drawable;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;

import java.lang.ref.WeakReference;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.util.ArrayList;
import java.util.WeakHashMap;

/** Conservative structural recognition; an uncertain match remains on the Android path. */
public final class SwipeRefreshTarget {
    private SwipeRefreshTarget() {}

    private static final WeakHashMap<Class<?>, Boolean> NESTED_PARENTS = new WeakHashMap<>();
    // Both maps are guarded by NESTED_PARENTS; shared interfaces outlive individual view classes.
    private static final WeakHashMap<Class<?>, Boolean> NESTED_INTERFACES = new WeakHashMap<>();
    private static final WeakHashMap<Class<?>, Boolean> CIRCULAR_DRAWABLES = new WeakHashMap<>();
    private static final WeakHashMap<Class<?>, Boolean> RING_TYPES = new WeakHashMap<>();
    private static final WeakHashMap<Class<?>, WeakReference<Field[]>> PARENT_FIELDS = new WeakHashMap<>();

    public static ImageView findIndicator(ViewGroup parent) {
        try {
            return findIndicatorChecked(parent);
        } catch (SecurityException | LinkageError e) {
            android.util.Log.w("AuroraStyle", "Swipe refresh recognition unavailable", e);
            return null;
        }
    }

    private static ImageView findIndicatorChecked(ViewGroup parent) {
        if (parent == null || parent.getChildCount() != 2 || !nestedParent(parent.getClass())) return null;
        ImageView indicator = null;
        int animatedChildren = 0;
        for (int i = 0; i < parent.getChildCount(); ++i) {
            View child = parent.getChildAt(i);
            if (!(child instanceof ImageView)) continue;
            Drawable drawable = ((ImageView) child).getDrawable();
            if (!(drawable instanceof Animatable)) continue;
            ++animatedChildren;
            if (!circularDrawable(drawable.getClass())) continue;
            if (indicator != null) return null;
            indicator = (ImageView) child;
        }
        if (indicator == null || animatedChildren != 1) return null;
        return hasUniqueReferences(parent, indicator, indicator.getDrawable()) ? indicator : null;
    }

    private static boolean nestedParent(Class<?> type) {
        synchronized (NESTED_PARENTS) {
            Boolean cached = NESTED_PARENTS.get(type);
            if (cached != null) return cached;
            boolean result = nestedParentChecked(type);
            NESTED_PARENTS.put(type, result);
            return result;
        }
    }

    private static boolean nestedParentChecked(Class<?> type) {
        for (Class<?> cls = type; cls != null; cls = cls.getSuperclass())
            for (Class<?> iface : cls.getInterfaces())
                if (nestedParentInterface(iface)) return true;
        return false;
    }

    private static boolean nestedParentInterface(Class<?> iface) {
        Boolean cached = NESTED_INTERFACES.get(iface);
        if (cached != null) return cached;
        boolean result = nestedParentInterfaceChecked(iface);
        NESTED_INTERFACES.put(iface, result);
        return result;
    }

    private static boolean nestedParentInterfaceChecked(Class<?> iface) {
        boolean start = false;
        boolean scroll = false;
        for (Method method : iface.getDeclaredMethods()) {
            Class<?> result = method.getReturnType();
            if (result != boolean.class && result != void.class) continue;
            Class<?>[] p = method.getParameterTypes();
            if (result == boolean.class && p.length >= 3 && p.length <= 4 &&
                    p[0] == View.class && p[1] == View.class && p[2] == int.class &&
                    (p.length == 3 || p[3] == int.class)) start = true;
            if (result == void.class && p.length >= 5 &&
                    p[0] == View.class && p[1] == int.class && p[2] == int.class &&
                    p[3] == int.class && p[4] == int.class) scroll = true;
        }
        if (start && scroll) return true;
        for (Class<?> parent : iface.getInterfaces())
            if (nestedParentInterface(parent)) return true;
        return false;
    }

    private static boolean circularDrawable(Class<?> type) {
        synchronized (CIRCULAR_DRAWABLES) {
            Boolean cached = CIRCULAR_DRAWABLES.get(type);
            if (cached != null) return cached;
            boolean result = circularDrawableChecked(type);
            CIRCULAR_DRAWABLES.put(type, result);
            return result;
        }
    }

    private static boolean circularDrawableChecked(Class<?> type) {
        boolean animator = false;
        boolean ring = false;
        for (Class<?> cls = type; cls != null && cls != Drawable.class; cls = cls.getSuperclass()) {
            for (Field field : cls.getDeclaredFields()) {
                if (Modifier.isStatic(field.getModifiers())) continue;
                Class<?> value = field.getType();
                if (Animator.class.isAssignableFrom(value)) animator = true;
                if (ringType(value)) ring = true;
            }
        }
        return animator && ring;
    }

    private static boolean ringType(Class<?> type) {
        if (type.isPrimitive() || type.isArray() || type.isInterface()) return false;
        synchronized (RING_TYPES) {
            Boolean cached = RING_TYPES.get(type);
            if (cached != null) return cached;
            boolean result = ringTypeChecked(type);
            RING_TYPES.put(type, result);
            return result;
        }
    }

    private static boolean ringTypeChecked(Class<?> type) {
        int paints = 0;
        boolean rect = false;
        boolean path = false;
        for (Field field : type.getDeclaredFields()) {
            if (Modifier.isStatic(field.getModifiers())) continue;
            Class<?> value = field.getType();
            if (Paint.class.isAssignableFrom(value)) ++paints;
            if (RectF.class.isAssignableFrom(value)) rect = true;
            if (Path.class.isAssignableFrom(value)) path = true;
        }
        return paints >= 2 && rect && path;
    }

    private static Field[] parentFields(Class<?> type) {
        synchronized (PARENT_FIELDS) {
            WeakReference<Field[]> reference = PARENT_FIELDS.get(type);
            Field[] cached = reference != null ? reference.get() : null;
            if (cached != null) return cached;
            ArrayList<Field> fields = new ArrayList<>();
            for (Class<?> cls = type; cls != null && cls != ViewGroup.class; cls = cls.getSuperclass()) {
                for (Field field : cls.getDeclaredFields()) {
                    if (Modifier.isStatic(field.getModifiers())) continue;
                    Class<?> fieldType = field.getType();
                    if (!ImageView.class.isAssignableFrom(fieldType) &&
                            !Drawable.class.isAssignableFrom(fieldType)) continue;
                    field.setAccessible(true);
                    fields.add(field);
                }
            }
            Field[] result = fields.toArray(new Field[fields.size()]);
            // Field retains its declaring class, so the value must not keep the weak key alive.
            PARENT_FIELDS.put(type, new WeakReference<>(result));
            return result;
        }
    }

    private static boolean hasUniqueReferences(ViewGroup parent, ImageView indicator, Drawable drawable) {
        int indicators = 0;
        int drawables = 0;
        try {
            for (Field field : parentFields(parent.getClass())) {
                Object value = field.get(parent);
                if (value == indicator) ++indicators;
                if (value == drawable) ++drawables;
            }
        } catch (IllegalAccessException | SecurityException e) {
            android.util.Log.w("AuroraStyle", "Swipe refresh recognition unavailable", e);
            return false;
        }
        return indicators == 1 && drawables == 1;
    }
}
