package megler;

import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import android.util.Log;
import android.view.View;
import android.widget.ProgressBar;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.util.ArrayList;
import java.util.concurrent.ConcurrentHashMap;

/*
 * Megler: Material's LinearProgressIndicator and CircularProgressIndicator drawn as Aurora's ProgressBar, ProgressCircle
 * and BusyIndicator. Their onDraw (BaseProgressIndicator's, which draws the current Material drawable) is hooked and
 * wrapped in a native control fallback: the scene shows the Silica control, sized to the indicator's content box and
 * fed with ProgressBar's own progress, range, indeterminate and enabled state, and Material's drawing is kept only when
 * the host turns the control down. The view, its animations, accessibility and listeners stay Material's. A hidden
 * indicator (its drawable hidden), a linear track drawn right to left, a subclass with its own onDraw and a class R8
 * reshaped keep Material's drawing.
 */
final class ProgressIndicatorStyle {
    static final String LINEAR = "com.google.android.material.progressindicator.LinearProgressIndicator";
    static final String CIRCULAR = "com.google.android.material.progressindicator.CircularProgressIndicator";
    private static boolean sKeptLogged, sLinearLogged, sCircleLogged, sBusyLogged;

    final Method onDraw;
    Class<?> linear, circular;
    Method original;
    private final ConcurrentHashMap<Class<?>, Boolean> mOwnDraw = new ConcurrentHashMap<>();
    private boolean mSpecSearched;
    private Field mSpec, mInverse;
    private Method mDirection, mIndicatorSize;
    private boolean mDirectionSearched, mIndicatorSizeSearched;

    private ProgressIndicatorStyle(Method onDraw) {
        this.onDraw = onDraw;
    }

    static void install(ClassLoader loader) {
        Class<?> linear = load(loader, LINEAR), circular = load(loader, CIRCULAR);
        if (linear == null && circular == null) return;
        ArrayList<ProgressIndicatorStyle> styles;
        try {
            styles = schema(linear, circular);
        } catch (RuntimeException | LinkageError failure) {
            kept(failure.getClass().getSimpleName());
            return;
        }
        if (styles == null) {
            kept("unrecognised indicator");
            return;
        }
        Method callback;
        try {
            callback = ProgressIndicatorStyle.class.getDeclaredMethod("callback", Object[].class);
        } catch (NoSuchMethodException impossible) {
            kept("callback");
            return;
        }
        for (ProgressIndicatorStyle style : styles) {
            try {
                style.original = Hooks.hook0(style, style.onDraw, callback);
                if (style.original == null) {
                    kept("hook unavailable");
                    continue;
                }
                style.original.setAccessible(true);
                Log.i("AuroraStyle", "ACL aurora-style: material progress hook ready");
            } catch (RuntimeException | LinkageError failure) {
                if (style.original != null && !Hooks.unhook0(style.onDraw))
                    Log.e("AuroraStyle", "ACL aurora-style: material progress hook cleanup failed");
                style.original = null;
                kept(failure.getClass().getSimpleName());
            }
        }
    }

    private static Class<?> load(ClassLoader loader, String name) {
        try {
            Class<?> type = Class.forName(name, false, loader);
            return ProgressBar.class.isAssignableFrom(type) ? type : null;
        } catch (ClassNotFoundException | LinkageError absent) {
            return null;
        }
    }

    /** One style per onDraw the indicators inherit (BaseProgressIndicator's for both); null when none is found. */
    static ArrayList<ProgressIndicatorStyle> schema(Class<?> linear, Class<?> circular) {
        ArrayList<ProgressIndicatorStyle> styles = new ArrayList<>();
        for (int i = 0; i < 2; i++) {
            Class<?> type = i == 0 ? linear : circular;
            if (type == null || !ProgressBar.class.isAssignableFrom(type)) continue;
            Method onDraw = ownDraw(type, ProgressBar.class);
            if (onDraw == null) continue;
            ProgressIndicatorStyle style = null;
            for (ProgressIndicatorStyle existing : styles) if (existing.onDraw.equals(onDraw)) style = existing;
            if (style == null) styles.add(style = new ProgressIndicatorStyle(onDraw));
            if (i == 0) style.linear = type;
            else style.circular = type;
        }
        return styles.isEmpty() ? null : styles;
    }

