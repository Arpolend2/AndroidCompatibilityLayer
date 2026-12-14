package megler;

import android.app.Activity;
import android.content.ComponentName;
import android.content.Intent;
import android.os.Bundle;
import android.os.IBinder;
import android.os.Parcel;
import android.os.Parcelable;
import android.os.RemoteException;

/** The legacy Play Services Google Sign-In activity contract, not a general activity tunnel. */
final class SharedMicrogSignIn {
    static final int START = 44, RESULT = 45;
    static final String ACTION = "com.google.android.gms.auth.GOOGLE_SIGN_IN";
    static final String SCREEN = "org.microg.gms.auth.signin.AuthSignInActivity";
    private static final String CONFIG = "com.google.android.gms.auth.api.signin.internal.SignInConfiguration";
    private static final String ACCOUNT = "com.google.android.gms.auth.api.signin.GoogleSignInAccount";
    private static final String LEGACY_ACCOUNT = "com.google.android.gms.auth.api.signin.SignInAccount";
    private static final String STATUS = "com.google.android.gms.common.api.Status";
    private static final int MAX_PAYLOAD = 64 * 1024;
    private static final int SAFE_OBJECT_HEADER = 0xffff4f45;
    private static final int CONFIG_OBJECT = 0, OPTIONS_OBJECT = 1, SCOPE_OBJECT = 2;

    interface Completion { void finish(int code, Intent result); }
    interface Ui {
        long show();
        void launch(Intent intent, ComponentName caller, long generation, Completion completion);
        void dismiss(long generation);
    }

    private SharedMicrogSignIn() {}

    static boolean targets(Intent intent) {
        if (intent == null || !ACTION.equals(intent.getAction())) return false;
        ComponentName component = intent.getComponent();
        return (intent.getPackage() == null || GooglePackages.GMS.equals(intent.getPackage())) &&
            (component == null ? GooglePackages.GMS.equals(intent.getPackage()) :
                GooglePackages.GMS.equals(component.getPackageName()) && SCREEN.equals(component.getClassName()));
    }

    static byte[] request(Intent intent) {
        if (!targets(intent)) throw new IllegalArgumentException("Not a shared Google Sign-In request");
        Bundle extras = intent.getExtras();
        if (!SharedMicrogClientRouter.canTransfer(intent) || intent.getData() != null ||
                intent.getType() != null || extras == null || extras.size() != 1)
            throw new IllegalArgumentException("Unsupported Google Sign-In activity request");
        return encode(extras.get("config"), CONFIG);
    }

    private static byte[] encode(Object value, String type) {
        if (!(value instanceof Parcelable) || !type.equals(value.getClass().getName()))
            throw new IllegalArgumentException("Unexpected Google Sign-In payload type");
        Parcel parcel = Parcel.obtain();
        try {
            ((Parcelable) value).writeToParcel(parcel, 0);
            byte[] bytes = parcel.meglerMarshallDataOnly();
            if (bytes.length > MAX_PAYLOAD) throw new IllegalArgumentException("Google Sign-In payload is too large");
            return bytes;
        } finally { parcel.recycle(); }
    }

    private static Parcelable decode(byte[] bytes, String type, ClassLoader loader) {
        if (bytes == null || bytes.length < 8 || bytes.length > MAX_PAYLOAD)
            throw new IllegalArgumentException("Invalid Google Sign-In payload length");
        Parcel parcel = Parcel.obtain();
        try {
            parcel.meglerUnmarshallDataOnly(bytes);
            if (parcel.readInt() != SAFE_OBJECT_HEADER || parcel.readInt() != parcel.dataAvail())
                throw new IllegalArgumentException("Invalid Google Sign-In SafeParcelable header");
            parcel.setDataPosition(0);
            // Read with the expected creator, never a peer-selected class loader lookup.
            Class<? extends Parcelable> expected = Class.forName(type, false, loader).asSubclass(Parcelable.class);
            Parcelable.Creator<?> creator = (Parcelable.Creator<?>) expected.getField("CREATOR").get(null);
            Object value = creator.createFromParcel(parcel);
            if (!expected.isInstance(value) || parcel.dataAvail() != 0)
                throw new IllegalArgumentException("Invalid Google Sign-In Parcelable");
            return expected.cast(value);
        } catch (ReflectiveOperationException e) {
            throw new IllegalArgumentException("Google Sign-In Parcelable is unavailable", e);
        } finally { parcel.recycle(); }
    }

