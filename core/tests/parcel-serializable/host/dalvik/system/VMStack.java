package dalvik.system;

public final class VMStack {
    public static ClassLoader caller;
    public static ClassLoader getClosestUserClassLoader() { return caller; }
}
