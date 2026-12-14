import android.content.IntentFilter;
import android.os.BadParcelableException;
import android.os.Parcel;
import android.os.PatternMatcher;
import android.os.PersistableBundle;

public final class IntentFilterParcelTest {
    private static void require(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        IntentFilter filter = new IntentFilter("action");
        filter.addCategory("category");
        filter.addDataScheme("https");
        filter.addDataType("text/plain");
        filter.addDataAuthority("*.example.org", "443");
        filter.addDataPath("/docs", PatternMatcher.PATTERN_PREFIX);
        filter.addDataSchemeSpecificPart("item", PatternMatcher.PATTERN_LITERAL);
        filter.setPriority(17);
        filter.setOrder(9);
        filter.setAutoVerify(true);
        PersistableBundle extras = new PersistableBundle();
        extras.putString("key", "before");
        PersistableBundle nested = new PersistableBundle();
        nested.putIntArray("array", new int[] { 4, 5 });
        nested.putPersistableBundle("cycle", nested);
        extras.putPersistableBundle("nested", nested);
        filter.setExtras(extras);
        Parcel p = Parcel.obtain();
        try {
            filter.writeToParcel(p, 0);
            filter.addAction("later");
            filter.addDataPath("/later", PatternMatcher.PATTERN_LITERAL);
            filter.setOrder(100);
            extras.putString("key", "after");
            nested.getIntArray("array")[0] = 100;
            p.setDataPosition(0);
            IntentFilter copy = IntentFilter.CREATOR.createFromParcel(p);
            require(copy != filter && copy.hasAction("action") && !copy.hasAction("later"), "actions not snapshotted");
            require(copy.hasCategory("category") && copy.hasDataScheme("https") && copy.hasDataType("text/plain"), "basic fields lost");
            require(copy.meglerHasComplexDataConstraints() && copy.countDataAuthorities() == 1 &&
                copy.hasDataAuthority(new IntentFilter.AuthorityEntry("*.example.org", "443")) &&
                copy.countDataPaths() == 1 && copy.hasDataPath("/docs/one") &&
                copy.hasDataSchemeSpecificPart("item"), "complex constraints lost");
            require(copy.getPriority() == 17 && copy.getOrder() == 9 && copy.getAutoVerify() &&
                "before".equals(copy.getExtras().getString("key")), "metadata lost");
            PersistableBundle nestedCopy = copy.getExtras().getPersistableBundle("nested");
            require(nestedCopy.getIntArray("array")[0] == 4 &&
                nestedCopy.getPersistableBundle("cycle") == nestedCopy, "nested extras not snapshotted");
            copy.addAction("copy-only");
            copy.getExtras().putString("key", "copy");
            nestedCopy.getIntArray("array")[0] = 200;
            p.setDataPosition(0);
            IntentFilter again = new IntentFilter(p);
            require(!again.hasAction("copy-only") && "before".equals(again.getExtras().getString("key")) &&
                again.getExtras().getPersistableBundle("nested").getIntArray("array")[0] == 4, "parcel snapshot mutated");
            require(IntentFilter.CREATOR.newArray(2).length == 2, "creator array");
            p.setDataPosition(0);
            p.writeValue("wrong type");
            p.setDataPosition(0);
            try {
                IntentFilter.CREATOR.createFromParcel(p);
                throw new AssertionError("invalid snapshot accepted");
            } catch (BadParcelableException expected) {}
        } finally {
            p.recycle();
        }
    }
}
