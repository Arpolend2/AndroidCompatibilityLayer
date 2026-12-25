// Overlay of core/framework/src/android/os/Process.java (tools/build-framework.sh).
// It differs in is64Bit: the process's own width (megler/Abis.java), 64 bits for desktop Windows' x86_64 and ARM64, and
// false on the phone. The process is a 32-bit ARM one on Windows 10 Mobile, as Build (overlaid) says with
// SUPPORTED_ABIS = { armeabi-v7a, armeabi }; the original, written for 64-bit iOS, said true. SoLoader (Facebook's, in
// WhatsApp and React Native apps) keeps of Build.SUPPORTED_ABIS those of the process's width, which it asks
// Process.is64Bit (SysUtil.MarshmallowSysdeps): told 64 bits, it kept none of the two 32-bit ones, and WhatsApp ended at
// its start with "No supported ABIs found on this device" (package 270). And in myProcessName, which names the process of
// the code that asks, as Application.getProcessName does (overlaid). Thread priorities address live Java threads by
// myTid(), without treating those IDs as host thread IDs. And in killProcess, which ends nothing when
// Google Play services' own code asks it or the pid is not the process's, and says who ended the app. Everything else is
// the original's, unchanged except that an opt-in shared microG client uses its manager-assigned UID.
package android.os;

