package android.os;

public final class Looper {
    public static final Looper MAIN = new Looper();
    public static final Looper TIMER = new Looper();
    public static Looper getMainLooper() { return MAIN; }
    public static Looper myLooper() { return MAIN; }
}
