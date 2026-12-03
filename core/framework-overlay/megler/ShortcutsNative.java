package megler;

final class ShortcutsNative {
    private ShortcutsNative() {}
    static native void invalidate();
    static native long revision();
    static native void publish(long revision, String[] entries);
    static native String[] take();
    static native boolean valid(long request);
    static native boolean claim(long request);
    static native void finish(long request, int status);
}
