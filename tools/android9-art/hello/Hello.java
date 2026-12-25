// The program milestone 2 of docs/ART-PLAN.md runs on ART under Megler (tools/android9-art-run.sh): each line it prints
// is a part of libcore working on Android's own runtime.
import java.util.HashMap;
import java.util.Map;

public class Hello {
    public static void main(String[] args) throws Exception {
        System.out.println("hello from ART: " + System.getProperty("java.vm.name") + " " + System.getProperty("java.vm.version"));
        System.out.println("format: " + String.format("%d + %.2f = %s", 2, 0.5, "2.50"));
        Map<String, Integer> m = new HashMap<>();
        for (int i = 0; i < 1000; i++) m.put("k" + i, i * i);
        System.out.println("map: " + m.size() + " entries, k31 = " + m.get("k31"));
        final int[] got = new int[1];
        Thread t = new Thread(() -> got[0] = 42, "art-test");
        t.start();
        t.join();
        System.out.println("thread: " + got[0]);
        try {
            Object o = null;
            o.hashCode();
        } catch (NullPointerException e) {
            System.out.println("null check: " + e.getClass().getName());
        }
        StringBuilder sb = new StringBuilder();
        for (String a : args) sb.append(' ').append(a);
        System.out.println("arguments:" + sb);
        System.out.println("time: " + (System.currentTimeMillis() > 0) + ", processors " + Runtime.getRuntime().availableProcessors());
    }
}
