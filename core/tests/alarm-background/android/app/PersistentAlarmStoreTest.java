package android.app;

import android.content.Intent;
import android.os.Binder;
import android.os.Bundle;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.ArrayList;

public final class PersistentAlarmStoreTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    private static PersistentAlarmStore.Record record(int id, int extra, long when, long interval) {
        return new PersistentAlarmStore.Record(1, id, 0, "example.app",
                new Intent("alarm.action").putExtra("value", extra), when, interval);
    }
    private static Process start(File directory, String operation, String argument) throws IOException {
        String java = new File(System.getProperty("java.home"), "bin" + File.separator + "java").getPath();
        return new ProcessBuilder(java, "-cp", System.getProperty("java.class.path"),
                PersistentAlarmStoreTest.class.getName(), operation, directory.getPath(), argument)
                .inheritIO().start();
    }
    public static void main(String[] args) throws Exception {
        File directory = new File(args[1]);
        PersistentAlarmStore store = new PersistentAlarmStore(directory);
        if ("put".equals(args[0])) {
            int id = Integer.parseInt(args[2]);
            store.put(record(id, id, 100, 0));
            return;
        }
        if ("claim".equals(args[0])) {
            Files.write(new File(directory, args[2]).toPath(),
                    new byte[] { (byte) store.claimDue(100).size() });
            return;
        }
        store.put(record(7, 1, 100, 0));
        store.put(record(7, 2, 200, 0));
        ArrayList<PersistentAlarmStore.Record> records = store.list();
        check(records.size() == 1 && records.get(0).intent.getIntExtra("value", -1) == 2,
                "replacement must use PendingIntent identity, excluding extras");
        store.remove(record(7, 999, 0, 0));
        check(store.list().isEmpty(), "cancellation must use PendingIntent identity");

        ArrayList<Process> children = new ArrayList<>();
        for (int i = 0; i < 8; i++) children.add(start(directory, "put", Integer.toString(i)));
        for (Process child : children) check(child.waitFor() == 0, "child writer failed");
        check(store.list().size() == 8, "concurrent writers lost alarms");
        store.claimDue(100);
        store.put(record(9, 0, 100, 0));
        Process first = start(directory, "claim", "first");
        Process second = start(directory, "claim", "second");
        check(first.waitFor() == 0 && second.waitFor() == 0, "child claimant failed");
        int claims = Files.readAllBytes(new File(directory, "first").toPath())[0]
                + Files.readAllBytes(new File(directory, "second").toPath())[0];
        check(claims == 1 && store.list().isEmpty(), "alarm claimed more than once");

        store.put(record(10, 0, 100, 25));
        check(store.claimDue(99).isEmpty(), "alarm delivered too early");
        check(store.claimDue(110).size() == 1 && store.list().get(0).when == 135, "repeating alarm");
        Bundle unsupported = new Bundle();
        unsupported.putBinder("binder", new Binder());
        Intent badIntent = new Intent("unsupported").putExtra("value", unsupported);
        try {
            store.put(new PersistentAlarmStore.Record(1, 11, 0, "example.app", badIntent, 1, 0));
            throw new AssertionError("unsupported payload accepted");
        } catch (IOException expected) {
            check(store.list().size() == 1 && store.list().get(0).requestCode == 10,
                    "failed write damaged existing alarms");
        }
        Files.write(new File(directory, "alarms.bin").toPath(), new byte[] { 1, 2 });
        try {
            store.list();
            throw new AssertionError("corrupt store accepted");
        } catch (IOException expected) {}
        System.out.println("Persistent alarm store checks passed");
    }
}
