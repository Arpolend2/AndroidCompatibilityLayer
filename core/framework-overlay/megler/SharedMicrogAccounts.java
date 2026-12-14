package megler;

import android.accounts.Account;
import android.accounts.AccountAuthenticatorResponse;
import android.accounts.AccountManager;
import android.accounts.IAccountAuthenticatorResponse;
import android.content.Intent;
import android.os.Binder;
import android.os.Bundle;
import android.os.IBinder;
import android.os.Parcel;
import android.os.RemoteException;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledFuture;
import java.util.concurrent.TimeUnit;
import java.util.UUID;

/** Restricted per-channel account operations; authenticator binders never leave the worker. */
public final class SharedMicrogAccounts {
    public static final String GOOGLE = "com.google";
    private static final String DESCRIPTOR = "megler.sharedmicrog.accounts";
    static final int OP_LIST = 1, OP_ADD = 2, OP_TOKEN = 3, OP_CANCEL = 4, OP_FEATURES = 5, OP_TOKEN_LABEL = 6;
    static final int OP_CONFIRM = 7, OP_UPDATE = 8, OP_UPDATE_SUGGESTED = 9, OP_EDIT = 10;
    private static final int OP_LAUNCH_UI = 11;
    private static final String ACCOUNT_UI_ACTION = "megler.action.SHARED_MICROG_ACCOUNT_UI";
    private static final String ACCOUNT_UI_TOKEN = "megler.sharedmicrog.accountUiToken";
    private static final int MAX_REQUESTS = 32, MAX_ACCOUNTS = 128, MAX_TEXT = 4096;
    private static final long TIMEOUT_SECONDS = 600;
    private static final ScheduledExecutorService TIMEOUTS = Executors.newSingleThreadScheduledExecutor(r -> {
        Thread thread = new Thread(r, "megler-microg-account-timeout");
        thread.setDaemon(true);
        return thread;
    });
    private static Channel current;
    private static final ArrayList<Runnable> channelListeners = new ArrayList<>();

    private SharedMicrogAccounts() {}

    public static boolean isAccountUiIntent(Intent intent) {
        return Client.isAccountUiIntent(intent);
    }

    public static String accountUiToken(Intent intent) {
        return Client.accountUiToken(intent);
    }

    static boolean usesAccount(int operation) {
        return operation == OP_TOKEN || operation == OP_FEATURES ||
            operation == OP_CONFIRM || operation == OP_UPDATE || operation == OP_UPDATE_SUGGESTED;
    }

    static Channel install(IBinder root) {
        Channel installed;
        synchronized (SharedMicrogAccounts.class) {
            if (root == null || current != null) throw new IllegalStateException("Shared account channel already installed");
            current = installed = new Channel(root);
        }
        notifyChannelListeners();
        return installed;
    }

    public static synchronized void addChannelListener(Runnable listener) {
        if (listener == null) throw new IllegalArgumentException("Channel listener is required");
        if (!channelListeners.contains(listener)) channelListeners.add(listener);
    }

    public static synchronized void removeChannelListener(Runnable listener) {
        channelListeners.remove(listener);
    }

    public static synchronized boolean hasChannel() { return current != null; }

    private static void notifyChannelListeners() {
        ArrayList<Runnable> listeners;
        synchronized (SharedMicrogAccounts.class) { listeners = new ArrayList<>(channelListeners); }
        for (Runnable listener : listeners) {
            try { listener.run(); }
            catch (RuntimeException e) { System.err.println("Shared microG account channel listener failed"); }
        }
    }

    static void clear(Channel expected) {
        synchronized (SharedMicrogAccounts.class) {
            if (current != expected) return;
            current = null;
        }
        expected.close();
        notifyChannelListeners();
    }

    public static Client currentClient() throws RemoteException {
        Channel channel;
        synchronized (SharedMicrogAccounts.class) { channel = current; }
        if (channel == null) throw new RemoteException("Shared account channel unavailable");
        return channel.client();
    }

    static final class Channel implements AutoCloseable {
        private final IBinder root;
        private Client client;
        private boolean closed;

        Channel(IBinder root) { this.root = root; }