    /** The nearest onDraw(Canvas) declared from type up to (not including) stop; null when there is none. */
    private static Method ownDraw(Class<?> type, Class<?> stop) {
        for (Class<?> c = type; c != null && c != stop && c != Object.class; c = c.getSuperclass()) {
            try {
                Method method = c.getDeclaredMethod("onDraw", Canvas.class);
                int modifiers = method.getModifiers();
                return Modifier.isStatic(modifiers) || Modifier.isAbstract(modifiers) ? null : method;
            } catch (NoSuchMethodException next) {
                // inherited
            }
        }
        return null;
    }

    Object callback(Object[] arguments) throws Throwable {
        Object view = arguments[0];
        Canvas canvas = (Canvas) arguments[1];
        boolean fallback = begin(view, canvas);
        try {
            original.invoke(view, canvas);
        } catch (InvocationTargetException failure) {
            throw failure.getCause();
        } finally {
            if (fallback) canvas.endAuroraNativeFallback();
        }
        return null;
    }

    /** Begins the native control around Material's drawing; false when Material's drawing must be shown as it is. */
    boolean begin(Object target, Canvas canvas) {
        if (canvas == null || !(target instanceof ProgressBar)) return false;
        ProgressBar view = (ProgressBar) target;
        boolean isLinear = linear != null && linear.isInstance(view);
        boolean isCircular = !isLinear && circular != null && circular.isInstance(view);
        if (!isLinear && !isCircular) return false;
        try {
            if (subclassDraws(view.getClass())) {
                kept("subclass onDraw");
                return false;
            }
            Drawable drawable = view.getCurrentDrawable();
            if (drawable == null || !drawable.isVisible() || drawable.getBounds().isEmpty()) return false;
            int left = view.getPaddingLeft(), top = view.getPaddingTop();
            int w = view.getWidth() - left - view.getPaddingRight(), h = view.getHeight() - top - view.getPaddingBottom();
            if (w <= 0 || h <= 0) return false;
            boolean indeterminate = view.isIndeterminate();
            int flags = (view.isEnabled() ? Gfx.CONTROL_ENABLED : 0) | (indeterminate ? Gfx.CONTROL_ACTIVE : 0);
            if (isLinear) {
                Boolean inverse = inverse(view);
                if (inverse == null) {
                    kept("direction unknown");
                    return false;
                }
                if (inverse) {
                    kept("right-to-left track");
                    return false;
                }
                if (!canvas.beginAuroraNativeFallback(Gfx.CONTROL_WIDGET_PROGRESS, left, top, w, h,
                        indeterminate ? 0 : fraction(view), 0, flags, 0))
                    return false;
                if (!sLinearLogged) {
                    sLinearLogged = true;
                    Log.i("AuroraStyle", "ACL aurora-style: material progress native requested: linear");
                }
                return true;
            }
            float size = Math.min(w, h);
            int preferred = indicatorSize(view);
            if (preferred > 0 && preferred < size) size = preferred;
            float x = left + (w - size) / 2f, y = top + (h - size) / 2f;
            if (indeterminate) {
                float density = view.getResources().getDisplayMetrics().density;
                if (!canvas.beginAuroraNativeFallback(Gfx.CONTROL_WIDGET_BUSY, x, y, size, size,
                        size / (density > 0 ? density : 1), 1, flags, 0))
                    return false;
                if (!sBusyLogged) {
                    sBusyLogged = true;
                    Log.i("AuroraStyle", "ACL aurora-style: material progress native requested: busy");
                }
                return true;
            }
            if (!canvas.beginAuroraNativeFallback(Gfx.CONTROL_WIDGET_PROGRESS_CIRCLE, x, y, size, size,
                    fraction(view), 0, flags, 0))
                return false;
            if (!sCircleLogged) {
                sCircleLogged = true;
                Log.i("AuroraStyle", "ACL aurora-style: material progress native requested: circle");
            }
            return true;
        } catch (ReflectiveOperationException | RuntimeException failure) {
            kept(failure.getClass().getSimpleName());
            return false;
        }
    }

    private static float fraction(ProgressBar view) {
        int min = view.getMin(), max = view.getMax();
        if (max <= min) return 0;
        float fraction = (view.getProgress() - min) / (float) (max - min);
        return fraction < 0 ? 0 : fraction > 1 ? 1 : fraction;
    }

