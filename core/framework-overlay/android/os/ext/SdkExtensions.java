package android.os.ext;

import android.os.Build.VERSION_CODES;
import java.util.Collections;
import java.util.HashMap;
import java.util.Map;

public class SdkExtensions {
    public static final int AD_SERVICES = 1000000;
    private static final int ANDROID_14_LEVEL = 7;
    private static final Map<Integer, Integer> VERSIONS;

    static {
        Map<Integer, Integer> versions = new HashMap<>();
        versions.put(VERSION_CODES.R, ANDROID_14_LEVEL);
        versions.put(VERSION_CODES.S, ANDROID_14_LEVEL);
        versions.put(VERSION_CODES.TIRAMISU, ANDROID_14_LEVEL);
        versions.put(VERSION_CODES.UPSIDE_DOWN_CAKE, ANDROID_14_LEVEL);
        versions.put(AD_SERVICES, 0);
        VERSIONS = Collections.unmodifiableMap(versions);
    }

    protected SdkExtensions() {}

    public static int getExtensionVersion(int extension) {
        if (extension < VERSION_CODES.R)
            throw new IllegalArgumentException(extension + " does not have extensions");
        return VERSIONS.getOrDefault(extension, 0);
    }

    public static Map<Integer, Integer> getAllExtensionVersions() {
        return VERSIONS;
    }
}