        synchronized Client client() throws RemoteException {
            if (closed) throw new RemoteException("Shared account channel closed");
            if (client != null) return client;
            Parcel data = Parcel.obtain(), reply = Parcel.obtain();
            try {
                if (!root.transact(SharedMicrogServiceRouter.ACCOUNTS, data, reply, 0))
                    throw new RemoteException("Shared account service unavailable");
                reply.readException();
                IBinder accountService = reply.readStrongBinder();
                if (accountService == null) throw new RemoteException("Shared account service unavailable");
                client = new Client(accountService);
                return client;
            } finally { data.recycle(); reply.recycle(); }
        }

        @Override public synchronized void close() {
            if (closed) return;
            closed = true;
            if (client != null) client.close();
            client = null;
        }
    }

    public static final class Client implements AutoCloseable {
        private static final class Pending {
            final IAccountAuthenticatorResponse callback;
            final boolean accountResult;
            Pending(IAccountAuthenticatorResponse callback, boolean accountResult) {
                this.callback = callback;
                this.accountResult = accountResult;
            }
        }
        private final IBinder remote;
        private final AtomicInteger nextId = new AtomicInteger(1);
        private final HashMap<Integer, Pending> pending = new HashMap<>();
        private final HashMap<String, IAccountAuthenticatorResponse> pendingUi = new HashMap<>();
        private final ArrayList<Runnable> closeListeners = new ArrayList<>();
        private final IBinder.DeathRecipient death = this::close;
        private boolean closed;

        public Client(IBinder remote) throws RemoteException {
            if (remote == null) throw new IllegalArgumentException("Account service is required");
            this.remote = remote;
            remote.linkToDeath(death, 0);
        }

        public Account[] accounts() throws RemoteException {
            Parcel data = Parcel.obtain(), reply = Parcel.obtain();
            try {
                data.writeInterfaceToken(DESCRIPTOR);
                transact(OP_LIST, data, reply);
                int count = reply.readInt();
                if (count < 0 || count > MAX_ACCOUNTS) throw new RemoteException("Invalid account list");
                Account[] result = new Account[count];
                for (int i = 0; i < count; i++) {
                    String name = reply.readString();
                    if (!validText(name)) throw new RemoteException("Invalid account list");
                    result[i] = new Account(name, GOOGLE);
                }

                return result;
            } finally { data.recycle(); reply.recycle(); }
        }

        public boolean addCloseListener(Runnable listener) {
            if (listener == null) throw new IllegalArgumentException("Close listener is required");
            synchronized (pending) {
                if (closed) return false;
                if (!closeListeners.contains(listener)) closeListeners.add(listener);
                return true;
            }
        }

        public void removeCloseListener(Runnable listener) {
            synchronized (pending) { closeListeners.remove(listener); }
        }

        public int add(String tokenType, String[] features, Bundle options, IAccountAuthenticatorResponse callback)
                throws RemoteException {
            return add(tokenType, features, options, false, callback);
        }

        public int add(String tokenType, String[] features, Bundle options, boolean returnIntent,
                       IAccountAuthenticatorResponse callback) throws RemoteException {
            return start(OP_ADD, null, tokenType, features, options, returnIntent, callback);
        }

        public int token(Account account, String tokenType, Bundle options, IAccountAuthenticatorResponse callback)
                throws RemoteException {
            if (account == null || !GOOGLE.equals(account.type)) throw new IllegalArgumentException("Google account required");
            return start(OP_TOKEN, account.name, tokenType, null, options, false, callback);
        }

        public int hasFeatures(Account account, String[] features, Bundle options, IAccountAuthenticatorResponse callback)
                throws RemoteException {
            if (account == null || !GOOGLE.equals(account.type) || features == null || !validFeatures(features))
                throw new IllegalArgumentException("Google account and valid features required");
            return start(OP_FEATURES, account.name, null, features, options, false, callback);
        }

        public int tokenLabel(String tokenType, IAccountAuthenticatorResponse callback) throws RemoteException {
            if (!validText(tokenType)) throw new IllegalArgumentException("Valid token type required");
            return start(OP_TOKEN_LABEL, null, tokenType, null, null, false, callback);
        }

        public int confirmCredentials(Account account, Bundle options, IAccountAuthenticatorResponse callback)
                throws RemoteException {
            if (account == null || !GOOGLE.equals(account.type)) throw new IllegalArgumentException("Google account required");
            return start(OP_CONFIRM, account.name, null, null, options, false, callback);
        }