    /** Whether a class between the view's and the hooked one draws for itself (and around the hooked drawing). */
    private boolean subclassDraws(Class<?> type) {
        Boolean known = mOwnDraw.get(type);
        if (known != null) return known;
        boolean own = false;
        for (Class<?> c = type; c != null && c != onDraw.getDeclaringClass(); c = c.getSuperclass()) {
            try {
                c.getDeclaredMethod("onDraw", Canvas.class);
                own = true;
                break;
            } catch (NoSuchMethodException next) {
                // inherited
            }
        }
        mOwnDraw.put(type, own);
        return own;
    }

    /**
     * Whether the linear track runs right to left, as LinearProgressIndicator.onLayout decides it: from
     * getIndicatorDirection() and the layout direction, else the spec's drawHorizontallyInverse (by name, or as the one
     * boolean a renamed spec of Material up to 1.12 declares); null when neither is found.
     */
    private Boolean inverse(ProgressBar view) throws ReflectiveOperationException {
        if (!mDirectionSearched) {
            mDirectionSearched = true;
            try {
                Method method = linear.getMethod("getIndicatorDirection");
                if (method.getReturnType() == int.class) mDirection = method;
            } catch (NoSuchMethodException removed) {
                // R8 removed it: the spec may still tell.
            }
        }
        if (mDirection != null) {
            int direction = (Integer) mDirection.invoke(view);
            boolean rtl = view.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL;
            return direction == 1 || direction == 2 && rtl || direction == 3 && !rtl;
        }
        if (!mSpecSearched) {
            mSpecSearched = true;
            findSpec(view);
        }
        if (mSpec != null) {
            Object spec = mSpec.get(view);
            if (spec != null && mInverse.getDeclaringClass().isInstance(spec)) return mInverse.getBoolean(spec);
        }
        return null;
    }

    private void findSpec(ProgressBar view) throws IllegalAccessException {
        for (Class<?> c = view.getClass(); c != null && c != ProgressBar.class; c = c.getSuperclass()) {
            for (Field field : c.getDeclaredFields()) {
                Class<?> type = field.getType();
                if (Modifier.isStatic(field.getModifiers()) || type.isPrimitive() || type.isInterface() || type.isArray())
                    continue;
                field.setAccessible(true);
                Object value = field.get(view);
                if (value == null || value.getClass() == type || !type.isAssignableFrom(value.getClass())
                        || !linearSpec(value.getClass()))
                    continue;
                Field flag = null, named = null;
                int flags = 0;
                for (Field candidate : value.getClass().getDeclaredFields()) {
                    if (Modifier.isStatic(candidate.getModifiers()) || candidate.getType() != boolean.class) continue;
                    if (candidate.getName().equals("drawHorizontallyInverse")) named = candidate;
                    flag = candidate;
                    flags++;
                }
                if (named != null) flag = named;
                else if (flags != 1) continue;
                flag.setAccessible(true);
                mSpec = field;
                mInverse = flag;
                return;
            }
        }
    }

    /** A spec class: no View, Drawable or Runnable, and int fields besides the boolean (the track's sizes). */
    private static boolean linearSpec(Class<?> type) {
        if (View.class.isAssignableFrom(type) || Drawable.class.isAssignableFrom(type) || Runnable.class.isAssignableFrom(type))
            return false;
        for (Field field : type.getDeclaredFields())
            if (!Modifier.isStatic(field.getModifiers()) && field.getType() == int.class) return true;
        return false;
    }

    private int indicatorSize(ProgressBar view) throws ReflectiveOperationException {
        if (!mIndicatorSizeSearched) {
            mIndicatorSizeSearched = true;
            try {
                Method method = circular.getMethod("getIndicatorSize");
                if (method.getReturnType() == int.class) mIndicatorSize = method;
            } catch (NoSuchMethodException removed) {
                // R8 removed it: the content box is the indicator.
            }
        }
        return mIndicatorSize != null ? (Integer) mIndicatorSize.invoke(view) : 0;
    }

    private static void kept(String reason) {
        if (sKeptLogged) return;
        sKeptLogged = true;
        Log.i("AuroraStyle", "ACL aurora-style: material progress kept Android: " + reason);
    }
}
