package megler;

import android.app.Activity;
import android.content.ComponentName;
import android.content.ContextWrapper;
import android.content.Intent;
import com.google.android.gms.auth.api.signin.GoogleSignInAccount;
import com.google.android.gms.auth.api.signin.internal.SignInConfiguration;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;

public final class SharedMicrogSignInTest {
    private static final String APP = "example.client";
    private static final ClassLoader LOADER = SharedMicrogSignInTest.class.getClassLoader();

    private static Intent request(String pkg) {
        return new Intent(SharedMicrogSignIn.ACTION).setPackage(GooglePackages.GMS)
            .putExtra("config", new SignInConfiguration(pkg));
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static void rejected(Runnable action) {
        try { action.run(); }
        catch (IllegalArgumentException | IllegalStateException | SecurityException expected) { return; }
        throw new AssertionError("Invalid request accepted");
    }

    private static final class Ui implements SharedMicrogSignIn.Ui {
        volatile long generation;
        int dismissals;
        volatile SharedMicrogSignIn.Completion result;
        @Override public long show() { return ++generation; }
        @Override public void launch(Intent intent, ComponentName caller, long id,
                                     SharedMicrogSignIn.Completion completion) {
            check(SharedMicrogSignIn.SCREEN.equals(intent.getComponent().getClassName()), "unexpected screen");
            check(APP.equals(caller.getPackageName()), "wrong caller identity");
            SignInConfiguration config = intent.getParcelableExtra("config");
            check(APP.equals(config.getPackageName()), "configuration did not survive serialization");
            result = completion;
        }
        @Override public void dismiss(long id) {
            check(id == generation, "stale sign-in surface dismissed");
            dismissals++;
        }
    }

    private static void dispatch(LinkedBlockingQueue<Runnable> callbacks) throws InterruptedException {
        Runnable callback = callbacks.poll(5, TimeUnit.SECONDS);
        check(callback != null, "missing sign-in callback");
        callback.run();
    }

    public static void main(String[] args) throws Exception {
        byte[] malformed = SharedMicrogSignIn.request(request(APP));
        malformed[12] = (byte) 0xff;
        rejected(() -> SharedMicrogSignIn.workerIntent(malformed, APP, LOADER));
        rejected(() -> SharedMicrogSignIn.request(request(APP).setClassName(GooglePackages.GMS, "PrivateActivity")));

        Ui ui = new Ui();
        SharedMicrogServiceRouter worker = new SharedMicrogServiceRouter(new ContextWrapper(null), intent -> null);
        worker.attachSignIn(new SharedMicrogSignIn.Server(APP, LOADER, ui));
        InetAddress loopback = InetAddress.getLoopbackAddress();
        LinkedBlockingQueue<Runnable> callbacks = new LinkedBlockingQueue<>();
        try (SharedMicrogServiceRouter server = worker;
             ServerSocket listener = new ServerSocket(0, 1, loopback);
             Socket clientSocket = new Socket(loopback, listener.getLocalPort());
             Socket serverSocket = listener.accept()) {
            BinderBridge serverBridge = new BinderBridge(serverSocket.getInputStream(), serverSocket.getOutputStream(),
                server.root(), serverSocket::close, 11001, 50001);
            BinderBridge clientBridge = new BinderBridge(clientSocket.getInputStream(), clientSocket.getOutputStream(),
                null, clientSocket::close);
            try (SharedMicrogClientRouter client = new SharedMicrogClientRouter(clientBridge.remoteRoot(), callbacks::add,
                    (intent, permission, also, holdsAlso, uid, pkg) -> {})) {
                int[] completions = {0};
                rejected(() -> client.startSignIn(request("example.other"), LOADER, (code, result) -> {
                    throw new AssertionError("Wrong app received a result");
                }));
                check(ui.generation == 0, "Wrong package could open authentication UI");
                client.startSignIn(request(APP), LOADER, (code, result) -> {
                    check(code == Activity.RESULT_OK && result.getIntExtra("errorCode", -1) == 7,
                        "worker result lost");
                    GoogleSignInAccount account = result.getParcelableExtra("googleSignInAccount");
                    check(account != null && account.fixtureId == 9, "Parcelable account was not restored");
                    check(!result.hasExtra("private"), "private extras crossed the channel");
                    completions[0]++;
                });
                rejected(() -> client.startSignIn(request(APP), LOADER, (code, result) -> {}));
                SharedMicrogSignIn.Completion first = ui.result;
                first.finish(Activity.RESULT_OK, new Intent().putExtra("errorCode", 7).putExtra("private", "fixture")
                    .putExtra("googleSignInAccount", new GoogleSignInAccount(9)));
                first.finish(Activity.RESULT_CANCELED, null);
                dispatch(callbacks);
                check(completions[0] == 1 && ui.dismissals == 1, "result or cleanup repeated");
                client.startSignIn(request(APP), LOADER, (code, result) -> {
                    check(code == Activity.RESULT_CANCELED && result == null, "cancellation result lost");
                    completions[0]++;
                });
                first.finish(Activity.RESULT_OK, null);
                ui.result.finish(Activity.RESULT_CANCELED, null);
                dispatch(callbacks);
                check(completions[0] == 2 && ui.dismissals == 2, "stale result affected the new request");
                client.startSignIn(request(APP), LOADER, (code, result) -> {
                    check(code == Activity.RESULT_CANCELED && result == null, "channel death did not cancel sign-in");
                    completions[0]++;
                });
                serverBridge.close();
                dispatch(callbacks);
                check(completions[0] == 3, "channel death result lost");
            } finally {
                clientBridge.close();
                serverBridge.close();
            }
        }
        check(ui.dismissals == 3, "closing the worker did not release sign-in UI");
        System.out.println("SharedMicrogSignInTest PASS");
    }
}
