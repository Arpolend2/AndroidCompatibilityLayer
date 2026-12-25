// The natives app's loose-words step without its natives (tools/android9-art-run.sh Loose): threads that wait, park and
// sleep, weak references to big arrays, System.gc and runFinalization. Each part says when it is done, to see which stalls.
import java.lang.ref.WeakReference;
import java.util.ArrayList;
import java.util.concurrent.locks.LockSupport;

public class Loose {
    static void say(String s) { System.out.println("loose: " + s); System.out.flush(); }
    public static void main(String[] args) throws Exception {
        final Object lock = new Object();
        final ArrayList<WeakReference<int[]>> arrays = new ArrayList<>();
        final boolean[] go = new boolean[1];
        Thread[] blocked = new Thread[3];
        for (int k = 0; k < 3; k++) {
            Thread maker = new Thread(() -> {
                int[] a = new int[1 << 20];
                synchronized (arrays) { arrays.add(new WeakReference<>(a)); }
            }, "maker-" + k);
            maker.start();
            maker.join();
            say("made " + k);
            final int which = k;
            blocked[k] = new Thread(() -> {
                if (which == 1) {
                    synchronized (lock) { while (!go[0]) { try { lock.wait(); } catch (InterruptedException e) { return; } } }
                } else if (which == 2) {
                    while (!go[0]) LockSupport.park();
                } else {
                    while (!go[0]) { try { Thread.sleep(20); } catch (InterruptedException e) { return; } }
                }
            }, "blocked-" + k);
            blocked[k].start();
            Thread.sleep(10);
        }
        say("threads up");
        int alive = 0;
        for (int round = 0; round < 10; round++) {
            System.gc();
            say("gc " + round);
            System.runFinalization();
            say("finalization " + round);
            alive = 0;
            synchronized (arrays) { for (WeakReference<int[]> w : arrays) if (w.get() != null) alive++; }
            if (alive == 0) break;
            Thread.sleep(100);
        }
        go[0] = true;
        synchronized (lock) { lock.notifyAll(); }
        LockSupport.unpark(blocked[2]);
        for (Thread t : blocked) t.join(10000);
        say("done, alive " + alive);
    }
}
