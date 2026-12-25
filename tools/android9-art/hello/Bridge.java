// Megler's C natives called by ART through core/src/artvm (mg_artvm.c): the test of the bridge (docs/ART-PLAN.md,
// milestone 3). The natives are core/tests/mg_art_mode.c's k_bridge_natives, registered by mg_tests --art.
public class Bridge {
    int count = 5;
    static String last = "none";

    // Every kind of argument, in registers and on the stack; the array is changed by C and written back.
    static native long mix(int a, long b, double c, float d, String s, int[] arr, boolean z, short sh, byte by, char ch);
    // Registered with no signature in C: found by its name.
    static native long twice(long x);
    // An instance method: reads and writes a field of this, and makes a string.
    native String greet(String name);
    static native void boom(String why);
    // C calls back into Java (fromC) and reads a static field.
    static native int callback(int x);
    // State C keeps with an object (mg_jobj->native), found again by the object's identity.
    static native void keep(Object o, int value);
    static native int peek(Object o);
    static native String[] names(int n);
    static native double half(double x);
    static native float third(float x);

    static int fromC(int x) {
        last = "fromC(" + x + ")";
        return x * 10;
    }

    public static void main(String[] args) {
        int[] arr = {1, 2, 3};
        long m = mix(7, 1L << 40, 2.5, 1.5f, "hello", arr, true, (short) -3, (byte) 9, 'Q');
        System.out.println("mix: " + m + ", arr[0] = " + arr[0]);
        System.out.println("twice: " + twice(21));
        Bridge b = new Bridge();
        System.out.println("greet: " + b.greet("ART") + ", count = " + b.count);
        try {
            boom("on purpose");
            System.out.println("boom: no exception");
        } catch (IllegalStateException e) {
            System.out.println("boom: " + e.getMessage());
        }
        System.out.println("callback: " + callback(4) + ", last = " + last);
        Object o1 = new Object(), o2 = new Object();
        keep(o1, 11);
        keep(o2, 22);
        System.out.println("peek: " + peek(o1) + " " + peek(o2) + " " + peek(new Object()));
        String[] ns = names(3);
        System.out.println("names: " + String.join(",", ns));
        System.out.println("half: " + half(5.0) + ", third: " + third(9.0f));
    }
}
