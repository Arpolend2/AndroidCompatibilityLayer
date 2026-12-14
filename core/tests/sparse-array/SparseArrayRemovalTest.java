import android.util.LongSparseArray;
import android.util.SparseArray;

public final class SparseArrayRemovalTest {
    private static void check(boolean ok, String label) {
        if (!ok) throw new AssertionError(label);
    }

    private static void rejects(Runnable action, String label) {
        try {
            action.run();
        } catch (ArrayIndexOutOfBoundsException expected) {
            return;
        }
        throw new AssertionError(label);
    }

    public static void main(String[] args) {
        SparseArray<String> ints = new SparseArray<>(5);
        for (int i = 0; i < 5; i++) ints.put(i, i == 4 ? null : "v" + i);
        ints.removeAt(1);
        check(!ints.contains(1) && "missing".equals(ints.get(1, "missing")), "deleted int key");
        ints.removeAt(3);
        ints.removeAtRange(0, 2);
        check(ints.size() == 2 && ints.keyAt(0) == 2 && ints.keyAt(1) == 4, "int indexes survive removals");
        check(ints.contains(4) && ints.get(4, "missing") == null, "stored null is not deleted");
        ints.removeAt(0);
        SparseArray<String> copy = ints.clone();
        ints.put(2, "new");
        check(copy.size() == 1 && ints.size() == 2 && "new".equals(ints.removeReturnOld(2)), "clone and reuse");
        check(ints.contentEquals(copy) && ints.indexOfValueByValue(null) == 0, "compare compacted values");

        LongSparseArray<String> longs = new LongSparseArray<>(4);
        for (int i = 0; i < 4; i++) longs.put(Long.MAX_VALUE - 3 + i, "v" + i);
        longs.removeAt(0);
        check("missing".equals(longs.get(Long.MAX_VALUE - 3, "missing")), "deleted long key");
        longs.removeAt(3);
        longs.put(Long.MIN_VALUE, null);
        check(longs.size() == 3 && longs.keyAt(0) == Long.MIN_VALUE &&
              longs.keyAt(2) == Long.MAX_VALUE - 1, "long key order after reuse");
        longs.removeAt(1);
        longs.put(Long.MAX_VALUE, "restored");
        check(longs.indexOfKey(Long.MAX_VALUE - 2) < 0 && longs.indexOfValueByValue("restored") == 2,
              "compact and insert long key");

        megler.Manifest.targetSdk = 29;
        SparseArray<String> modernInt = new SparseArray<>(5);
        LongSparseArray<String> modernLong = new LongSparseArray<>(5);
        modernInt.put(1, "one");
        modernLong.put(1L, "one");
        rejects(() -> modernInt.removeAt(1), "modern int remove");
        rejects(() -> modernInt.keyAt(1), "modern int key");
        rejects(() -> modernInt.valueAt(1), "modern int value");
        rejects(() -> modernInt.setValueAt(1, "x"), "modern int set");
        rejects(() -> modernLong.removeAt(1), "modern long remove");
        rejects(() -> modernLong.keyAt(1), "modern long key");
        rejects(() -> modernLong.valueAt(1), "modern long value");
        rejects(() -> modernLong.setValueAt(1, "x"), "modern long set");

        megler.Manifest.targetSdk = 28;
        modernInt.keyAt(1); modernInt.valueAt(1); modernInt.setValueAt(1, "x"); modernInt.removeAt(1);
        modernLong.keyAt(1); modernLong.valueAt(1); modernLong.setValueAt(1, "x"); modernLong.removeAt(1);
        check(modernInt.size() == 1 && modernLong.size() == 1, "legacy unused slots accepted");
    }
}