        public int updateCredentials(Account account, String tokenType, Bundle options,
                                     IAccountAuthenticatorResponse callback) throws RemoteException {
            if (account == null || !GOOGLE.equals(account.type)) throw new IllegalArgumentException("Google account required");
            return start(OP_UPDATE, account.name, tokenType, null, options, false, callback);
        }

        public int isCredentialsUpdateSuggested(Account account, String statusToken,
                                                 IAccountAuthenticatorResponse callback) throws RemoteException {
            if (account == null || !GOOGLE.equals(account.type)) throw new IllegalArgumentException("Google account required");
            return start(OP_UPDATE_SUGGESTED, account.name, statusToken, null, null, false, callback);
        }

        public int editProperties(IAccountAuthenticatorResponse callback) throws RemoteException {
            return start(OP_EDIT, null, null, null, null, false, callback);
        }

        private int start(int operation, String name, String tokenType, String[] features, Bundle options,
                          boolean returnIntent, IAccountAuthenticatorResponse callback) throws RemoteException {
            if (callback == null) throw new IllegalArgumentException("Account callback is required");
            final int id;
            synchronized (pending) {
                if (closed || pending.size() >= MAX_REQUESTS) throw new RemoteException("Account channel unavailable");
                int candidate;
                do {
                    candidate = nextId.getAndUpdate(value -> value == Integer.MAX_VALUE ? 1 : value + 1);
                } while (pending.containsKey(candidate));
                id = candidate;
                pending.put(id, new Pending(callback, operation == OP_ADD || operation == OP_TOKEN));
            }
            IAccountAuthenticatorResponse response = new IAccountAuthenticatorResponse.Stub() {
                @Override public void onResult(Bundle result) { deliver(id, result, 0, null); }
                @Override public void onRequestContinued() { }
                @Override public void onError(int code, String message) { deliver(id, null, code, message); }
            };
            Parcel data = Parcel.obtain(), reply = Parcel.obtain();
            try {
                data.writeInterfaceToken(DESCRIPTOR);
                data.writeInt(id);
                if (usesAccount(operation)) data.writeString(name);
                data.writeString(tokenType);
                if (operation == OP_ADD || operation == OP_FEATURES) data.writeStringArray(features);
                if (operation == OP_ADD) data.writeInt(returnIntent ? 1 : 0);
                data.writeTypedObject(options, 0);
                data.writeStrongBinder(response.asBinder());
                transact(operation, data, reply);
                return id;
            } catch (RemoteException | RuntimeException e) {
                Pending removed;
                synchronized (pending) { removed = pending.remove(id); }
                if (removed != null && removed.accountResult)
                    System.err.println("Shared microG client account result: failed");
                throw e;
            } finally { data.recycle(); reply.recycle(); }
        }

        public void cancel(int id) throws RemoteException {
            Parcel data = Parcel.obtain(), reply = Parcel.obtain();
            try {
                data.writeInterfaceToken(DESCRIPTOR);
                data.writeInt(id);
                transact(OP_CANCEL, data, reply);
            } finally { data.recycle(); reply.recycle(); }
        }

        public void launchAccountUi(String token, IAccountAuthenticatorResponse callback) throws RemoteException {
            if (!validText(token) || callback == null) throw new IllegalArgumentException("Account UI request required");
            synchronized (pending) {
                if (closed || pendingUi.size() >= MAX_REQUESTS || pendingUi.containsKey(token))
                    throw new RemoteException("Account UI channel unavailable");
                pendingUi.put(token, callback);
            }
            IAccountAuthenticatorResponse response = new IAccountAuthenticatorResponse.Stub() {
                @Override public void onResult(Bundle result) { deliverUi(token, result, 0, null); }
                @Override public void onRequestContinued() { }
                @Override public void onError(int code, String message) { deliverUi(token, null, code, message); }
            };
            Parcel data = Parcel.obtain(), reply = Parcel.obtain();
            try {
                data.writeInterfaceToken(DESCRIPTOR);
                data.writeString(token);
                data.writeStrongBinder(response.asBinder());
                transact(OP_LAUNCH_UI, data, reply);
            } catch (RemoteException | RuntimeException e) {
                synchronized (pending) { pendingUi.remove(token); }
                throw e;
            } finally { data.recycle(); reply.recycle(); }
        }

