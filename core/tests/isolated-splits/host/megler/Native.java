package megler;

import dalvik.system.PathClassLoader;

public final class Native {
    private static final String DIR = "/data/app/splitfixture/";
    public static String dataDir() { return "/data/user/0/splitfixture"; }
    public static int[] isolatedSplitGraph() {
        return Boolean.getBoolean("fixture.shared") ? null : new int[] {1, 3, 0, 3, 0, -1, 1, -1};
    }
    public static String[] splitPaths() {
        return new String[] {DIR + "split_child.apk", DIR + "split_config.feature.apk", DIR + "split_config.base.apk", DIR + "split_feature.apk"};
    }
    public static boolean isolatedSplitLoaded(int index, ClassLoader loader) {
        return loader instanceof PathClassLoader && ((PathClassLoader) loader).path.equals(splitPaths()[index]);
    }
}