    static Intent workerIntent(byte[] payload, String callerPackage, ClassLoader loader) {
        validateConfiguration(payload);
        Parcelable config = decode(payload, CONFIG, loader);
        try {
            if (!callerPackage.equals(config.getClass().getMethod("getPackageName").invoke(config)))
                throw new SecurityException("Google Sign-In configuration does not belong to the channel");
        } catch (ReflectiveOperationException e) {
            throw new IllegalArgumentException("Google Sign-In configuration cannot be read", e);
        }
        return new Intent(ACTION).setClassName(GooglePackages.GMS, SCREEN).putExtra("config", config);
    }

    private static void validateConfiguration(byte[] bytes) {
        if (bytes == null || bytes.length < 8 || bytes.length > MAX_PAYLOAD)
            throw new IllegalArgumentException("Invalid Google Sign-In configuration length");
        Parcel parcel = Parcel.obtain();
        try {
            parcel.meglerUnmarshallDataOnly(bytes);
            validateSafeObject(parcel, bytes.length, CONFIG_OBJECT);
        } finally { parcel.recycle(); }
    }

    // Validate field boundaries before the worker's SDK creator reads untrusted SafeParcel bytes.
    private static void validateSafeObject(Parcel parcel, int end, int kind) {
        if (end - parcel.dataPosition() < 8 || parcel.readInt() != SAFE_OBJECT_HEADER ||
                parcel.readInt() != end - parcel.dataPosition())
            throw new IllegalArgumentException("Invalid Google Sign-In object header");
        while (parcel.dataPosition() < end) {
            if (end - parcel.dataPosition() < 4) throw new IllegalArgumentException("Truncated Google Sign-In field");
            int header = parcel.readInt();
            int size = header >>> 16;
            if (size == 0xffff) {
                if (end - parcel.dataPosition() < 4) throw new IllegalArgumentException("Truncated Google Sign-In size");
                size = parcel.readInt();
            }
            if (size < 0 || size > end - parcel.dataPosition())
                throw new IllegalArgumentException("Invalid Google Sign-In field boundary");
            int field = header & 0xffff, limit = parcel.dataPosition() + size;
            if (size != 0 && kind == CONFIG_OBJECT && field == 5) validateSafeObject(parcel, limit, OPTIONS_OBJECT);
            if (size != 0 && kind == OPTIONS_OBJECT && (field == 2 || field == 9)) {
                if (size < 4) throw new IllegalArgumentException("Truncated Google Sign-In list");
                int count = parcel.readInt();
                if (field == 9 && count != 0)
                    throw new IllegalArgumentException("Google Sign-In extensions are unsupported");
                if (count < 0 || count > 128) throw new IllegalArgumentException("Invalid Google Sign-In scope count");
                for (int i = 0; i < count; i++) {
                    if (limit - parcel.dataPosition() < 4) throw new IllegalArgumentException("Truncated Google Sign-In scope");
                    int length = parcel.readInt();
                    // Google SafeParcelWriter writes the byte size of each non-null item.
                    if (length <= 0 || length > limit - parcel.dataPosition())
                        throw new IllegalArgumentException("Invalid Google Sign-In scope size");
                    validateSafeObject(parcel, parcel.dataPosition() + length, SCOPE_OBJECT);
                }
                if (parcel.dataPosition() != limit) throw new IllegalArgumentException("Trailing Google Sign-In list data");
            }
            parcel.setDataPosition(limit);
        }
    }

