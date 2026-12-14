package megler;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.content.pm.ServiceInfo;
import android.location.Address;
import android.location.GeocoderParams;
import android.location.IGeocodeListener;
import android.location.IGeocodeProvider;
import android.os.IBinder;
import android.os.Parcel;
import android.os.RemoteException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.Future;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.TimeUnit;

/** Restricted geocoder access on a manager-authorized microG channel. */
final class SharedMicrogGeocoder {
    private static final String ACTION = "com.android.location.service.GeocodeProvider";
    private static final String PACKAGE = "com.google.android.gms";
    private static final int MAX_RESULTS = 1024;
    private SharedMicrogGeocoder() {}

    static IGeocodeProvider client(IBinder root) {
        return new IGeocodeProvider.Stub() {
            @Override public void getFromLocation(double lat, double lon, int max,
                    GeocoderParams params, IGeocodeListener listener) {
                request(root, null, lat, lon, 0, 0, max, params, listener);
            }
            @Override public void getFromLocationName(String name, double south, double west, double north,
                    double east, int max, GeocoderParams params, IGeocodeListener listener) {
                request(root, name, south, west, north, east, max, params, listener);
            }
        };
    }

    static boolean present(IBinder root) {
        Parcel data = Parcel.obtain(), reply = Parcel.obtain();
        try {
            if (!root.transact(SharedMicrogServiceRouter.GEOCODER_PRESENT, data, reply, 0))
                throw new RemoteException("Geocoder presence request rejected");
            reply.readException();
            int present = reply.readInt();
            if ((present != 0 && present != 1) || reply.dataAvail() != 0)
                throw new RemoteException("Invalid geocoder presence response");
            return present == 1;
        } catch (RemoteException e) {
            throw new IllegalStateException("Shared geocoder unavailable", e);
        } finally { data.recycle(); reply.recycle(); }
    }

    private static void request(IBinder root, String name, double a, double b, double c, double d,
                                int max, GeocoderParams params, IGeocodeListener listener) {
        Parcel data = Parcel.obtain(), reply = Parcel.obtain();
        try {
            Locale locale = params.getLocale();
            data.writeInt(name == null ? 0 : 1);
            data.writeString(name);
            data.writeDouble(a); data.writeDouble(b); data.writeDouble(c); data.writeDouble(d);
            data.writeInt(max);
            data.writeString(params.getClientAttributionTag());
            data.writeString(locale.getLanguage()); data.writeString(locale.getCountry());
            data.writeString(locale.getVariant());
            if (!root.transact(SharedMicrogServiceRouter.GEOCODER_REQUEST, data, reply, 0))
                throw new RemoteException("Geocoder request rejected");
            reply.readException();
            String error = reply.readString();
            int count = reply.readInt();
            if (count < 0 || count > MAX_RESULTS) throw new RemoteException("Invalid geocoder result count");
            ArrayList<Address> results = new ArrayList<>(count);
            for (int i = 0; i < count; i++) {
                Address address = reply.readParcelable(Address.class.getClassLoader());
                if (address == null) throw new RemoteException("Invalid geocoder result");
                results.add(address);
            }
            if (reply.dataAvail() != 0) throw new RemoteException("Unexpected geocoder response");
            listener.onResults(error, results);
        } catch (RemoteException e) {
            throw new IllegalStateException("Shared geocoder request failed", e);
        } finally { data.recycle(); reply.recycle(); }
    }

    static final class Server implements AutoCloseable {
        private final Context context;
        private final SharedMicrogServiceRouter.Resolver resolver;
        private final String packageName;
        private final int uid;
        private final ThreadPoolExecutor requests = new ThreadPoolExecutor(4, 4, 0, TimeUnit.SECONDS,
            new ArrayBlockingQueue<Runnable>(16), r -> {
                Thread thread = new Thread(r, "shared-microg-geocoder");
                thread.setDaemon(true);
                return thread;
            });
        private Connection connection;
        private boolean closed;

        private static final class Connection implements ServiceConnection {
            final CountDownLatch ready = new CountDownLatch(1);
            volatile IBinder binder;
            boolean registered;
            @Override public void onServiceConnected(ComponentName name, IBinder service) {
                binder = service;
                ready.countDown();
            }
            @Override public void onNullBinding(ComponentName name) { ready.countDown(); }
            @Override public void onServiceDisconnected(ComponentName name) { binder = null; ready.countDown(); }
        }

        Server(Context context, SharedMicrogServiceRouter.Resolver resolver, String packageName, int uid) {
            if (context == null || resolver == null || packageName == null || uid < 11000 || uid > 19999)
                throw new IllegalArgumentException("Invalid shared geocoder identity");
            this.context = context;
            this.resolver = resolver;
            this.packageName = packageName;
            this.uid = uid;
        }

        boolean present() {
            ServiceInfo service = resolver.resolve(new Intent(ACTION));
            return service != null && PACKAGE.equals(service.packageName) &&
                service.name != null && !service.name.isEmpty() && service.enabled;
        }