        private void deliverUi(String token, Bundle result, int code, String message) {
            IAccountAuthenticatorResponse callback;
            synchronized (pending) { callback = pendingUi.remove(token); }
            if (callback == null) return;
            try {
                if (result != null) callback.onResult(result);
                else callback.onError(code, message);
            } catch (RemoteException e) {
                System.err.println("Shared microG account UI callback failed");
            }
        }

        public static boolean isAccountUiIntent(Intent intent) {
            return intent != null && ACCOUNT_UI_ACTION.equals(intent.getAction()) &&
                Native.packageName().equals(intent.getPackage()) && intent.getComponent() == null;
        }

        public static String accountUiToken(Intent intent) {
            if (!isAccountUiIntent(intent) || intent.getExtras() == null) return null;
            Bundle extras = intent.getExtras();
            for (String key : extras.keySet()) {
                if (!ACCOUNT_UI_TOKEN.equals(key) && !Intent.EXTRA_REFERRER.equals(key)) return null;
            }
            if (extras.containsKey(Intent.EXTRA_REFERRER) &&
                    !(extras.get(Intent.EXTRA_REFERRER) instanceof android.net.Uri)) return null;
            String token = intent.getStringExtra(ACCOUNT_UI_TOKEN);
            return validText(token) ? token : null;
        }

        private void transact(int code, Parcel data, Parcel reply) throws RemoteException {
            synchronized (pending) {
                if (closed) throw new RemoteException("Account channel closed");
            }
            if (!remote.transact(code, data, reply, 0))
                throw new RemoteException("Account operation rejected");
            reply.readException();
        }

        private void deliver(int id, Bundle result, int code, String message) {
            Pending request;
            synchronized (pending) { request = pending.remove(id); }
            if (request == null) return;
            if (request.accountResult)
                System.err.println(result != null ? "Shared microG client account result: success" :
                    code == AccountManager.ERROR_CODE_CANCELED ? "Shared microG client account result: cancelled" :
                    "Shared microG client account result: failed");
            try {
                if (result != null) request.callback.onResult(result);
                else request.callback.onError(code, message);
            } catch (RemoteException e) {
                System.err.println("Shared microG client account callback failed");
            }
        }

        @Override public void close() {
            ArrayList<Pending> callbacks;
            ArrayList<IAccountAuthenticatorResponse> uiCallbacks;
            ArrayList<Runnable> listeners;
            synchronized (pending) {
                if (closed) return;
                closed = true;
                callbacks = new ArrayList<>(pending.values());
                pending.clear();
                uiCallbacks = new ArrayList<>(pendingUi.values());
                pendingUi.clear();
                listeners = new ArrayList<>(closeListeners);
                closeListeners.clear();
            }
            remote.unlinkToDeath(death, 0);
            for (Runnable listener : listeners) {
                try { listener.run(); }
                catch (RuntimeException e) { System.err.println("Shared microG account close listener failed"); }
            }
            for (Pending request : callbacks) {
                if (request.accountResult)
                    System.err.println("Shared microG client account result: failed");
                try { request.callback.onError(AccountManager.ERROR_CODE_REMOTE_EXCEPTION, "Account channel closed"); }
                catch (RemoteException e) { System.err.println("Shared microG client account callback failed"); }
            }
            for (IAccountAuthenticatorResponse callback : uiCallbacks) {
                try { callback.onError(AccountManager.ERROR_CODE_REMOTE_EXCEPTION, "Account channel closed"); }
                catch (RemoteException e) { System.err.println("Shared microG client account UI callback failed"); }
            }
        }
    }

    interface Engine {
        Account[] accounts();
        AutoCloseable start(int operation, Account account, String tokenType, String[] features,
                            Bundle options, AccountAuthenticatorResponse response) throws Exception;
    }

    interface Foreground {
        long launch(long channelId, Intent intent);
        void dismiss(long channelId, long generation);
    }

    static final class Server implements AutoCloseable {
        private enum Outcome { VALIDATED, ERROR, CANCELED, TIMEOUT, CHANNEL_CLOSED }
        private final Engine engine;
        private final Foreground foreground;
        private final long channelId;
        private final String packageName;
        private final int uid, pid;
        private final HashMap<Integer, Request> pending = new HashMap<>();
        private final HashMap<String, Request> accountUiRequests = new HashMap<>();
        private boolean closed;

