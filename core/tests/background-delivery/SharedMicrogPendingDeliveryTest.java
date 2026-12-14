package megler;

import android.app.Application;
import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.ContentProvider;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import android.content.pm.ProviderInfo;
import android.os.Binder;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Parcel;
import android.os.ParcelFileDescriptor;
import android.os.RemoteException;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.nio.file.Files;
import java.util.HashMap;

public final class SharedMicrogPendingDeliveryTest {
    private static final String A = "example.app", B = "example.other";
    private static final String FCM = "com.google.android.c2dm.intent.RECEIVE";
    private interface Checked { void run() throws Exception; }
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    private static void rejected(Checked action, String message) throws Exception {
        try { action.run(); }
        catch (IOException | IllegalArgumentException | IllegalStateException | RemoteException expected) { return; }
        throw new AssertionError(message);
    }
    private static Intent message(String target) {
        return new Intent(FCM).setPackage(target).putExtra("google.message_id", "fixture");
    }
    private static Context context(File directory) {
        return new ContextWrapper(null) {
            @Override public String getPackageName() { return A; }
            @Override public File getFilesDir() { return directory; }
        };
    }
    private static SharedMicrogServiceRouter route(File directory, SharedMicrogPendingDeliveries queue,
                                                  String target) {
        SharedMicrogServiceRouter router = new SharedMicrogServiceRouter(context(directory), i -> null, null,
            new SharedMicrogServiceRouter.ProviderResolver() {
                public ProviderInfo resolve(String authority) { return null; }
                public ContentProvider provider(String authority) { return null; }
            }, (i, c, d, e, completion) -> { throw new UnsupportedOperationException(); });
        router.attachPendingDeliveries(queue, target);
        return router;
    }
    private static final class Callback extends Binder {
        int calls;
        String key;
        long revision;
        boolean reject;
        @Override protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) {
            check(code == SharedMicrogServiceRouter.PENDING_FCM_FROM_WORKER &&
                  flags == IBinder.FLAG_ONEWAY && reply == null, "execution callback transport");
            key = data.readString(); revision = data.readLong();
            Intent intent = data.readParcelable(Intent.class.getClassLoader());
            check(FCM.equals(intent.getAction()), "restored FCM payload");
            calls++;
            return !reject;
        }
    }
    private static void register(SharedMicrogServiceRouter router, IBinder callback) throws Exception {
        Parcel request = Parcel.obtain(), reply = Parcel.obtain();
        try {
            request.writeStrongBinder(callback);
            check(router.root().transact(SharedMicrogServiceRouter.REGISTER_CLIENT_CALLBACK, request, reply, 0),
                  "register callback");
            reply.readException();
        } finally { request.recycle(); reply.recycle(); }
    }
    private static int pull(SharedMicrogServiceRouter router) throws Exception {
        Parcel request = Parcel.obtain(), reply = Parcel.obtain();
        try {
            check(router.root().transact(SharedMicrogServiceRouter.PULL_PENDING_FCM, request, reply, 0), "pull");
            reply.readException();
            return reply.readInt();
        } finally { request.recycle(); reply.recycle(); }
    }
    private static void ack(SharedMicrogServiceRouter router, Callback callback, boolean success) throws Exception {
        Parcel request = Parcel.obtain();
        try {
            request.writeString(callback.key); request.writeLong(callback.revision);
            request.writeInt(success ? 1 : 0);
            check(router.root().transact(SharedMicrogServiceRouter.PENDING_FCM_RESULT, request, null,
                                         IBinder.FLAG_ONEWAY), "completion");
        } finally { request.recycle(); }
    }
    private static void write(File directory) throws Exception {
        SharedMicrogPendingDeliveries queue = new SharedMicrogPendingDeliveries(directory);
        rejected(() -> queue.enqueue(message(A), null, null, false, -1, null), "unauthorized package accepted");
        queue.authorize(A); queue.authorize(B);
        rejected(() -> queue.authorize("../escape"), "path-like mapping accepted");
        rejected(() -> queue.enqueue(message(A).setComponent(new ComponentName(B, "Receiver")),
                                    null, null, false, -1, null), "conflicting target accepted");
        rejected(() -> queue.enqueue(message(A), null, null, false, 11001, A), "spoofed sender accepted");
        rejected(() -> queue.enqueue(message(A).putExtra("unsafe", new java.util.Date()),
                                    null, null, false, -1, null), "unsafe durable extra accepted");
        rejected(() -> queue.enqueue(message(A).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION),
                                    null, null, false, -1, null), "unsupported flag accepted into queue");
        Intent foreground = message(A).addFlags(Intent.FLAG_RECEIVER_FOREGROUND);
        queue.enqueue(foreground, null, null, false, -1, null);
        check(foreground.getFlags() == Intent.FLAG_RECEIVER_FOREGROUND, "queue did not mutate sender intent");
        queue.enqueue(message(B), null, null, false, 11000, "com.google.android.gms");
        check(queue.pending(A).size() == 1 && queue.pending(B).size() == 1, "persisted without clients");
    }
    private static void read(File directory) throws Exception {
        SharedMicrogPendingDeliveries queue = new SharedMicrogPendingDeliveries(directory);
        SharedMicrogPendingDeliveries.Message a = queue.pending(A).get(0);
        check("fixture".equals(a.intent.getStringExtra("google.message_id")) && a.intent.getFlags() == 0,
              "payload survived without the foreground scheduling hint");
        rejected(() -> queue.acknowledge(B, a.key, a.revision), "cross-package completion accepted");
        rejected(() -> queue.acknowledge(A, a.key, a.revision + 1), "stale completion accepted");
        check(queue.pending(A).size() == 1, "failed completion retained");
        queue.acknowledge(A, a.key, a.revision);
        SharedMicrogPendingDeliveries restored = new SharedMicrogPendingDeliveries(directory);
        check(restored.pending(A).isEmpty() && restored.pending(B).size() == 1, "only executed target removed");
    }
    private static void routes(File directory) throws Exception {
        SharedMicrogPendingDeliveries queue = new SharedMicrogPendingDeliveries(directory);
        queue.authorize(A); queue.authorize(B);
        queue.enqueue(message(A), null, null, false, -1, null);
        Callback callback = new Callback();
        try (SharedMicrogServiceRouter a = route(directory, queue, A);
             SharedMicrogServiceRouter b = route(directory, queue, B)) {
            register(a, callback); register(b, new Callback());
            check(pull(a) == 1 && callback.calls == 1, "pending delivered once");
            rejected(() -> ack(b, callback, true), "another channel acknowledged A");
            ack(a, callback, false);
            check(pull(a) == 1 && callback.calls == 1, "failure retained without same-channel loop");
        }
        Callback replay = new Callback();
        try (SharedMicrogServiceRouter next = route(directory, queue, A)) {
            register(next, replay);
            check(pull(next) == 1 && replay.calls == 1, "new task retries unacknowledged execution");
            ack(next, replay, true);
            check(pull(next) == 0, "execution completion commits deletion");
        }
        queue.enqueue(message(A), null, null, false, -1, null);
        Callback failed = new Callback(); failed.reject = true;
        try (SharedMicrogServiceRouter next = route(directory, queue, A)) {
            register(next, failed);
            rejected(() -> pull(next), "rejected callback reported success");
        }
        check(new SharedMicrogPendingDeliveries(directory).pending(A).size() == 1,
              "transport failure retained on disk");
    }
    @SuppressWarnings("unchecked")
    private static void owner(File directory) throws Exception {
        SharedMicrogConnections owner = new SharedMicrogConnections(context(directory), id -> {});
        Field deliveries = SharedMicrogConnections.class.getDeclaredField("deliveries");
        deliveries.setAccessible(true);
        SharedMicrogPendingDeliveries queue = (SharedMicrogPendingDeliveries) deliveries.get(owner);
        queue.authorize(A);
        SharedMicrogServiceRouter router = route(directory, queue, A);
        File descriptorFile = new File(directory, "descriptor");
        Files.write(descriptorFile.toPath(), new byte[0]);
        ParcelFileDescriptor descriptor = ParcelFileDescriptor.open(descriptorFile, ParcelFileDescriptor.MODE_READ_ONLY);
        BinderBridge bridge = new BinderBridge(new ByteArrayInputStream(new byte[0]), new ByteArrayOutputStream(),
                                               router.root(), () -> {});
        Class<?> connectionType = Class.forName("megler.SharedMicrogConnections$Connection");
        Constructor<?> constructor = connectionType.getDeclaredConstructors()[0];
        constructor.setAccessible(true);
        Object connection = constructor.newInstance(1L, A, descriptor, router, bridge);
        Field connections = SharedMicrogConnections.class.getDeclaredField("connections");
        connections.setAccessible(true);
        ((HashMap<Long, Object>) connections.get(owner)).put(1L, connection);
        Method finish = SharedMicrogConnections.class.getDeclaredMethod("finish", connectionType);
        finish.setAccessible(true);
        finish.invoke(owner, connection);
        SharedMicrogConnections.sendBroadcastToClients(message(A), null, null, false, -1, null);
        check(queue.pending(A).size() == 1, "FCM persists after last client closes");
        owner.close();
        rejected(() -> SharedMicrogConnections.sendBroadcastToClients(message(A), null, null, false, -1, null),
                 "missing worker queue silently dropped FCM");
    }
    public static final class Receiver extends BroadcastReceiver {
        static PendingResult pending;
        @Override public void onReceive(Context context, Intent intent) { pending = goAsync(); }
    }
    private static void completion(File directory) throws Exception {
        Native.setPackageName(A);
        SharedMicrogIdentity.startClient(11001, A);
        AppRunner.app = new Application() { @Override public String getPackageName() { return A; } };
        Field read = Manifest.class.getDeclaredField("sRead"); read.setAccessible(true); read.setBoolean(null, true);
        Manifest.Component receiver = new Manifest.Component();
        receiver.name = Receiver.class.getName(); receiver.kind = "receiver";
        receiver.enabled = true; receiver.exported = true;
        receiver.permission = "com.google.android.c2dm.permission.SEND";
        Manifest.receivers.add(receiver);
        Intent target = message(A).setComponent(new ComponentName(A, receiver.name));
        Broadcasts.sendFromSharedWorker(target, null, null, false, -1, null);
        check(!Broadcasts.hasBackgroundWork(), "ordinary worker broadcast bypassed receiver permission");
        SharedMicrogPendingDeliveries queue = new SharedMicrogPendingDeliveries(directory);
        queue.authorize(A);
        queue.enqueue(new Intent(target).addFlags(Intent.FLAG_RECEIVER_FOREGROUND), null, null, false, -1, null);
        try (SharedMicrogServiceRouter server = route(directory, queue, A);
             SharedMicrogClientRouter client = new SharedMicrogClientRouter(server.root(), Runnable::run, (i,p,a,h,u,n) -> {})) {
            check(client.pullPendingDeliveries() == 1, "callback receipt is not execution ACK");
            Handler.runNext(Looper.getMainLooper());
            check(queue.pending(A).size() == 1 && Broadcasts.hasBackgroundWork(), "goAsync retains message");
            Receiver.pending.finish();
            check(client.pullPendingDeliveries() == 0 && !Broadcasts.hasBackgroundWork(), "finish commits receiver ACK");
            receiver.permission = "example.app.permission.PRIVATE";
            Broadcasts.sendFromSharedWorker(target, null, null, false, -1, null, success -> {
                check(!success, "durable FCM bypassed an unrelated receiver permission");
            });
            check(!Broadcasts.hasBackgroundWork(), "unrelated permission receiver was scheduled");
            receiver.permission = "com.google.android.c2dm.permission.SEND";
            queue.enqueue(target, null, null, false, -1, null);
            Handler.reject = true;
            check(client.pullPendingDeliveries() == 1 && client.pendingDeliveryFailed(), "handler refusal fails task");
            check(queue.pending(A).size() == 1, "handler refusal retained FCM");
        } finally { Handler.reject = false; }
    }
    public static void main(String[] args) throws Exception {
        File directory = new File(args[1]); directory.mkdirs();
        switch (args[0]) {
            case "write": write(directory); break;
            case "read": read(directory); break;
            case "routes": routes(directory); break;
            case "owner": owner(directory); break;
            case "completion": completion(directory); break;
            default: throw new AssertionError("Unknown scenario");
        }
        System.out.println("Pending FCM " + args[0] + " OK");
    }
}
