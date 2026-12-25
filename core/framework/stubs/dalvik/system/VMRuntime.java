package dalvik.system;

/** Compile-time shape of Android's VMRuntime, supplied by the Android root at runtime (libcore's, its natives dvm/mg_dvm_art.c). */
public final class VMRuntime {
    private VMRuntime() {}
    public static VMRuntime getRuntime() { return null; }
    /** The app's targetSdkVersion, which libcore's compatibility checks read (Runtime.loadLibrary's, Collections.sort's). */
    public synchronized void setTargetSdkVersion(int targetSdkVersion) {}
    public synchronized int getTargetSdkVersion() { return 0; }
}
