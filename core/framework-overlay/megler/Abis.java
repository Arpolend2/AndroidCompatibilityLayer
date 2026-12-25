package megler;

/**
 * The processor's ABIs as this layer runs an app's native code: 32-bit ARM's on the phone (armeabi-v7a, and the older
 * armeabi, which every ARMv7 runs), or the core's own on desktop Windows. An x86_64 package with the translation
 * runtime also advertises arm64-v8a for APK selection. The primary ABI comes from libcore's os.arch.
 */
public final class Abis {
    /** The one an app's libraries are loaded for (Build.CPU_ABI). */
    public static final String PRIMARY;
    /** Build.CPU_ABI2: armeabi on the phone; none on the desktop's processors. */
    public static final String SECOND;
    /** Build.SUPPORTED_ABIS, and of them those of 32 and of 64 bits. */
    public static final String[] ALL, ALL_32, ALL_64;
    /** Whether the process's code is 64-bit (Process.is64Bit). */
    public static final boolean IS_64;

    static {
        String arch = System.getProperty("os.arch", "");
        if (arch.equals("x86_64") || arch.equals("amd64")) PRIMARY = "x86_64";
        else if (arch.equals("aarch64") || arch.equals("arm64")) PRIMARY = "arm64-v8a";
        else if (arch.equals("x86") || arch.matches("i[3-6]86")) PRIMARY = "x86";
        else PRIMARY = "armeabi-v7a";
        boolean arm = PRIMARY.equals("armeabi-v7a");
        SECOND = arm ? "armeabi" : "";
        if (arm) ALL = new String[] { "armeabi-v7a", "armeabi" };
        else if (PRIMARY.equals("x86_64") && Boolean.getBoolean("megler.arm64Translation"))
            ALL = new String[] { PRIMARY, "arm64-v8a" };
        else ALL = new String[] { PRIMARY };
        IS_64 = PRIMARY.equals("x86_64") || PRIMARY.equals("arm64-v8a");
        ALL_64 = IS_64 ? ALL : new String[0];
        ALL_32 = IS_64 ? new String[0] : ALL;
    }

    private Abis() {}
}