        Server(Engine engine, Foreground foreground, long channelId, String packageName, int uid, int pid) {
            if (engine == null || foreground == null || channelId <= 0 ||
                    !validText(packageName) || uid < 0 || pid <= 0)
                throw new IllegalArgumentException("Invalid shared account channel");
            this.engine = engine;
            this.foreground = foreground;
            this.channelId = channelId;
            this.packageName = packageName;
            this.uid = uid;
            this.pid = pid;
        }

        private final Binder binder = new Binder() {
            @Override protected boolean onTransact(int code, Parcel data, Parcel reply, int flags)
                    throws RemoteException {
                if (code == OP_LAUNCH_UI) {
                    data.enforceInterface(DESCRIPTOR);
                    if (flags != 0 || reply == null) throw new RemoteException("Synchronous account UI request required");
                    String token = data.readString();
                    IAccountAuthenticatorResponse callback =
                        IAccountAuthenticatorResponse.Stub.asInterface(data.readStrongBinder());
                    if (!validText(token) || callback == null || data.dataAvail() != 0)
                        throw new RemoteException("Invalid account UI request");
                    Request request;
                    synchronized (pending) { request = accountUiRequests.get(token); }
                    if (request == null) throw new RemoteException("Account UI request is unavailable");
                    request.launchAccountUi(callback);
                    reply.writeNoException();
                    return true;
                }
                if (code < OP_LIST || code > OP_EDIT) return false;
                data.enforceInterface(DESCRIPTOR);
                if (flags != 0 || reply == null) throw new RemoteException("Synchronous account request required");
                if (code == OP_LIST) {
                    synchronized (pending) {
                        if (closed) throw new RemoteException("Account channel closed");
                    }
                    if (data.dataAvail() != 0) throw new RemoteException("Invalid account list request");
                    Account[] accounts = engine.accounts();
                    if (accounts == null || accounts.length > MAX_ACCOUNTS)
                        throw new RemoteException("Invalid account list");
                    for (Account account : accounts) {
                        if (account == null || !GOOGLE.equals(account.type) || !validText(account.name))
                            throw new RemoteException("Invalid account list");
                    }
                    reply.writeNoException();
                    reply.writeInt(accounts.length);
                    for (Account account : accounts) {
                        reply.writeString(account.name);
                    }
                    return true;
                }
                int id = data.readInt();
                if (id <= 0) throw new RemoteException("Invalid account request");
                if (code == OP_CANCEL) {
                    if (data.dataAvail() != 0) throw new RemoteException("Invalid account cancellation");
                    Request request;
                    synchronized (pending) { request = pending.get(id); }
                    if (request != null) request.fail(AccountManager.ERROR_CODE_CANCELED, "Account request canceled");
                    reply.writeNoException();
                    return true;
                }
                String name = usesAccount(code) ? data.readString() : null;
                String tokenType = data.readString();
                String[] features = code == OP_ADD || code == OP_FEATURES ? data.createStringArray() : null;
                int rawReturnIntent = code == OP_ADD ? data.readInt() : 0;
                if (rawReturnIntent != 0 && rawReturnIntent != 1)
                    throw new RemoteException("Invalid account UI mode");
                Bundle options = data.readTypedObject(Bundle.CREATOR);
                IAccountAuthenticatorResponse response = IAccountAuthenticatorResponse.Stub.asInterface(data.readStrongBinder());
                if (data.dataAvail() != 0) throw new RemoteException("Invalid account request");
                if (response == null || (usesAccount(code) && !validText(name)) ||
                        ((code == OP_TOKEN || code == OP_TOKEN_LABEL) && !validText(tokenType)) ||
                        (tokenType != null && !validText(tokenType)) ||
                        ((code == OP_TOKEN_LABEL || code == OP_UPDATE_SUGGESTED) && options != null) ||
                        (code == OP_EDIT && (tokenType != null || options != null)) ||
                        !validFeatures(features) || (code == OP_FEATURES && features == null))
                    throw new RemoteException("Invalid account request");
                if (usesAccount(code) && !containsAccount(engine.accounts(), name))
                    throw new RemoteException("Google account is unavailable");
                Bundle safeOptions = copyOptions(options);
                safeOptions.putString(AccountManager.KEY_ANDROID_PACKAGE_NAME, packageName);
                safeOptions.putInt(AccountManager.KEY_CALLER_UID, uid);
                safeOptions.putInt(AccountManager.KEY_CALLER_PID, pid);
                Request request = new Request(id, code, name, rawReturnIntent != 0, response);
                synchronized (pending) {
                    if (closed || pending.size() >= MAX_REQUESTS || pending.containsKey(id))
                        throw new RemoteException("Account request registry unavailable");
                    pending.put(id, request);
                }
                request.schedule();
                request.start(tokenType, features, safeOptions);
                reply.writeNoException();
                return true;
            }
        };