public class Process {
    public static final int THREAD_PRIORITY_DEFAULT = 0, THREAD_PRIORITY_BACKGROUND = 10, THREAD_PRIORITY_DISPLAY = -4,
        THREAD_PRIORITY_URGENT_DISPLAY = -8, THREAD_PRIORITY_AUDIO = -16, THREAD_PRIORITY_URGENT_AUDIO = -19, THREAD_PRIORITY_FOREGROUND = -2;
    /* The app's, 4242, or for code of one of its other processes that process's own (megler.Processes.currentPid). */
    public static int myPid() { return megler.Processes.currentPid(); }
    /** the calling thread id: one per thread, as gettid() gives (the main thread is the process id) */
    public static int myTid() { long id = Thread.currentThread().getId(); return id == 1 ? 4242 : 4242 + (int) id; }
    public static int myUid() {
        int uid = megler.SharedMicrogIdentity.clientUid();
        return uid >= 0 ? uid : 10100;
    }
    public static void setThreadPriority(int p) { megler.Native.threadNice(p); }
    public static void setThreadPriority(int tid, int p) {
        if (tid == 0 || tid == myTid()) {
            setThreadPriority(p);
        } else {
            Thread target = threadOf(tid);
            if (target != null) megler.Native.threadPriority(target, p, true);
        }
    }
    public static int getThreadPriority(int tid) {
        if (tid == 0 || tid == myTid()) return megler.Native.threadPriority(null, 0, false);
        Thread target = threadOf(tid);
        return target == null ? 0 : megler.Native.threadPriority(target, 0, false);
    }
    private static Thread threadOf(int tid) {
        long id = tid == 4242 ? 1 : (long) tid - 4242;
        if (id <= 0) return null;
        ThreadGroup group = Thread.currentThread().getThreadGroup();
        if (group == null) return null;
        while (group.getParent() != null) group = group.getParent();
        for (int size = group.activeCount() + 32; ; size *= 2) {
            Thread[] threads = new Thread[size];
            int count = group.enumerate(threads, true);
            for (int i = 0; i < count; i++) {
                if (threads[i] != null && threads[i].getId() == id) return threads[i];
            }
            if (count < size) return null;
        }
    }
    /*
     * Google Play services' own code in an app's process (megler.MicroG) ends what it takes for its own process to start again
     * with its modules changed (ChimeraModuleLdr: "Module config changed, forcing restart due to module ..."). On Android
     * that is GmsCore's process; here it is the app's, and WhatsApp closed under its first screen two seconds after Google
     * Play services had loaded a new module (690, a Lumia 650). Their call ends nothing here: the app goes on, and its next
     * start has their new modules. A pid other than the process's names no process here. Who ends the app is in the log.
     *
     * The app's own call ends the process there and then and does not return, as Android's (a SIGKILL): the code after it
     * is written to never run. Returning from it, with the app only asked to finish, left libGDX's AndroidGraphics.pause
     * in its loop -- "waiting for pause synchronization took too long; assuming deadlock and killing", killProcess, wait
     * four seconds, again -- on the main thread, which then could not finish anything: Age of History II asked 5300
     * times in six hours in the background (699, a Lumia 950 XL).
     */
    public static void killProcess(int pid) {
        /* (Another process of the app's, a Gecko child's or a Chrome renderer's: it ends, and the app goes on, as on Android.) */
        if (megler.Processes.kill(pid)) return;
        if (pid != 4242) {
            android.util.Log.w("Megler", "Process.killProcess(" + pid + "): no process of that id here; nothing ended");
            return;
        }
        if (megler.MicroG.calledByHosted()) {
            android.util.Log.w("Megler", "Process.killProcess: Google Play services' own code ends their process to start them again; "
                + "here that process is the app's, which goes on", new Throwable("asked here"));
            return;
        }
        android.util.Log.i("Megler", "Process.killProcess: the app ends its process", new Throwable("asked here"));
        /* (halt, not exit: no shutdown hooks, as a killed process runs none.) */
        Runtime.getRuntime().halt(0);
    }
    /* when the process started: the first use of this class, early in the app's start */
    private static final long START_NANOS = System.nanoTime(), START_ELAPSED = SystemClock.elapsedRealtime(), START_UPTIME = SystemClock.uptimeMillis();
    /* (On desktop Windows the process is of the processor's own width: x86_64's and ARM64's are 64-bit; megler/Abis.java.) */
    public static boolean is64Bit() { return megler.Abis.IS_64; }
    /**
     * The process of the code that asks, as Application.getProcessName (overlaid): the own scope's (megler.Processes.own: the
     * package's name, as Android names an app's main process, or the one of the activity the app was started for), or for code
     * of another Android process of the app's -- a class scope of its own here (megler.Processes) -- that process's.
     */
    public static String myProcessName() { return megler.Processes.current(); }
    /* Whether the code that asks runs in one of the app's isolated processes (android:isolatedProcess; megler.Processes). */
    public static boolean isIsolated() { return megler.Processes.currentIsolated(); }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public static final int AUDIOSERVER_UID = 1041;
    public static final int BLUETOOTH_UID = 1002;
    public static final int CAMERASERVER_UID = 1047;
    public static final int CLAT_UID = 1029;
    public static final int CREDSTORE_UID = 1076;
    public static final int DNS_TETHER_UID = 1052;
    public static final int DRM_UID = 1019;
    public static final int EXTERNAL_STORAGE_GID = 1077;
    public static final int EXT_DATA_RW_GID = 1078;
    public static final int EXT_OBB_RW_GID = 1079;
    public static final int FIRST_APPLICATION_CACHE_GID = 20000;
    public static final int FIRST_APPLICATION_UID = 10000;
    public static final int FIRST_APP_ZYGOTE_ISOLATED_UID = 90000;
    public static final int FIRST_ISOLATED_UID = 99000;
    public static final int FIRST_SDK_SANDBOX_UID = 20000;
    public static final int FIRST_SHARED_APPLICATION_GID = 50000;
    public static final int FSVERITY_CERT_UID = 1075;
    public static final int INCIDENTD_UID = 1067;
    public static final int INET_GID = 3003;
    public static final int INVALID_PID = -1;
    public static final int INVALID_UID = -1;
    public static final int KEYSTORE_UID = 1017;
    public static final int LAST_APPLICATION_CACHE_GID = 29999;
    public static final int LAST_APPLICATION_UID = 19999;
    public static final int LAST_APP_ZYGOTE_ISOLATED_UID = 98999;
    public static final int LAST_ISOLATED_UID = 99999;
    public static final int LAST_SDK_SANDBOX_UID = 29999;
    public static final int LAST_SHARED_APPLICATION_GID = 59999;
    public static final int LOG_UID = 1007;
    public static final int MEDIA_RW_GID = 1023;
    public static final int MEDIA_UID = 1013;
    public static final int NETWORK_STACK_UID = 1073;
    public static final int NFC_UID = 1027;
    public static final int NOBODY_UID = 9999;
    public static final int NUM_UIDS_PER_APP_ZYGOTE = 100;
    public static final int OTA_UPDATE_UID = 1061;
    public static final int PACKAGE_INFO_GID = 1032;
    public static final int PHONE_UID = 1001;
    public static final int PROC_CHAR = 2048;
    public static final int PROC_COMBINE = 256;
    public static final int PROC_NEWLINE_TERM = 10;
    public static final int PROC_OUT_FLOAT = 16384;
    public static final int PROC_OUT_LONG = 8192;
    public static final int PROC_OUT_STRING = 4096;
    public static final int PROC_PARENS = 512;
    public static final int PROC_QUOTES = 1024;
    public static final int PROC_SPACE_TERM = 32;
    public static final int PROC_TAB_TERM = 9;
    public static final int PROC_TERM_MASK = 255;
    public static final int PROC_ZERO_TERM = 0;
    public static final int ROOT_UID = 0;
    public static final int SCHED_BATCH = 3;
    public static final int SCHED_FIFO = 1;
    public static final int SCHED_IDLE = 5;
    public static final int SCHED_OTHER = 0;
    public static final int SCHED_RESET_ON_FORK = 1073741824;
    public static final int SCHED_RR = 2;
    public static final int SDCARD_RW_GID = 1015;
    public static final int SDK_SANDBOX_VIRTUAL_UID = 1090;
    public static final int SE_UID = 1068;
    public static final int SHARED_RELRO_UID = 1037;
    public static final int SHARED_USER_GID = 9997;
    public static final int SHELL_UID = 2000;
    public static final int SIGNAL_DEFAULT = 0;
    public static final int SIGNAL_KILL = 9;
    public static final int SIGNAL_QUIT = 3;
    public static final int SIGNAL_USR1 = 10;
    public static final int STATSD_UID = 1066;
    public static final int SYSTEM_UID = 1000;
    public static final int THREAD_GROUP_AUDIO_APP = 3;
    public static final int THREAD_GROUP_AUDIO_SYS = 4;
    public static final int THREAD_GROUP_BACKGROUND = 0;
    public static final int THREAD_GROUP_DEFAULT = -1;
    public static final int THREAD_GROUP_FOREGROUND = 1;
    public static final int THREAD_GROUP_FOREGROUND_WINDOW = 8;
    public static final int THREAD_GROUP_RESTRICTED = 7;
    public static final int THREAD_GROUP_RT_APP = 6;
    public static final int THREAD_GROUP_SYSTEM = 2;
    public static final int THREAD_GROUP_TOP_APP = 5;
    public static final int THREAD_PRIORITY_LESS_FAVORABLE = 1;
    public static final int THREAD_PRIORITY_LOWEST = 19;
    public static final int THREAD_PRIORITY_MORE_FAVORABLE = -1;
    public static final int THREAD_PRIORITY_TOP_APP_BOOST = -10;
    public static final int THREAD_PRIORITY_VIDEO = -10;
    public static final int UWB_UID = 1083;
    public static final int VPN_UID = 1016;
    public static final int WEBVIEW_ZYGOTE_UID = 1053;
    public static final int WIFI_UID = 1010;
    public static final int ZYGOTE_POLICY_FLAG_BATCH_LAUNCH = 2;
    public static final int ZYGOTE_POLICY_FLAG_EMPTY = 0;
    public static final int ZYGOTE_POLICY_FLAG_LATENCY_SENSITIVE = 1;
    public static final int ZYGOTE_POLICY_FLAG_NATIVE_PROCESS = 8;
    public static final int ZYGOTE_POLICY_FLAG_SYSTEM_PROCESS = 4;
    public static void checkPid(int p0) {}
    public static void checkTid(int p0, int p1) {}
    public static int createProcessGroup(int p0, int p1) { return 0; }
    public static void freezeCgroupUid(int p0, boolean p1) {}
    public static long getAdvertisedMem() { return 0L; }
    public static int getAppUidForSdkSandboxUid(int p0) { return 0; }
    /** CPU time the process has used, in ms: never 0 once it runs (obfuscated code compares it with 0) */
    public static long getElapsedCpuTime() { return Math.max(1L, (System.nanoTime() - START_NANOS) / 2000000L + 1); }
    public static int[] getExclusiveCores() { return new int[0]; }
    public static long getFreeMemory() { return 0L; }
    public static int getGidForName(String name) {
        if (name == null) return -1;
        switch (name) { case "root": return 0; case "system": return 1000; case "sdcard_rw": return 1015; case "media_rw": return 1023; case "inet": return 3003; case "everybody": return 9997; default: return -1; }
    }
    public static long getMemAvailable() { return 0L; }
    public static long getMemFree() { return 0L; }
    public static int getParentPid(int p0) { return 0; }
    public static int[] getPids(java.lang.String p0, int[] p1) { return null; }
    public static int[] getPidsForCommands(java.lang.String[] p0) { return null; }
    public static int getProcessGroup(int p0) { return 0; }
    public static long getPss(int p0) { return 0L; }
    public static long[] getRss(int p0) { return null; }
    public static long[] getSchedAffinity(int p0) { return null; }
    public static int getSdkSandboxUidForAppUid(int p0) { return 0; }
    public static long getStartElapsedRealtime() { return START_ELAPSED; }
    public static long getStartRequestedElapsedRealtime() { return START_ELAPSED; }
    public static long getStartRequestedUptimeMillis() { return START_UPTIME; }
    public static long getStartUptimeMillis() { return START_UPTIME; }
    public static int getThreadGroupLeader(int p0) { return 0; }
    public static int getThreadScheduler(int p0) { return 0; }
    public static long getTotalMemory() { return 0L; }
    public static int getUidForName(String name) { return name == null ? -1 : "root".equals(name) ? 0 : "system".equals(name) ? 1000 : -1; }
    public static int getUidForPid(int p0) { return 0; }
    public static boolean isApplicationUid(int uid) { int a = uid % 100000; return a >= 10000 && a <= 19999; }
    public static boolean isCoreUid(int p0) { return false; }
    public static boolean isIsolated(int p0) { return false; }
    public static boolean isIsolatedUid(int p0) { return false; }
    public static boolean isProcessFrozen(int p0, int p1) { return false; }
    public static boolean isSdkSandbox() { return false; }
    public static boolean isSdkSandboxUid(int p0) { return false; }
    public static boolean isThreadInProcess(int p0, int p1) { return false; }
    public static int killProcessGroup(int p0, int p1) { return 0; }
    public static void killProcessQuiet(int p0) {}
    public static int myPpid() { return 0; }
    public static android.os.UserHandle myUserHandle() { return new android.os.UserHandle(0); }
    public static java.io.FileDescriptor openPidFd(int p0, int p1) { return null; }
    public static boolean parseProcLine(byte[] p0, int p1, int p2, int[] p3, java.lang.String[] p4, long[] p5, float[] p6) { return false; }
    public static boolean readProcFile(java.lang.String p0, int[] p1, java.lang.String[] p2, long[] p3, float[] p4) { return false; }
    public static void readProcLines(java.lang.String p0, java.lang.String[] p1, long[] p2) {}
    public static void removeAllProcessGroups() {}
    public static void sendSignal(int p0, int p1) {}
    public static void sendSignalQuiet(int p0, int p1) {}
    public static boolean sendSignalToProcessGroup(int p0, int p1, int p2) { return false; }
    public static void setArgV0(java.lang.String p0) {}
    public static void setCanSelfBackground(boolean p0) {}
    public static int setGid(int p0) { return 0; }
    public static void setProcessFrozen(int p0, int p1, boolean p2) {}
    public static void setProcessGroup(int p0, int p1) {}
    public static void setStartTimes(long p0, long p1, long p2, long p3) {}
    public static void setThreadGroup(int p0, int p1) {}
    public static void setThreadGroupAndCpuset(int p0, int p1) {}
    public static void setThreadScheduler(int p0, int p1, int p2) {}
    public static int setUid(int p0) { return 0; }
    public static android.os.Process.ProcessStartResult start(java.lang.String p0, java.lang.String p1, int p2, int p3, int[] p4, int p5, int p6, int p7, java.lang.String p8, java.lang.String p9, java.lang.String p10, java.lang.String p11, java.lang.String p12, java.lang.String p13, int p14, boolean p15, long[] p16, java.util.Map p17, java.util.Map p18, boolean p19, boolean p20, boolean p21, long p22, java.lang.String[] p23) { return null; }
    public static android.os.Process.ProcessStartResult startWebView(java.lang.String p0, java.lang.String p1, int p2, int p3, int[] p4, int p5, int p6, int p7, java.lang.String p8, java.lang.String p9, java.lang.String p10, java.lang.String p11, java.lang.String p12, java.lang.String p13, long[] p14, long p15, java.lang.String[] p16) { return null; }
    public static boolean supportsPidFd() { return false; }
    public static boolean supportsProcesses() { return true; }
    public static int toSdkSandboxUid(int p0) { return 0; }
    public static void waitForProcessDeath(int p0, int p1) {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class ProcessStartResult {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public int pid;
        public boolean usingWrapper;
        public ProcessStartResult() {}
    }
    // ---- end of generated nested classes
}
