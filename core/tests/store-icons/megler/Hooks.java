package megler;

import java.lang.reflect.Constructor;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Member;
import java.lang.reflect.Method;
import java.util.HashMap;

final class Hooks {
    static final HashMap<Member, Object[]> installed = new HashMap<>();
    static String rejected;
    static Method hook0(Object context, Member member, Method callback) throws ReflectiveOperationException {
        if (member.getName().equals(rejected)) return null;
        callback.setAccessible(true);
        Method original = member instanceof Method ? (Method) member :
                member.getDeclaringClass().getDeclaredMethod("initialize", ((Constructor<?>) member).getParameterTypes());
        installed.put(member, new Object[]{context, callback});
        return original;
    }
    static boolean unhook0(Member member) { installed.remove(member); return true; }
    static Object call(Member member, Object receiver, Object... args) throws Throwable {
        Object[] hook = installed.get(member);
        Method target = member instanceof Method ? (Method) member :
                member.getDeclaringClass().getDeclaredMethod("initialize", ((Constructor<?>) member).getParameterTypes());
        try {
            if (hook == null) return target.invoke(receiver, args);
            Object[] boxed = new Object[args.length + 1];
            boxed[0] = receiver;
            System.arraycopy(args, 0, boxed, 1, args.length);
            return ((Method) hook[1]).invoke(hook[0], new Object[]{boxed});
        } catch (InvocationTargetException failure) {
            throw failure.getCause();
        }
    }
}
