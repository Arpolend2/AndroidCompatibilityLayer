package megler;

import android.app.Activity;
import android.util.Log;
import java.lang.ref.WeakReference;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.util.ArrayList;
import java.util.List;

final class ComposeNavigation {
    private static final String NAV_BACK_STACK = "androidx.navigation3.runtime.NavBackStack";
    private static final String NAV_CONTROLLER = "androidx.navigation.NavController";
    private static final String STORE_PREFIX = "com.aurora.store.compose.navigation.";
    private static final ArrayList<Candidate> stacks = new ArrayList<>();
    private static volatile boolean active;
    private static volatile boolean invalidatePending;
    private static boolean ambiguousLastFrame;
    private Method original;
    private final Source source;

    private interface Source {
        List<?> read(Object instance) throws ReflectiveOperationException;
    }

    private static final Source LIST = instance -> (List<?>) instance;

    private static final class Candidate {
        final WeakReference<Object> instance;
        final Source source;
        Candidate(Object value, Source source) {
            instance = new WeakReference<>(value);
            this.source = source;
        }
    }

    private ComposeNavigation(Source source) {
        this.source = source;
    }

    private static final ComposeBackStackTracker tracker = new ComposeBackStackTracker(
        new ComposeBackStackTracker.Listener() {
            public long push(Object owner) {
                Activity activity = (Activity) owner;
                ViewRoot.FragmentFrame before = ViewRoot.beforeFragmentNavigation(activity);
                return ViewRoot.afterFragmentNavigation(activity, before, true);
            }
            public void pop(Object owner, long token) {
                ViewRoot.afterFragmentPop((Activity) owner, token);
            }
            public void reset(Object owner) {
                ViewRoot.afterFragmentNavigation((Activity) owner, null, false);
            }
        });

    static void install(ClassLoader loader) {
        installNavigation3(loader);
        installNavigation2(loader);
    }

    private static void installNavigation3(ClassLoader loader) {
        try {
            Class<?> type;
            try {
                type = Class.forName(NAV_BACK_STACK, false, loader);
            } catch (ClassNotFoundException e) {
                if (!"com.aurora.store".equals(Native.packageName())) return;
                type = findStoreStack(loader);
            }
            Constructor<?> constructor;
            if (type == null || !List.class.isAssignableFrom(type) ||
                    (constructor = backingConstructor(type)) == null) {
                Log.w("Megler", "Back preview: Compose navigation not identified");
                return;
            }
            hook(constructor, LIST);
        } catch (ReflectiveOperationException | LinkageError | RuntimeException e) {
            Log.w("Megler", "Back preview: Compose navigation unavailable (" + e.getClass().getName() + ")");
        }
    }

    private static void installNavigation2(ClassLoader loader) {
        try {
            Class<?> type = Class.forName(NAV_CONTROLLER, false, loader);
            Class<?> context = Class.forName("android.content.Context");
            Class<?> flow = Class.forName("kotlinx.coroutines.flow.StateFlow", false, loader);
            Constructor<?> constructor = type.getDeclaredConstructor(context);
            Method current = type.getMethod("getCurrentBackStack");
            Method value = flow.getMethod("getValue");
            if (!flow.isAssignableFrom(current.getReturnType())) return;
            hook(constructor, instance -> {
                Object state = current.invoke(instance);
                Object entries = state != null ? value.invoke(state) : null;
                if (!(entries instanceof List))
                    throw new IllegalStateException("navigation back stack unavailable");
                return (List<?>) entries;
            });
        } catch (ClassNotFoundException | NoSuchMethodException e) {
            // This app does not expose a compatible Navigation 2 controller.
        } catch (ReflectiveOperationException | LinkageError | RuntimeException e) {
            Log.w("Megler", "Back preview: Compose navigation unavailable (" + e.getClass().getName() + ")");
        }
    }

    private static void hook(Constructor<?> constructor, Source source) throws ReflectiveOperationException {
        ComposeNavigation observer = new ComposeNavigation(source);
        Method callback = ComposeNavigation.class.getDeclaredMethod("callback", Object[].class);
        observer.original = Hooks.hook0(observer, constructor, callback);
        if (observer.original == null) {
            Log.w("Megler", "Back preview: Compose navigation hook unavailable");
            return;
        }
        try {
            observer.original.setAccessible(true);
        } catch (RuntimeException failure) {
            if (!Hooks.unhook0(constructor))
                Log.e("Megler", "Back preview: could not remove incomplete Compose hook");
            throw failure;
        }
        active = true;
        Log.i("Megler", "Back preview: Compose navigation observer ready");
    }

