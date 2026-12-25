// How deep Java calls go on ART's interpreter here before a StackOverflowError: on the main thread, a thread of 1 MB (Java's
// default here) and one of 16 MB; and the native stack one call takes. (docs/ART-PLAN.md: the data app's thread-stack.)
public class Deep {
    static int reached;
    static int depth(int n) { reached++; return n == 0 ? 0 : depth(n - 1) + 1; }
    static String probe(long size) throws Exception {
        final String[] out = new String[1];
        Runnable r = () -> {
            reached = 0;
            try { depth(Integer.MAX_VALUE); } catch (StackOverflowError e) { }
            out[0] = String.valueOf(reached);
        };
        if (size < 0) { r.run(); return out[0]; }
        Thread t = new Thread(null, r, "deep", size);
        t.start();
        t.join();
        return out[0];
    }
    public static void main(String[] args) throws Exception {
        System.out.println("deep: main " + probe(-1) + ", default " + probe(0) + ", 1 MB " + probe(1 << 20) + ", 16 MB " + probe(16 << 20));
    }
}