        IBinder binder() { return binder; }

        private final class Request {
            final int id;
            final int operationCode;
            final boolean add;
            final String name;
            final IAccountAuthenticatorResponse response;
            final AccountAuthenticatorResponse authenticatorResponse;
            final boolean returnIntent;
            final String uiToken;
            boolean finished;
            long uiGeneration;
            AutoCloseable operation;
            ScheduledFuture<?> timeout;
            IAccountAuthenticatorResponse uiResponse;
            boolean uiStarted;
            Intent screenIntent;

            Request(int id, int operation, String name, boolean returnIntent, IAccountAuthenticatorResponse response) {
                this.id = id;
                this.operationCode = operation;
                this.add = operation == OP_ADD;
                this.name = name;
                this.returnIntent = returnIntent && operation == OP_ADD;
                this.uiToken = this.returnIntent ? UUID.randomUUID().toString() : null;
                this.response = response;
                this.authenticatorResponse = new AccountAuthenticatorResponse(new IAccountAuthenticatorResponse.Stub() {
                    @Override public void onResult(Bundle result) { Request.this.result(result); }
                    @Override public void onRequestContinued() { }
                    @Override public void onError(int code, String message) {
                        fail(code, "Authenticator rejected account request");
                    }
                });
            }

            void schedule() {
                synchronized (this) {
                    if (!finished) timeout = TIMEOUTS.schedule(
                        this::timedOut,
                        TIMEOUT_SECONDS, TimeUnit.SECONDS);
                }
            }

            void timedOut() {
                fail(AccountManager.ERROR_CODE_CANCELED, "Account request timed out", Outcome.TIMEOUT);
            }

            void start(String tokenType, String[] features, Bundle options) {
                Thread thread = new Thread(() -> {
                    try {
                        synchronized (this) { if (finished) return; }
                        AutoCloseable started = engine.start(operationCode, name == null ? null : new Account(name, GOOGLE),
                            tokenType, features, options, authenticatorResponse);
                        synchronized (this) {
                            if (!finished) { operation = started; return; }
                        }
                        closeOperation(started);
                    } catch (Exception e) {
                        fail(AccountManager.ERROR_CODE_REMOTE_EXCEPTION, "Authenticator unavailable");
                    }
                }, "megler-microg-account-request");
                thread.setDaemon(true);
                thread.start();
            }

