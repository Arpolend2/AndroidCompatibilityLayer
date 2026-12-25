import android.content.MeglerSharedPreferences;
import android.os.Looper;
import java.io.File;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.Arrays;
import java.util.HashSet;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

public final class PreferencesWriteTest {
    private static void require(boolean value, String detail) {
        if (!value) throw new AssertionError(detail);
    }

    private static final class BlockingFile extends File {
        final AtomicInteger writes = new AtomicInteger();
        final CountDownLatch started = new CountDownLatch(1);
        final CountDownLatch release = new CountDownLatch(1);
        final boolean shared;
        final int gate;
        BlockingFile(Path p, boolean block) {
            this(p, block, false);
        }
        BlockingFile(Path p, boolean block, boolean shared) {
            super(p.toString());
            this.shared = shared;
            gate = shared ? 2 : 1;
            if (!block) release.countDown();
        }
        @Override public String getAbsolutePath() {
            return shared ? "/data/megler-services/fixture/" + getName() : super.getAbsolutePath();
        }
        @Override public File getParentFile() {
            if (writes.incrementAndGet() == gate) {
                started.countDown();
                try { require(release.await(10, TimeUnit.SECONDS), "write gate timed out"); }
                catch (InterruptedException failure) { throw new AssertionError(failure); }
            }
            return super.getParentFile();
        }
    }

    private static void sharedWrite(Path root) throws Exception {
        Path prefs = root.resolve("shared");
        BlockingFile slowFile = new BlockingFile(prefs, true, true);
        MeglerSharedPreferences slow = new MeglerSharedPreferences(slowFile);
        slow.edit().putString("name", "first").putString("removed", "temporary").apply();
        Process child = null;
        try {
            require(slowFile.started.await(3, TimeUnit.SECONDS), "shared writer did not reach replacement");
            FutureTask<String> editAndRead = new FutureTask<>(() -> {
                slow.edit().putString("name", "second").remove("removed").apply();
                return slow.getString("name", "");
            });
            Thread reader = new Thread(editAndRead);
            reader.setDaemon(true);
            reader.start();
            require("second".equals(editAndRead.get(2, TimeUnit.SECONDS)), "shared getter/editor waited on disk write");

            child = new ProcessBuilder(Paths.get(System.getProperty("java.home"), "bin", "java").toString(),
                    "-cp", System.getProperty("java.class.path"), PreferencesWriteTest.class.getName(),
                    root.toString(), "shared-child").inheritIO().start();
            Path ready = root.resolve("shared-child-ready");
            long deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(3);
            while (!Files.exists(ready) && child.isAlive() && System.nanoTime() < deadline) Thread.sleep(10);
            require(Files.exists(ready), "child process did not start its commit");
            require(!child.waitFor(250, TimeUnit.MILLISECONDS), "second process wrote during the first process's replacement");
            slowFile.release.countDown();
            require(child.waitFor(5, TimeUnit.SECONDS) && child.exitValue() == 0, "child process commit failed");
            MeglerSharedPreferences.flushAll();

            MeglerSharedPreferences fresh = new MeglerSharedPreferences(new BlockingFile(prefs, false, true));
            require("second".equals(fresh.getString("name", "")) && !fresh.contains("removed") &&
                    fresh.getBoolean("from_child", false), "shared merge lost a process's changes");
            require(slow.getBoolean("from_child", false), "the first writer did not refresh the child's committed value");
        } finally {
            slowFile.release.countDown();
            if (child != null && child.isAlive()) child.destroyForcibly();
        }
    }

    private static void serializedValues(Path root) {
        File file = root.resolve("serialized").toFile();
        MeglerSharedPreferences prefs = new MeglerSharedPreferences(file);
        StringBuilder text = new StringBuilder();
        for (int i = 0; i < 5000; i++) text.append("x\\\n");
        HashSet<String> set = new HashSet<>(Arrays.asList("a\\b", "c\nd"));
        require(prefs.edit().putString("key \\ with space", text.toString())
                .putString(null, "null key").putStringSet("set", set).commit(), "serialization commit failed");
        MeglerSharedPreferences loaded = new MeglerSharedPreferences(file);
        require(text.toString().equals(loaded.getString("key \\ with space", "")), "escaped long value changed");
        require("null key".equals(loaded.getString(null, "")), "null key changed");
        require(set.equals(loaded.getStringSet("set", null)), "escaped set changed");
    }

    public static void main(String[] args) throws Exception {
        Looper.prepareMainLooper();
        Path root = Paths.get(args[0]);
        if (args.length == 2 && "shared-child".equals(args[1])) {
            MeglerSharedPreferences prefs = new MeglerSharedPreferences(new BlockingFile(root.resolve("shared"), false, true));
            Files.createFile(root.resolve("shared-child-ready"));
            require(prefs.edit().putBoolean("from_child", true).commit(), "shared child could not commit");
            return;
        }
        BlockingFile slowFile = new BlockingFile(root.resolve("slow"), true);
        MeglerSharedPreferences slow = new MeglerSharedPreferences(slowFile);
        slow.edit().putString("name", "first").apply();
        try {
            require(slowFile.started.await(3, TimeUnit.SECONDS), "background write did not start");
            FutureTask<String> getter = new FutureTask<>(() -> slow.getString("name", ""));
            Thread reader = new Thread(getter);
            reader.setDaemon(true);
            reader.start();
            require("first".equals(getter.get(2, TimeUnit.SECONDS)), "memory getter did not see apply");

            BlockingFile fastFile = new BlockingFile(root.resolve("fast"), false);
            MeglerSharedPreferences fast = new MeglerSharedPreferences(fastFile);
            fast.edit().putString("name", "queued").apply();
            require(fast.edit().putString("name", "committed").commit(), "commit failed");
            require("committed".equals(new MeglerSharedPreferences(fastFile).getString("name", "")), "commit was not durable");
            slow.edit().putString("name", "second").apply();
            slowFile.release.countDown();
            MeglerSharedPreferences.flushAll();
            require(fastFile.writes.get() == 1, "stale apply wrote after a successful commit");
            require("second".equals(new MeglerSharedPreferences(slowFile).getString("name", "")), "new edit during write was lost");
        } finally {
            slowFile.release.countDown();
        }

        Path blocked = root.resolve("blocked");
        Files.createDirectory(blocked);
        MeglerSharedPreferences retry = new MeglerSharedPreferences(blocked.toFile());
        require(!retry.edit().putString("name", "retry").commit(), "rename failure reported success");
        require("retry".equals(retry.getString("name", "")), "write failure changed the memory view");
        Files.delete(blocked);
        require(retry.edit().commit(), "unchanged dirty generation was not retried");
        require("retry".equals(new MeglerSharedPreferences(blocked.toFile()).getString("name", "")), "retry lost data");
        sharedWrite(root);

        Path blockedShared = Files.createDirectory(root.resolve("blocked-shared"));
        MeglerSharedPreferences sharedRetry = new MeglerSharedPreferences(new BlockingFile(blockedShared, false, true));
        require(!sharedRetry.edit().putString("name", "retry").commit(), "unreadable shared file was replaced");
        Files.delete(blockedShared);
        require(sharedRetry.edit().commit(), "unwritten shared edits were not retried");
        MeglerSharedPreferences sharedFresh = new MeglerSharedPreferences(new BlockingFile(blockedShared, false, true));
        require("retry".equals(sharedFresh.getString("name", "")), "shared retry lost edits");
        serializedValues(root);
        System.out.println("SharedPreferences: nonblocking getter, stale apply, in-flight edit and durable retry");
    }
}
