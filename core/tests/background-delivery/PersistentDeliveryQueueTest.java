import megler.PersistentDeliveryQueue;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.Arrays;

public final class PersistentDeliveryQueueTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        File directory = Files.createTempDirectory("acl-delivery-").toFile();
        try {
            File file = new File(directory, "alarms");
            PersistentDeliveryQueue queue = new PersistentDeliveryQueue(file);
            byte[] payload = {1, 2, 3};
            long first = queue.put("alarm", 100, 0, payload);
            payload[0] = 9;
            check(queue.due(99).isEmpty(), "not due");
            queue = new PersistentDeliveryQueue(file);
            check(Arrays.equals(queue.due(100).get(0).payload(), new byte[] {1, 2, 3}),
                  "pending message survives restart without mutation");
            long updated = queue.put("alarm", 200, 0, new byte[] {4});
            check(!queue.acknowledge("alarm", first, 200), "old completion cannot remove update");
            check(!queue.cancel("alarm", first), "old cancellation cannot remove update");
            check(queue.due(100).isEmpty(), "update changes deadline");
            check(queue.acknowledge("alarm", updated, 200), "successful execution removes one-shot");
            check(new PersistentDeliveryQueue(file).all().isEmpty(), "ack persisted");
            long repeating = queue.put("repeat", 100, 20, new byte[] {5});
            check(queue.acknowledge("repeat", repeating, 155), "repeat completed");
            check(queue.all().get(0).due == 160, "missed repeats coalesced without drift");
            check(!queue.acknowledge("repeat", repeating, 160), "duplicate completion rejected");
            queue.cancel("repeat");
            check(new PersistentDeliveryQueue(file).all().isEmpty(), "cancel survives restart");
            queue.put("retry", 1, 0, new byte[] {6});
            check(new PersistentDeliveryQueue(file).due(2).size() == 1,
                  "failure without acknowledgement remains pending");
            File backup = new File(file.getPath() + ".bak");
            Files.copy(file.toPath(), backup.toPath());
            Files.write(file.toPath(), new byte[] {0});
            check(new PersistentDeliveryQueue(file).due(2).size() == 1, "interrupted commit restores backup");
            queue = new PersistentDeliveryQueue(file);
            queue.cancel("retry");
            queue.put("overflow", Long.MAX_VALUE, 1, new byte[] {7});
            try {
                queue.acknowledge("overflow", queue.all().get(0).revision, Long.MAX_VALUE);
                throw new AssertionError("overflow accepted");
            } catch (IOException expected) {
                check(queue.all().size() == 1, "overflow keeps pending entry");
            }
            Files.write(file.toPath(), new byte[] {0});
            try {
                new PersistentDeliveryQueue(file).all();
                throw new AssertionError("corruption silently accepted");
            } catch (IOException expected) {}
            System.out.println("PersistentDeliveryQueue OK");
        } finally {
            for (File file : directory.listFiles()) Files.delete(file.toPath());
            Files.delete(directory.toPath());
        }
    }
}