            void result(Bundle value) {
                if (value == null) { fail(AccountManager.ERROR_CODE_INVALID_RESPONSE, "Invalid authenticator response"); return; }
                Object screen = value.get(AccountManager.KEY_INTENT);
                if (operationCode == OP_TOKEN_LABEL) {
                    if (value.containsKey(AccountManager.KEY_ERROR_CODE)) {
                        fail(value.getInt(AccountManager.KEY_ERROR_CODE), "Authenticator rejected token label request");
                        return;
                    }
                    Object label = value.get(AccountManager.KEY_AUTH_TOKEN_LABEL);
                    if (screen != null || !value.containsKey(AccountManager.KEY_AUTH_TOKEN_LABEL) ||
                            (label != null && (!(label instanceof String) || ((String) label).length() > MAX_TEXT))) {
                        fail(AccountManager.ERROR_CODE_INVALID_RESPONSE, "Invalid token label response");
                        return;
                    }
                    Bundle safe = new Bundle();
                    safe.putString(AccountManager.KEY_AUTH_TOKEN_LABEL, (String) label);
                    complete(safe, 0, null, Outcome.VALIDATED);
                    return;
                }
                if (screen != null && !(screen instanceof Intent)) {
                    fail(AccountManager.ERROR_CODE_INVALID_RESPONSE, "Invalid authenticator response");
                    return;
                }
                Intent intent = (Intent) screen;
                if (intent != null) {
                    if (operationCode == OP_UPDATE_SUGGESTED) {
                        fail(AccountManager.ERROR_CODE_INVALID_RESPONSE, "Credential status cannot launch UI");
                        return;
                    }
                    if (returnIntent) {
                        if (intent.getComponent() == null ||
                                !"com.google.android.gms".equals(intent.getComponent().getPackageName())) {
                            fail(AccountManager.ERROR_CODE_REMOTE_EXCEPTION, "Authenticator screen is unavailable");
                            return;
                        }
                        Bundle handoff = new Bundle();
                        handoff.putParcelable(AccountManager.KEY_INTENT, new Intent(ACCOUNT_UI_ACTION)
                            .setPackage(packageName).putExtra(ACCOUNT_UI_TOKEN, uiToken));
                        synchronized (this) {
                            if (finished) return;
                            screenIntent = intent;
                            synchronized (pending) {
                                if (closed) return;
                                accountUiRequests.put(uiToken, this);
                            }
                        }
                        try { response.onResult(handoff); }
                        catch (RemoteException e) {
                            fail(AccountManager.ERROR_CODE_REMOTE_EXCEPTION, "Account UI handoff failed");
                        }
                        return;
                    }
                    synchronized (this) {
                        if (finished) return;
                        try {
                            long generation = foreground.launch(channelId, intent);
                            if (generation != 0) {
                                uiGeneration = generation;
                                return;
                            }
                        }
                        catch (RuntimeException e) {
                            System.err.println("Shared microG account screen launch failed");
                        }
                    }
                    fail(AccountManager.ERROR_CODE_REMOTE_EXCEPTION,
                        "Another Google sign-in is active or the account screen is unavailable");
                    return;
                }
                if (value.containsKey(AccountManager.KEY_ERROR_CODE)) {
                    fail(value.getInt(AccountManager.KEY_ERROR_CODE), "Authenticator rejected account request");
                    return;
                }
                if (operationCode == OP_EDIT) {
                    Bundle safe = new Bundle();
                    Object changed = value.get(AccountManager.KEY_BOOLEAN_RESULT);
                    if (value.containsKey(AccountManager.KEY_BOOLEAN_RESULT)) {
                        if (!(changed instanceof Boolean)) {
                            fail(AccountManager.ERROR_CODE_INVALID_RESPONSE, "Invalid authenticator property result");
                            return;
                        }
                        safe.putBoolean(AccountManager.KEY_BOOLEAN_RESULT, (Boolean) changed);
                    }
                    complete(safe, 0, null, Outcome.VALIDATED);
                    return;
                }
                String resultName = value.getString(AccountManager.KEY_ACCOUNT_NAME);
                String resultType = value.getString(AccountManager.KEY_ACCOUNT_TYPE);
                String token = value.getString(AccountManager.KEY_AUTHTOKEN);
                if (operationCode == OP_FEATURES || operationCode == OP_CONFIRM ||
                        operationCode == OP_UPDATE_SUGGESTED) {
                    Object confirmed = value.get(AccountManager.KEY_BOOLEAN_RESULT);
                    if (!(confirmed instanceof Boolean)) {
                        fail(AccountManager.ERROR_CODE_INVALID_RESPONSE, "Invalid authenticator response");
                        return;
                    }
                    Bundle safe = new Bundle();
                    safe.putBoolean(AccountManager.KEY_BOOLEAN_RESULT, (Boolean) confirmed);
                    complete(safe, 0, null, Outcome.VALIDATED);
                    return;
                }
                if (!validText(resultName) || !GOOGLE.equals(resultType) ||
                        !containsAccount(engine.accounts(), resultName) ||
                        (!add && !name.equals(resultName)) ||
                        (operationCode == OP_TOKEN && (token == null || token.isEmpty()))) {
                    fail(AccountManager.ERROR_CODE_INVALID_RESPONSE, "Invalid authenticator response");
                    return;
                }
                Bundle safe = new Bundle();
                safe.putString(AccountManager.KEY_ACCOUNT_NAME, resultName);
                safe.putString(AccountManager.KEY_ACCOUNT_TYPE, GOOGLE);
                if (operationCode == OP_TOKEN || (operationCode == OP_UPDATE && token != null))
                    safe.putString(AccountManager.KEY_AUTHTOKEN, token);
                complete(safe, 0, null, Outcome.VALIDATED);
            }

            void fail(int code, String message) {
                fail(code, message, code == AccountManager.ERROR_CODE_CANCELED ? Outcome.CANCELED : Outcome.ERROR);
            }

