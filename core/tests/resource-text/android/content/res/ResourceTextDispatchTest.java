package android.content.res;

import android.util.TypedValue;
import java.lang.reflect.Field;
import java.util.Arrays;

public final class ResourceTextDispatchTest {
    private static final int ARRAY = 0x7f010001, TEXT = 0x7f020002;

    private static final class DelegatingResources extends Resources {
        DelegatingResources() { super((AssetManager) null); }

        @Override public CharSequence[] getTextArray(int id) { return getStringArray(id); }
        @Override public CharSequence getText(int id) { throw new AssertionError("Internal lookup re-entered getText"); }

        @Override public Bag meglerBag(int id) {
            if (id != ARRAY) return null;
            Bag bag = new Bag();
            bag.n = 2;
            bag.types[0] = TypedValue.TYPE_STRING;
            bag.strings[0] = "direct";
            bag.types[1] = TypedValue.TYPE_REFERENCE;
            bag.data[1] = TEXT;
            return bag;
        }

        @Override public void getValue(int id, TypedValue value, boolean resolveRefs) {
            if (id != TEXT) throw new NotFoundException("Missing " + id);
            value.type = TypedValue.TYPE_STRING;
            value.string = "resolved";
        }
    }

    public static void main(String[] args) throws Exception {
        // The real constructors read the runtime's APKs. This fixture supplies the bag and value sources.
        Class<?> unsafe = Class.forName("sun.misc.Unsafe");
        Field field = unsafe.getDeclaredField("theUnsafe");
        field.setAccessible(true);
        Resources resources = (Resources) unsafe.getMethod("allocateInstance", Class.class)
                .invoke(field.get(null), DelegatingResources.class);
        if (!Arrays.equals(resources.getTextArray(ARRAY), new String[] {"direct", "resolved"})
                || !"resolved".contentEquals(resources.getQuantityText(TEXT, 2)))
            throw new AssertionError("Text array or plural fallback was not resolved");
        try {
            resources.getStringArray(TEXT);
            throw new AssertionError("Missing array did not throw");
        } catch (Resources.NotFoundException expected) {
            // Same failure as a resource lookup without subclass delegation.
        }
    }
}