        private IGeocodeProvider provider() throws Exception {
            Connection current;
            synchronized (this) {
                if (closed) throw new IllegalStateException("Shared geocoder closed");
                current = connection;
                if (current == null) {
                    ServiceInfo service = resolver.resolve(new Intent(ACTION));
                    if (service == null || !PACKAGE.equals(service.packageName) ||
                            service.name == null || service.name.isEmpty() || !service.enabled) return null;
                    current = new Connection();
                    Intent intent = new Intent(ACTION).setComponent(new ComponentName(PACKAGE, service.name));
                    current.registered = context.bindService(intent, current, Context.BIND_AUTO_CREATE);
                    if (!current.registered) throw new IllegalStateException("Geocoder bind rejected");
                    connection = current;
                }
            }
            if (!current.ready.await(10, TimeUnit.SECONDS)) {
                release(current);
                throw new IllegalStateException("Geocoder bind timed out");
            }
            IGeocodeProvider provider = IGeocodeProvider.Stub.asInterface(current.binder);
            if (provider == null) {
                release(current);
                throw new IllegalStateException("Geocoder provider unavailable");
            }
            return provider;
        }

        private void release(Connection expected) {
            synchronized (this) {
                if (connection != expected) return;
                connection = null;
            }
            if (expected.registered) context.unbindService(expected);
        }

        void handle(Parcel data, Parcel reply) throws RemoteException {
            int kind = data.readInt();
            String name = data.readString();
            double a = data.readDouble(), b = data.readDouble(), c = data.readDouble(), d = data.readDouble();
            int max = data.readInt();
            String tag = data.readString(), language = data.readString(), country = data.readString(), variant = data.readString();
            if (data.dataAvail() != 0 || (kind != 0 && kind != 1) ||
                    (kind == 0 && name != null) || (kind == 1 && (name == null || name.length() > 8192)) ||
                    !range(a, -90, 90) || !range(b, -180, 180) ||
                    (kind == 1 && (!range(c, -90, 90) || !range(d, -180, 180))) ||
                    (tag != null && tag.length() > 4096) || !validLocale(language) ||
                    !validLocale(country) || !validLocale(variant))
                throw new RemoteException("Invalid geocoder request");
            GeocoderParams params = new GeocoderParams(uid, packageName, tag, new Locale(language, country, variant));
            final Future<Result> future;
            try {
                future = requests.submit(() -> lookup(kind, name, a, b, c, d, max, params));
            } catch (java.util.concurrent.RejectedExecutionException e) {
                throw new RemoteException("Shared geocoder busy or closed");
            }
            final Result result;
            try { result = future.get(55, TimeUnit.SECONDS); }
            catch (Exception e) {
                future.cancel(true);
                if (e instanceof InterruptedException) Thread.currentThread().interrupt();
                throw new RemoteException("Shared geocoder request failed: " + e.getClass().getSimpleName());
            }
            reply.writeNoException();
            reply.writeString(result.error);
            reply.writeInt(result.addresses.size());
            for (Address address : result.addresses) reply.writeParcelable(address, 0);
        }

        private Result lookup(int kind, String name, double a, double b, double c, double d,
                              int max, GeocoderParams params) throws Exception {
            IGeocodeProvider provider = provider();
            if (provider == null) return new Result(null, Collections.<Address>emptyList());
            CountDownLatch done = new CountDownLatch(1);
            java.util.concurrent.atomic.AtomicReference<Result> result = new java.util.concurrent.atomic.AtomicReference<>();
            IGeocodeListener listener = new IGeocodeListener.Stub() {
                @Override public void onResults(String error, List<Address> addresses) {
                    if (result.compareAndSet(null, new Result(error, addresses))) {
                        done.countDown();
                    }
                }
            };
            if (kind == 0) provider.getFromLocation(a, b, max, params, listener);
            else provider.getFromLocationName(name, a, b, c, d, max, params, listener);
            if (!done.await(45, TimeUnit.SECONDS)) throw new IllegalStateException("Geocoder response timed out");
            Result answer = result.get();
            if (answer.addresses.size() > MAX_RESULTS) throw new IllegalStateException("Geocoder result limit exceeded");
            return answer;
        }

        @Override public void close() {
            Connection current;
            synchronized (this) {
                if (closed) return;
                closed = true;
                current = connection;
                connection = null;
            }
            requests.shutdownNow();
            if (current != null) {
                current.ready.countDown();
                if (current.registered) context.unbindService(current);
            }
        }
    }

    private static boolean range(double value, double min, double max) {
        return value >= min && value <= max;
    }
    private static boolean validLocale(String value) { return value != null && value.length() <= 128; }
    private static final class Result {
        final String error;
        final List<Address> addresses;
        Result(String error, List<Address> addresses) {
            this.error = error;
            this.addresses = addresses == null ? Collections.<Address>emptyList() : new ArrayList<>(addresses);
        }
    }
}
