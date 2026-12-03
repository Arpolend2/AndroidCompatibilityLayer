package megler;

import java.lang.reflect.Member;
import java.lang.reflect.Method;
import java.util.HashMap;
import java.util.Map;

final class Hooks {
    static final Map<Class<?>, Object> contexts = new HashMap<>();
    static final Map<Class<?>, Method> callbacks = new HashMap<>();
    static boolean unhooked;
    static Class<?> failClass;
    static Method hook0(Object owner, Member original, Method method) {
        if (original.getDeclaringClass() == failClass) return null;
        contexts.put(original.getDeclaringClass(), owner);
        callbacks.put(original.getDeclaringClass(), method);
        try {
            return original.getDeclaringClass().getDeclaredMethod("initialize",
                ((java.lang.reflect.Constructor<?>) original).getParameterTypes());
        } catch (ReflectiveOperationException e) {
            throw new AssertionError(e);
        }
    }
    static boolean unhook0(Member original) { unhooked = true; return true; }
}
