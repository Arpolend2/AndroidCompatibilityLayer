package megler;

import android.content.Intent;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.UUID;

/** Worker-private queue; package authorization comes only from a manager-authorized channel. */
final class SharedMicrogPendingDeliveries {
    static final String SEND_PERMISSION = "com.google.android.c2dm.permission.SEND";
    private final PersistentDeliveryQueue authorized, messages;

    static final class Message {
        final String key, target, permission, also, sender;
        final long revision;
        final Intent intent;
        final boolean holdsAlso;
        final int uid;
        Message(PersistentDeliveryQueue.Entry entry) throws IOException {
            key = entry.key; revision = entry.revision;
            DataInputStream input = new DataInputStream(new ByteArrayInputStream(entry.payload()));
            target = input.readUTF();
            permission = text(input); also = text(input); sender = text(input);
            holdsAlso = input.readBoolean(); uid = input.readInt();
            int length = input.readInt();
            if (length < 0 || length > 128 * 1024) throw new IOException("Invalid pending FCM size");
            byte[] bytes = new byte[length];
            input.readFully(bytes);
            intent = deliveryIntent(PersistentIntent.decode(bytes));
            if (input.read() != -1 || !isFcm(intent) || !target.equals(target(intent)) ||
                    (uid == -1 && sender != null) ||
                    (uid != -1 && (uid <= 0 || !"com.google.android.gms".equals(sender))))
                throw new IOException("Invalid pending FCM envelope");
        }
    }

    SharedMicrogPendingDeliveries(File directory) {
        authorized = new PersistentDeliveryQueue(new File(directory, "acl-fcm-authorized.bin"));
        messages = new PersistentDeliveryQueue(new File(directory, "acl-fcm-pending.bin"));
    }

    synchronized void authorize(String packageName) throws IOException {
        if (packageName == null || packageName.length() > 255 ||
                !packageName.matches("[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+"))
            throw new IOException("Invalid authorized FCM package");
        for (PersistentDeliveryQueue.Entry entry : authorized.all())
            if (entry.key.equals(packageName)) return;
        authorized.put(packageName, Long.MAX_VALUE, 0, new byte[0]);
    }

    static boolean isFcm(Intent intent) {
        return intent != null && "com.google.android.c2dm.intent.RECEIVE".equals(intent.getAction());
    }

    private static Intent deliveryIntent(Intent intent) throws IOException {
        // Android's foreground broadcast scheduling hint has no equivalent across the worker bridge.
        Intent delivery = (intent.getFlags() & Intent.FLAG_RECEIVER_FOREGROUND) == 0 ? intent
            : new Intent(intent).setFlags(intent.getFlags() & ~Intent.FLAG_RECEIVER_FOREGROUND);
        if (!SharedMicrogClientRouter.canTransfer(delivery))
            throw new IOException("Unsupported pending FCM Intent");
        return delivery;
    }

    static String target(Intent intent) {
        String target = intent.getPackage();
        if (intent.getComponent() != null) {
            String component = intent.getComponent().getPackageName();
            if (target != null && !target.equals(component))
                throw new IllegalArgumentException("Conflicting FCM target");
            target = component;
        }
        return target;
    }

    synchronized void enqueue(Intent intent, String permission, String also, boolean holdsAlso,
                              int uid, String sender) throws IOException {
        String target = target(intent);
        boolean known = false;
        for (PersistentDeliveryQueue.Entry entry : authorized.all())
            if (entry.key.equals(target)) { known = true; break; }
        if (!isFcm(intent) || !known) throw new IOException("FCM target has no authorized standalone mapping");
        if ((uid == -1 && sender != null) || (uid != -1 && (uid <= 0 || !"com.google.android.gms".equals(sender))))
            throw new IOException("Invalid FCM sender");
        byte[] payload = PersistentIntent.encode(deliveryIntent(intent));
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        DataOutputStream output = new DataOutputStream(bytes);
        output.writeUTF(target);
        text(output, permission); text(output, also); text(output, sender);
        output.writeBoolean(holdsAlso); output.writeInt(uid);
        output.writeInt(payload.length); output.write(payload);
        messages.put(UUID.randomUUID().toString(), System.currentTimeMillis(), 0, bytes.toByteArray());
        android.util.Log.i("ACL", "ACL background: FCM persisted");
    }

    synchronized ArrayList<Message> pending(String packageName) throws IOException {
        ArrayList<Message> result = new ArrayList<>();
        for (PersistentDeliveryQueue.Entry entry : messages.all()) {
            Message message = new Message(entry);
            if (packageName.equals(message.target)) result.add(message);
        }
        return result;
    }

    synchronized void acknowledge(String packageName, String key, long revision) throws IOException {
        for (Message message : pending(packageName)) {
            if (message.key.equals(key) && message.revision == revision) {
                if (!messages.acknowledge(key, revision, System.currentTimeMillis()))
                    throw new IOException("FCM completion revision changed");
                android.util.Log.i("ACL", "ACL background: FCM receiver completed");
                return;
            }
        }
        throw new IOException("FCM completion does not belong to this channel");
    }

    private static void text(DataOutputStream output, String value) throws IOException {
        output.writeBoolean(value != null);
        if (value != null) {
            if (value.length() > 4096) throw new IOException("FCM metadata too long");
            output.writeUTF(value);
        }
    }
    private static String text(DataInputStream input) throws IOException {
        if (!input.readBoolean()) return null;
        String value = input.readUTF();
        if (value.length() > 4096) throw new IOException("FCM metadata too long");
        return value;
    }
}
