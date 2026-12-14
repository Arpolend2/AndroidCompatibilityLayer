package megler;

import android.os.BaseBundle;
import android.os.Bundle;

public final class CrossAppBundleObjectTest {
    public static void main(String[] args) {
        Bundle bundle = new Bundle();
        BaseBundle base = bundle;
        base.putObject("text", "payload");
        base.putObject("number", 42);
        base.putObject("null", null);
        if (!"payload".equals(bundle.get("text")) || !Integer.valueOf(42).equals(bundle.get("number"))
                || !bundle.containsKey("null")) {
            throw new AssertionError("Bundle.putObject must retain deserialized extras");
        }
    }
}
