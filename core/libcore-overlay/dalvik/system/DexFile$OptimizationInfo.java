package dalvik.system;

/** Android 13's optimization query on Android 9's DexFile. The dollar in this
 * top-level name gives it the original nested class's DEX descriptor while
 * leaving DexFile itself in Android 9's libcore. The constructor and accessors
 * retain Android 9's layout; Megler interprets DEX from its APK. */
public final class DexFile$OptimizationInfo {
    private final String status;
    private final String reason;

    private DexFile$OptimizationInfo(String status, String reason) {
        this.status = status;
        this.reason = reason;
    }

    /** The synthetic accessor constructor javac gave Android 9's nested class, through which DexFile's
     * getDexFileOptimizationInfo makes one: (String, String, DexFile$1). Without it ART's verifier fails that method
     * (and a call of it throws NoSuchMethodError), and dex2oat cannot initialize DexFile for the boot image. */
    DexFile$OptimizationInfo(String status, String reason, DexFile$1 unused) {
        this(status, reason);
    }

    public String getStatus() { return status; }
    public String getReason() { return reason; }
    public boolean isVerified() { return false; }
    public boolean isOptimized() { return false; }
    public boolean isFullyCompiled() { return false; }
}