    private static Constructor<?> backingConstructor(Class<?> type) {
        Constructor<?> found = null;
        for (Constructor<?> constructor : type.getDeclaredConstructors()) {
            Class<?>[] params = constructor.getParameterTypes();
            if (params.length != 1 || !List.class.isAssignableFrom(params[0])) continue;
            boolean backing = false;
            for (Field field : type.getDeclaredFields()) {
                if (!Modifier.isStatic(field.getModifiers()) && field.getType() == params[0]) backing = true;
            }
            if (!backing) continue;
            if (found != null) return null;
            found = constructor;
        }
        return found;
    }

    private static Class<?> findStoreStack(ClassLoader loader) throws ReflectiveOperationException {
        Class<?> dex = Class.forName("dalvik.system.DexFile");
        Method names = null;
        for (Method method : dex.getDeclaredMethods()) {
            Class<?>[] params = method.getParameterTypes();
            if (method.getName().equals("getClassNameList") && Modifier.isStatic(method.getModifiers()) &&
                    params.length == 1 && !params[0].isPrimitive() && method.getReturnType() == String[].class) {
                if (names != null) return null;
                names = method;
            }
        }
        if (names == null) return null;
        names.setAccessible(true);
        String[] classes = (String[]) names.invoke(null, new Object[]{null});
        if (classes == null) return null;
        Class<?> screen = Class.forName(STORE_PREFIX + "Screen", false, loader);
        Class<?> found = null;
        for (String name : classes) {
            if (name == null || !name.startsWith(STORE_PREFIX)) continue;
            Class<?> type = Class.forName(name, false, loader);
            for (Field field : type.getDeclaredFields()) {
                Class<?> candidate = field.getType();
                if (!List.class.isAssignableFrom(candidate) || backingConstructor(candidate) == null ||
                        !hasScreenPush(candidate, screen)) continue;
                if (found != null && found != candidate) return null;
                found = candidate;
            }
        }
        return found;
    }

    private static boolean hasScreenPush(Class<?> type, Class<?> screen) {
        int matches = 0;
        for (Method method : type.getDeclaredMethods()) {
            Class<?>[] params = method.getParameterTypes();
            if (!Modifier.isStatic(method.getModifiers()) && method.getReturnType() == Void.TYPE &&
                    params.length == 1 && params[0].isInterface() && params[0].isAssignableFrom(screen)) matches++;
        }
        return matches == 1;
    }

    Object callback(Object[] arguments) throws Throwable {
        Object receiver = arguments[0];
        Object[] parameters = new Object[arguments.length - 1];
        System.arraycopy(arguments, 1, parameters, 0, parameters.length);
        try {
            original.invoke(receiver, parameters);
        } catch (InvocationTargetException e) {
            throw e.getCause();
        }
        if (active) {
            try {
                synchronized (stacks) {
                    for (int i = stacks.size() - 1; i >= 0; i--) {
                        Object candidate = stacks.get(i).instance.get();
                        if (candidate == null) stacks.remove(i);
                        else if (candidate == receiver) return null;
                    }
                    stacks.add(new Candidate(receiver, source));
                }
            } catch (RuntimeException | LinkageError e) {
                active = false;
                invalidatePending = true;
                Log.w("Megler", "Back preview: Compose navigation observer stopped (" + e.getClass().getName() + ")");
            }
        }
        return null;
    }

    static void beforeFrame(Activity activity) {
        if (invalidatePending) {
            invalidatePending = false;
            tracker.invalidate(activity);
        }
        if (!active) return;
        if (activity == null) {
            tracker.forget();
            return;
        }
        try {
            Object only = null;
            Source source = null;
            boolean ambiguous = false;
            synchronized (stacks) {
                for (int i = stacks.size() - 1; i >= 0; i--) {
                    Candidate entry = stacks.get(i);
                    Object candidate = entry.instance.get();
                    if (candidate == null) stacks.remove(i);
                    else if (only == null) {
                        only = candidate;
                        source = entry.source;
                    }
                    else if (only != candidate) ambiguous = true;
                }
            }
            if (ambiguous) {
                if (!ambiguousLastFrame)
                    Log.w("Megler", "Back preview: Compose navigation ambiguous");
                ambiguousLastFrame = true;
                tracker.invalidate(activity);
                return;
            }
            ambiguousLastFrame = false;
            List<?> values = only != null ? source.read(only) : null;
            tracker.beforeFrame(activity, only, values);
        } catch (ReflectiveOperationException | RuntimeException | LinkageError e) {
            active = false;
            Log.w("Megler", "Back preview: Compose navigation observer stopped (" + e.getClass().getName() + ")");
            tracker.invalidate(activity);
        }
    }
}
