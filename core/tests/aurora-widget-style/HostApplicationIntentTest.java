package megler;

import android.content.ComponentName;
import android.content.Intent;
import android.net.Uri;

public final class HostApplicationIntentTest {
    public static void main(String[] args) {
        Intent email = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_APP_EMAIL);
        Intent sms = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_APP_MESSAGING);
        check(email, "mailto:");
        check(sms, "sms:");
        check(new Intent(email).addCategory(Intent.CATEGORY_APP_MESSAGING), null);
        check(new Intent(email).setAction(Intent.ACTION_VIEW), null);
        check(new Intent(email).setData(Uri.parse("mailto:person@example.test")), null);
        check(new Intent(email).setType("text/plain"), "mailto:");
        check(new Intent(sms).setComponent(new ComponentName("test.pkg", "test.pkg.Messages")), null);
        check(new Intent(sms).setPackage("test.pkg"), null);
        Intent selector = new Intent(email);
        selector.setSelector(new Intent(Intent.ACTION_VIEW));
        check(selector, null);
    }

    private static void check(Intent intent, String expected) {
        String actual = AppRunner.hostApplicationUri(intent);
        if (expected == null ? actual != null : !expected.equals(actual))
            throw new AssertionError(intent + " returned " + actual + ", expected " + expected);
    }
}