    static Bundle resultPayload(Intent result) {
        if (result == null) return null;
        Bundle input = result.getExtras(), output = new Bundle();
        if (input != null) {
            copyResult(input, output, "googleSignInAccount", ACCOUNT);
            copyResult(input, output, "signInAccount", LEGACY_ACCOUNT);
            copyResult(input, output, "googleSignInStatus", STATUS);
            if (input.get("errorCode") instanceof Integer) output.putInt("errorCode", input.getInt("errorCode"));
        }
        return output;
    }

    private static void copyResult(Bundle from, Bundle to, String key, String type) {
        Object value = from.get(key);
        if (value != null) to.putByteArray(key, encode(value, type));
    }

    static Intent clientResult(Bundle payload, ClassLoader loader) {
        if (payload == null) return null;
        Intent result = new Intent();
        readResult(payload, result, "googleSignInAccount", ACCOUNT, loader);
        if (payload.containsKey("signInAccount")) {
            try {
                Class.forName(LEGACY_ACCOUNT, false, loader);
                readResult(payload, result, "signInAccount", LEGACY_ACCOUNT, loader);
            } catch (ClassNotFoundException e) {
                if (!result.hasExtra("googleSignInAccount"))
                    throw new IllegalArgumentException("Legacy Google Sign-In account class is unavailable", e);
            }
        }
        readResult(payload, result, "googleSignInStatus", STATUS, loader);
        if (payload.containsKey("errorCode")) result.putExtra("errorCode", payload.getInt("errorCode"));
        return result;
    }

    private static void readResult(Bundle from, Intent to, String key, String type, ClassLoader loader) {
        if (from.containsKey(key)) to.putExtra(key, decode(from.getByteArray(key), type, loader));
    }

    static final class Server implements AutoCloseable {
        private final String packageName;
        private final ClassLoader loader;
        private final Ui ui;
        private long generation;
        private IBinder callback;
        private boolean closed;

        Server(String packageName, ClassLoader loader, Ui ui) {
            this.packageName = packageName;
            this.loader = loader;
            this.ui = ui;
        }

        synchronized boolean start(byte[] payload, IBinder result, long request) {
            if (closed || callback != null) return false;
            Intent intent = workerIntent(payload, packageName, loader);
            long current = ui.show();
            if (current == 0) return false;
            generation = current;
            callback = result;
            try {
                ui.launch(intent, new ComponentName(packageName, packageName), current,
                    (code, data) -> complete(current, request, code, data));
            } catch (RuntimeException failure) {
                callback = null;
                ui.dismiss(current);
                throw failure;
            }
            return true;
        }

        private void complete(long current, long request, int code, Intent intent) {
            final IBinder target;
            synchronized (this) {
                if (closed || current != generation || callback == null) return;
                target = callback;
                callback = null;
            }
            try {
                Bundle payload;
                try { payload = resultPayload(intent); }
                catch (RuntimeException failure) {
                    android.util.Log.w("ACL", "Invalid Google Sign-In activity result");
                    code = Activity.RESULT_CANCELED;
                    payload = null;
                }
                Parcel data = Parcel.obtain();
                try {
                    data.writeLong(request);
                    data.writeInt(code);
                    data.writeBundle(payload);
                    if (!target.transact(RESULT, data, null, IBinder.FLAG_ONEWAY))
                        android.util.Log.w("ACL", "Google Sign-In result callback rejected");
                } finally { data.recycle(); }
            } catch (RemoteException | RuntimeException failure) {
                android.util.Log.w("ACL", "Google Sign-In result could not be delivered");
            } finally { ui.dismiss(current); }
        }

        @Override public synchronized void close() {
            closed = true;
            if (callback != null) {
                callback = null;
                ui.dismiss(generation);
            }
        }
    }
}