            void fail(int code, String message, Outcome outcome) { complete(null, code, message, outcome); }

            void launchAccountUi(IAccountAuthenticatorResponse callback) throws RemoteException {
                Intent intent;
                synchronized (this) {
                    if (finished || screenIntent == null || uiResponse != null || uiStarted || uiGeneration != 0)
                        throw new RemoteException("Account UI request already started or unavailable");
                    uiResponse = callback;
                    uiStarted = true;
                    intent = screenIntent;
                }
                long generation;
                try { generation = foreground.launch(channelId, intent); }
                catch (RuntimeException e) { generation = 0; }
                if (generation == 0) {
                    synchronized (this) {
                        if (finished) return;
                        uiStarted = false;
                        uiResponse = null;
                    }
                    throw new RemoteException("Authenticator screen could not be started");
                }
                synchronized (this) {
                    if (finished) {
                        foreground.dismiss(channelId, generation);
                        return;
                    }
                    uiGeneration = generation;
                }
            }

            void complete(Bundle value, int code, String message, Outcome outcome) {
                AutoCloseable toClose;
                long dismissGeneration;
                synchronized (this) {
                    if (finished) return;
                    finished = true;
                    if (timeout != null) timeout.cancel(false);
                    toClose = operation;
                    operation = null;
                    dismissGeneration = uiGeneration;
                    uiGeneration = 0;
                }
                synchronized (pending) {
                    pending.remove(id, this);
                    if (uiToken != null) accountUiRequests.remove(uiToken, this);
                }
                System.err.println("Shared microG account outcome: operation=" + operationCode + " outcome=" + outcome);
                closeOperation(toClose);
                if (dismissGeneration != 0) foreground.dismiss(channelId, dismissGeneration);
                try {
                    IAccountAuthenticatorResponse target = uiResponse == null ? response : uiResponse;
                    if (value != null) target.onResult(value);
                    else target.onError(code, message);
                    System.err.println("Shared microG account callback submitted");
                } catch (RemoteException e) {
                    System.err.println("Shared microG account response delivery failed");
                }
            }
        }

        @Override public void close() {
            ArrayList<Request> requests;
            synchronized (pending) {
                if (closed) return;
                closed = true;
                requests = new ArrayList<>(pending.values());
            }
            for (Request request : requests)
                request.fail(AccountManager.ERROR_CODE_CANCELED, "Account channel closed", Outcome.CHANNEL_CLOSED);
        }
    }

    private static void closeOperation(AutoCloseable operation) {
        if (operation == null) return;
        try { operation.close(); }
        catch (Exception e) { System.err.println("Shared microG account operation cleanup failed"); }
    }

    private static boolean containsAccount(Account[] accounts, String name) {
        if (accounts == null || accounts.length > MAX_ACCOUNTS) return false;
        for (Account account : accounts)
            if (account != null && GOOGLE.equals(account.type) && name.equals(account.name)) return true;
        return false;
    }

    private static boolean validText(String value) {
        return value != null && !value.isEmpty() && value.length() <= MAX_TEXT;
    }

    private static boolean validFeatures(String[] features) {
        if (features == null) return true;
        if (features.length > 128) return false;
        for (String feature : features) if (!validText(feature)) return false;
        return true;
    }

    private static Bundle copyOptions(Bundle source) throws RemoteException {
        Bundle result = new Bundle();
        if (source == null) return result;
        if (source.size() > 128) throw new RemoteException("Too many account options");
        for (String key : source.keySet()) {
            if (!validText(key)) throw new RemoteException("Invalid account option");
            if (AccountManager.KEY_ANDROID_PACKAGE_NAME.equals(key) || AccountManager.KEY_CALLER_UID.equals(key) ||
                    AccountManager.KEY_CALLER_PID.equals(key)) continue;
            if (AccountManager.KEY_PASSWORD.equals(key) || AccountManager.KEY_AUTHTOKEN.equals(key))
                throw new RemoteException("Credential options are not accepted");
            Object value = source.get(key);
            if (value == null || value instanceof String) result.putString(key, (String) value);
            else if (value instanceof Boolean) result.putBoolean(key, (Boolean) value);
            else if (value instanceof Integer) result.putInt(key, (Integer) value);
            else if (value instanceof Long) result.putLong(key, (Long) value);
            else throw new RemoteException("Unsupported account option");
        }
        return result;
    }
}
