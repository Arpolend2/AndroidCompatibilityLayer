import android.os.ext.SdkExtensions;
import java.lang.reflect.Method;
import java.util.Arrays;
import java.util.List;
import java.util.Map;

public final class HttpExtensionsTest {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        Map<Integer, Integer> versions = SdkExtensions.getAllExtensionVersions();
        for (int sdk : new int[] {30, 31, 33, 34}) {
            check(SdkExtensions.getExtensionVersion(sdk) == 7 && Integer.valueOf(7).equals(versions.get(sdk)),
                    "HTTP extension for SDK " + sdk);
        }
        check(SdkExtensions.getExtensionVersion(35) == 0
                && SdkExtensions.getExtensionVersion(SdkExtensions.AD_SERVICES) == 0, "unsupported extensions");
        try {
            SdkExtensions.getExtensionVersion(29);
            throw new AssertionError("SDK 29 should be rejected");
        } catch (IllegalArgumentException expected) {}
        try {
            versions.put(31, 0);
            throw new AssertionError("SDK extension map should be immutable");
        } catch (UnsupportedOperationException expected) {}

        Method entries = Class.forName("megler.http.Stream").getDeclaredMethod("entries", List.class, boolean.class);
        entries.setAccessible(true);
        List<String[]> fields = Arrays.asList(new String[] {":status", "200"},
                new String[] {"grpc-status", "0"});
        List<?> headers = (List<?>) entries.invoke(null, fields, true);
        check(headers.size() == 2 && ":status".equals(((Map.Entry<?, ?>) headers.get(0)).getKey())
                && "200".equals(((Map.Entry<?, ?>) headers.get(0)).getValue()), "stream response starts with :status");
        List<?> trailers = (List<?>) entries.invoke(null, fields, false);
        check(trailers.size() == 1 && "grpc-status".equals(((Map.Entry<?, ?>) trailers.get(0)).getKey()),
                "trailers discard pseudo headers");
    }
}
