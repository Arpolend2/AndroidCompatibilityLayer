package megler;

import android.accounts.Account;
import android.accounts.AccountAuthenticatorResponse;
import android.accounts.AccountManager;
import android.accounts.IAccountAuthenticatorResponse;
import android.content.Intent;
import android.os.Bundle;
import android.os.RemoteException;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

public final class SharedMicrogAccountsTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static final class Callback extends IAccountAuthenticatorResponse.Stub {
        final CountDownLatch done = new CountDownLatch(1);
        volatile Bundle result;
        volatile int error;
        @Override public void onResult(Bundle result) { this.result = result; done.countDown(); }
        @Override public void onRequestContinued() { }
        @Override public void onError(int code, String message) { error = code; done.countDown(); }
        void await() throws Exception { check(done.await(10, TimeUnit.SECONDS), "account callback timed out"); }
    }

    private static void child() throws Exception {
        AtomicBoolean screenLaunched = new AtomicBoolean();
        AtomicBoolean screenDismissed = new AtomicBoolean();
        AtomicBoolean screenBusy = new AtomicBoolean();
        CountDownLatch firstScreenReady = new CountDownLatch(1);
        SharedMicrogAccounts.Engine engine = new SharedMicrogAccounts.Engine() {
            @Override public Account[] accounts() {
                return new Account[] { new Account("fixture.account", SharedMicrogAccounts.GOOGLE) };
            }
            @Override public AutoCloseable start(int operation, Account account, String tokenType, String[] features,
                                                  Bundle options, AccountAuthenticatorResponse response) {
                check("fixture.client".equals(options.getString(AccountManager.KEY_ANDROID_PACKAGE_NAME)), "channel package");
                check(options.getInt(AccountManager.KEY_CALLER_UID) == 11001, "channel uid");
                check(options.getInt(AccountManager.KEY_CALLER_PID) == 50001, "channel pid");
                String mode = options.getString("fixture.mode");
                if ("delayed".equals(mode)) return () -> { };
                Bundle answer = new Bundle();
                if (operation == SharedMicrogAccounts.OP_FEATURES) {
                    answer.putBoolean(AccountManager.KEY_BOOLEAN_RESULT, true);
                } else if ("screen".equals(mode) || "screen-hold".equals(mode) ||
                           "screen-busy".equals(mode) || "screen-return".equals(mode)) {
                    if ("screen-busy".equals(mode)) {
                        try { check(firstScreenReady.await(10, TimeUnit.SECONDS), "first screen did not start"); }
                        catch (InterruptedException e) { Thread.currentThread().interrupt(); throw new RuntimeException(e); }
                    }
                    answer.putParcelable(AccountManager.KEY_INTENT,
                        new Intent().setClassName("com.google.android.gms", "fixture.Login"));
                    response.onResult(answer);
                    if ("screen-return".equals(mode)) {
                        Thread completion = new Thread(() -> {
                            long deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(5);
                            while (!screenLaunched.get() && System.nanoTime() < deadline) {
                                try { Thread.sleep(5); }
                                catch (InterruptedException e) { Thread.currentThread().interrupt(); return; }
                            }
                            Bundle result = new Bundle();
                            result.putString(AccountManager.KEY_ACCOUNT_NAME, "fixture.account");
                            result.putString(AccountManager.KEY_ACCOUNT_TYPE, SharedMicrogAccounts.GOOGLE);
                            response.onResult(result);
                        });
                        completion.setDaemon(true);
                        completion.start();
                        return () -> {};
                    }
                    if ("screen-hold".equals(mode)) {
                        firstScreenReady.countDown();
                        return () -> { };
                    }
                    if ("screen-busy".equals(mode)) return () -> { };
                    Thread completion = new Thread(() -> {
                        try { Thread.sleep(100); }
                        catch (InterruptedException e) { Thread.currentThread().interrupt(); return; }
                        Bundle result = new Bundle();
                        result.putString(AccountManager.KEY_ACCOUNT_NAME, "fixture.account");
                        result.putString(AccountManager.KEY_ACCOUNT_TYPE, SharedMicrogAccounts.GOOGLE);
                        result.putString(AccountManager.KEY_AUTHTOKEN, "test-only-value");
                        response.onResult(result);
                    });
                    completion.setDaemon(true);
                    completion.start();
                    return () -> { };
                } else if ("screen-rejected".equals(mode)) {
                    answer.putParcelable(AccountManager.KEY_INTENT,
                        new Intent().setClassName("com.google.android.gms", "fixture.NotLogin"));
                } else {
                    answer.putString(AccountManager.KEY_ACCOUNT_NAME,
                        "wrong".equals(mode) ? "fixture.other" : "fixture.account");
                    answer.putString(AccountManager.KEY_ACCOUNT_TYPE, SharedMicrogAccounts.GOOGLE);
                    answer.putString(AccountManager.KEY_AUTHTOKEN, "test-only-value");
                    answer.putString(AccountManager.KEY_PASSWORD, "test-only-private-value");
                }
                response.onResult(answer);
                return () -> { };
            }
        };
        SharedMicrogAccounts.Server server = new SharedMicrogAccounts.Server(engine,
            new SharedMicrogAccounts.Foreground() {
                @Override public long launch(long channelId, Intent intent) {
                    if (channelId != 1 || intent.getComponent() == null ||
                            !"com.google.android.gms".equals(intent.getComponent().getPackageName()) ||
                            !"fixture.Login".equals(intent.getComponent().getClassName()))
                        return 0;
                    if (!screenBusy.compareAndSet(false, true)) return 0;
                    screenLaunched.set(true);
                    return 17;
                }
                @Override public void dismiss(long channelId, long generation) {
                    if (channelId == 1 && generation == 17) {
                        screenDismissed.set(true);
                        screenBusy.set(false);
                    }
                }
            }, 1, "fixture.client", 11001, 50001);
        BinderBridge bridge = new BinderBridge(System.in, System.out, server.binder());
        try { bridge.awaitClosed(); }
        finally {
            server.close();
            check(screenLaunched.get(), "trusted sign-in screen launched in worker");
            check(screenDismissed.get(), "trusted sign-in screen dismissed after authenticator result");
        }
    }

    private static void accountUiDisconnect() throws Exception {
        android.os.Binder service = new android.os.Binder() {
            @Override protected boolean onTransact(int code, android.os.Parcel data,
                                                   android.os.Parcel reply, int flags) {
                reply.writeNoException();
                return true;
            }
        };
        SharedMicrogAccounts.Client client = new SharedMicrogAccounts.Client(service);
        Callback callback = new Callback();
        client.launchAccountUi("fixture-token", callback);
        boolean rejected = false;
        try { client.launchAccountUi("fixture-token", new Callback()); }
        catch (RemoteException expected) { rejected = true; }
        check(rejected, "one active UI launch per token");
        client.close();
        callback.await();
        check(callback.error == AccountManager.ERROR_CODE_REMOTE_EXCEPTION,
            "disconnect finishes the pending UI result");
    }

    private static void accountUiCompletesDuringLaunch() throws Exception {
        java.util.concurrent.atomic.AtomicReference<AccountAuthenticatorResponse> authenticator =
            new java.util.concurrent.atomic.AtomicReference<>();
        SharedMicrogAccounts.Engine engine = new SharedMicrogAccounts.Engine() {
            @Override public Account[] accounts() {
                return new Account[] { new Account("fixture.account", SharedMicrogAccounts.GOOGLE) };
            }
            @Override public AutoCloseable start(int operation, Account account, String tokenType, String[] features,
                    Bundle options, AccountAuthenticatorResponse response) {
                authenticator.set(response);
                Bundle result = new Bundle();
                result.putParcelable(AccountManager.KEY_INTENT,
                    new Intent().setClassName("com.google.android.gms", "fixture.Login"));
                response.onResult(result);
                return () -> {};
            }
        };
        SharedMicrogAccounts.Server server = new SharedMicrogAccounts.Server(engine,
            new SharedMicrogAccounts.Foreground() {
                @Override public long launch(long channelId, Intent intent) {
                    Bundle result = new Bundle();
                    result.putString(AccountManager.KEY_ACCOUNT_NAME, "fixture.account");
                    result.putString(AccountManager.KEY_ACCOUNT_TYPE, SharedMicrogAccounts.GOOGLE);
                    authenticator.get().onResult(result);
                    return 0;
                }
                @Override public void dismiss(long channelId, long generation) { }
            }, 1, "fixture.client", 11001, 50001);
        SharedMicrogAccounts.Client client = new SharedMicrogAccounts.Client(server.binder());
        try {
            Callback handoff = new Callback();
            client.add(null, null, null, true, handoff);
            handoff.await();
            Intent intent = handoff.result.getParcelable(AccountManager.KEY_INTENT);
            Callback completion = new Callback();
            client.launchAccountUi(SharedMicrogAccounts.accountUiToken(intent), completion);
            completion.await();
            check(completion.result != null &&
                "fixture.account".equals(completion.result.getString(AccountManager.KEY_ACCOUNT_NAME)),
                "completed account result wins a simultaneous failed launch");
        } finally { client.close(); server.close(); }
    }

    public static void main(String[] args) throws Exception {
        if (args.length == 1 && "child".equals(args[0])) { child(); return; }
        accountUiDisconnect();
        accountUiCompletesDuringLaunch();
        String javaExe = System.getProperty("java.home") + java.io.File.separator + "bin" + java.io.File.separator + "java";
        Process child = new ProcessBuilder(javaExe, "-cp", System.getProperty("java.class.path"),
            SharedMicrogAccountsTest.class.getName(), "child").redirectError(ProcessBuilder.Redirect.INHERIT).start();
        BinderBridge bridge = new BinderBridge(child.getInputStream(), child.getOutputStream(), null);
        SharedMicrogAccounts.Client client = new SharedMicrogAccounts.Client(bridge.remoteRoot());
        try {
            Account[] accounts = client.accounts();
            check(accounts.length == 1 && "fixture.account".equals(accounts[0].name), "account list");
            Bundle options = new Bundle();
            options.putString(AccountManager.KEY_ANDROID_PACKAGE_NAME, "spoofed");
            options.putInt(AccountManager.KEY_CALLER_UID, 9);
            options.putInt(AccountManager.KEY_CALLER_PID, 9);
            Callback add = new Callback();
            client.add(null, null, options, add);
            add.await();
            check(add.result != null && add.result.size() == 2 &&
                !add.result.containsKey(AccountManager.KEY_PASSWORD) &&
                !add.result.containsKey(AccountManager.KEY_AUTHTOKEN), "add result is restricted");

            options.putString("fixture.mode", "screen-return");
            Callback returnedIntent = new Callback();
            client.add(null, null, options, true, returnedIntent);
            returnedIntent.await();
            Intent proxyIntent = returnedIntent.result == null ? null :
                returnedIntent.result.getParcelable(AccountManager.KEY_INTENT);
            check(proxyIntent != null && SharedMicrogAccounts.isAccountUiIntent(proxyIntent) &&
                proxyIntent.getComponent() == null && proxyIntent.getStringExtra(
                    "megler.sharedmicrog.accountUiToken") != null,
                "add without an Activity returns an opaque app-side authenticator intent");
            String uiToken = SharedMicrogAccounts.accountUiToken(proxyIntent);
            proxyIntent.putExtra(Intent.EXTRA_REFERRER, android.net.Uri.parse("android-app://fixture.client"));
            check(uiToken.equals(SharedMicrogAccounts.accountUiToken(proxyIntent)),
                "Activity-provided referrer does not invalidate the handoff");
            proxyIntent.putExtra("unexpected", "value");
            check(SharedMicrogAccounts.accountUiToken(proxyIntent) == null, "unrelated handoff extras are rejected");
            proxyIntent.removeExtra("unexpected");
            Callback uiResult = new Callback();
            client.launchAccountUi(SharedMicrogAccounts.accountUiToken(proxyIntent), uiResult);
            uiResult.await();
            check(uiResult.result != null &&
                "fixture.account".equals(uiResult.result.getString(AccountManager.KEY_ACCOUNT_NAME)) &&
                !uiResult.result.containsKey(AccountManager.KEY_AUTHTOKEN),
                "app-launched authenticator screen returns a restricted account result");
            boolean repeatedUiRejected = false;
            try { client.launchAccountUi(SharedMicrogAccounts.accountUiToken(proxyIntent), new Callback()); }
            catch (RemoteException expected) { repeatedUiRejected = true; }
            check(repeatedUiRejected, "account UI handoff is one-shot");

            options.putString("fixture.mode", "normal");
            Callback token = new Callback();
            client.token(accounts[0], "fixture.scope", options, token);
            token.await();
            check(token.result != null && token.result.size() == 3 &&
                "test-only-value".equals(token.result.getString(AccountManager.KEY_AUTHTOKEN)) &&
                !token.result.containsKey(AccountManager.KEY_PASSWORD), "token result is restricted");

            Callback features = new Callback();
            client.hasFeatures(accounts[0], new String[] { "fixture.feature" }, options, features);
            features.await();
            check(features.result != null && features.result.size() == 1 &&
                features.result.getBoolean(AccountManager.KEY_BOOLEAN_RESULT), "features result is restricted");

            options.putString("fixture.mode", "wrong");
            Callback mismatch = new Callback();
            client.token(accounts[0], "fixture.scope", options, mismatch);
            mismatch.await();
            check(mismatch.result == null && mismatch.error == AccountManager.ERROR_CODE_INVALID_RESPONSE, "wrong account rejected");

            options.putString("fixture.mode", "screen-hold");
            Callback firstScreen = new Callback();
            int firstId = client.add(null, null, options, firstScreen);
            options.putString("fixture.mode", "screen-busy");
            Callback busyScreen = new Callback();
            client.add(null, null, options, busyScreen);
            busyScreen.await();
            check(busyScreen.result == null && busyScreen.error == AccountManager.ERROR_CODE_REMOTE_EXCEPTION,
                "second sign-in is rejected while first is active");
            client.cancel(firstId);
            firstScreen.await();
            check(firstScreen.error == AccountManager.ERROR_CODE_CANCELED, "first sign-in canceled");

            options.putString("fixture.mode", "screen");
            Callback screen = new Callback();
            client.token(accounts[0], "fixture.scope", options, screen);
            screen.await();
            check(screen.result != null && screen.error == 0 &&
                "test-only-value".equals(screen.result.getString(AccountManager.KEY_AUTHTOKEN)) &&
                !screen.result.containsKey(AccountManager.KEY_INTENT) &&
                !screen.result.containsKey(AccountManager.KEY_PASSWORD),
                "sign-in screen stays private and only the authenticator token returns");

            options.putString("fixture.mode", "screen-rejected");
            Callback rejectedScreen = new Callback();
            client.add(null, null, options, rejectedScreen);
            rejectedScreen.await();
            check(rejectedScreen.result == null &&
                rejectedScreen.error == AccountManager.ERROR_CODE_REMOTE_EXCEPTION,
                "untrusted sign-in activity rejected");

            options.putString("fixture.mode", "delayed");
            Callback canceled = new Callback();
            int id = client.add(null, null, options, canceled);
            client.cancel(id);
            canceled.await();
            check(canceled.result == null && canceled.error == AccountManager.ERROR_CODE_CANCELED, "cancellation");

            Bundle bad = new Bundle();
            bad.putString(AccountManager.KEY_PASSWORD, "fixture-only-secret");
            boolean rejected = false;
            try { client.add(null, null, bad, new Callback()); }
            catch (RemoteException | RuntimeException expected) { rejected = true; }
            check(rejected, "password options rejected");
            bad = new Bundle();
            bad.putBundle("nested", new Bundle());
            rejected = false;
            try { client.add(null, null, bad, new Callback()); }
            catch (RemoteException | RuntimeException expected) { rejected = true; }
            check(rejected, "nested options rejected");

            Callback disconnected = new Callback();
            client.add(null, null, options, disconnected);
            bridge.close();
            disconnected.await();
            check(disconnected.result == null && disconnected.error == AccountManager.ERROR_CODE_REMOTE_EXCEPTION, "disconnect");
        } finally {
            client.close();
            bridge.close();
            bridge.awaitClosed();
            check(child.waitFor(10, TimeUnit.SECONDS), "child stopped");
            check(child.exitValue() == 0, "child exit");
        }
        System.out.println("SharedMicrogAccountsTest PASS");
    }
}
