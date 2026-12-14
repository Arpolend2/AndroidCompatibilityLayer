// A stand-in for the core's megler.Native, for SpeechTest on a desktop JVM.
package megler;

public final class Native {
    public static volatile String voices;
    public static long uptimeNanos() { return System.nanoTime(); }
    public static long elapsedNanos() { return System.nanoTime(); }
    public static int screenWidth() { return 1280; }
    public static int screenHeight() { return 800; }
    public static void log(int p, String t, String m) { System.out.println(t + ": " + m); }
    public static String speechVoices() { return voices; }
    public static short[] speechSynthesize(String voice, String ssml, int[] info) { info[0] = 2; return null; }
    public static void speechStop() {}
    public static byte[] readApkFile(int which, String name) { return null; }
    public static String packageName() { return "test.app"; }
    public static String dataDir() { return "/tmp/test.app"; }
    public static String apkPath() { return "/tmp/test.apk"; }
    public static String[] splitPaths() { return new String[0]; }
}
