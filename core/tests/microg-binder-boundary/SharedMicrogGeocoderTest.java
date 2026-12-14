package megler;

import android.content.ComponentName;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import android.content.ServiceConnection;
import android.content.pm.ServiceInfo;
import android.location.Address;
import android.location.GeocoderParams;
import android.location.IGeocodeListener;
import android.location.IGeocodeProvider;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicInteger;

public final class SharedMicrogGeocoderTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        java.lang.reflect.Field manifestRead = Manifest.class.getDeclaredField("sRead");
        manifestRead.setAccessible(true);
        manifestRead.setBoolean(null, true);
        java.lang.reflect.Field self = android.content.pm.ApplicationInfo.class.getDeclaredField("sSelf");
        self.setAccessible(true);
        self.set(null, new android.content.pm.ApplicationInfo());
        AtomicInteger binds = new AtomicInteger(), unbinds = new AtomicInteger();
        IGeocodeProvider provider = new IGeocodeProvider.Stub() {
            private void identity(GeocoderParams params) {
                check(params.getClientUid() == 11001 && "fixture.client".equals(params.getClientPackage()),
                    "worker uses channel identity, not client-supplied identity");
                check(Locale.FRANCE.equals(params.getLocale()) &&
                    "tag".equals(params.getClientAttributionTag()), "locale and attribution preserved");
            }
            @Override public void getFromLocation(double lat, double lon, int max,
                    GeocoderParams params, IGeocodeListener listener) {
                identity(params);
                check(lat == 1.5 && lon == -2.5 && max == 3, "coordinates preserved");
                Address address = new Address(Locale.FRANCE);
                address.setAddressLine(0, "fixture address");
                address.setLatitude(lat);
                listener.onResults(null, Arrays.asList(address));
            }
            @Override public void getFromLocationName(String name, double south, double west, double north,
                    double east, int max, GeocoderParams params, IGeocodeListener listener) {
                identity(params);
                check("fixture".equals(name) && south == -5 && west == -6 && north == 7 && east == 8,
                    "name and bounds preserved");
                listener.onResults("fixture error", Collections.<Address>emptyList());
            }
        };
        Context context = new ContextWrapper(null) {
            @Override public boolean bindService(Intent intent, ServiceConnection connection, int flags) {
                check("com.android.location.service.GeocodeProvider".equals(intent.getAction()) &&
                    "com.google.android.gms".equals(intent.getComponent().getPackageName()) &&
                    "fixture.Geocode".equals(intent.getComponent().getClassName()), "fixed worker service");
                binds.incrementAndGet();
                connection.onServiceConnected(intent.getComponent(), provider.asBinder());
                return true;
            }
            @Override public void unbindService(ServiceConnection connection) { unbinds.incrementAndGet(); }
        };
        ServiceInfo info = new ServiceInfo();
        info.packageName = "com.google.android.gms";
        info.name = "fixture.Geocode";
        info.enabled = true;
        try (ServerSocket listener = new ServerSocket(0, 1, InetAddress.getLoopbackAddress());
             Socket clientSocket = new Socket(InetAddress.getLoopbackAddress(), listener.getLocalPort());
             Socket serverSocket = listener.accept()) {
            SharedMicrogServiceRouter server = new SharedMicrogServiceRouter(context, intent -> info);
            server.attachGeocoder("fixture.client", 11001);
            BinderBridge serverBridge = new BinderBridge(serverSocket.getInputStream(), serverSocket.getOutputStream(),
                server.root(), serverSocket::close, 11001, 50001);
            BinderBridge clientBridge = new BinderBridge(clientSocket.getInputStream(), clientSocket.getOutputStream(),
                null, clientSocket::close);
            SharedMicrogClientRouter client = new SharedMicrogClientRouter(clientBridge.remoteRoot(),
                Runnable::run, (i, p, a, h, u, n) -> {});
            try {
                check(client.geocoderPresent(), "geocoder present");
                IGeocodeProvider remote = client.geocoder();
                GeocoderParams spoofed = new GeocoderParams(19999, "wrong.package", "tag", Locale.FRANCE);
                IGeocodeListener success = new IGeocodeListener.Stub() {
                    @Override public void onResults(String error, List<Address> addresses) {
                        check(error == null && addresses.size() == 1 &&
                            "fixture address".equals(addresses.get(0).getAddressLine(0)) &&
                            addresses.get(0).getLatitude() == 1.5, "address round trip");
                    }
                };
                remote.getFromLocation(1.5, -2.5, 3, spoofed, success);
                boolean[] gotError = { false };
                remote.getFromLocationName("fixture", -5, -6, 7, 8, 1, spoofed,
                    new IGeocodeListener.Stub() {
                        @Override public void onResults(String error, List<Address> addresses) {
                            gotError[0] = "fixture error".equals(error) && addresses.isEmpty();
                        }
                    });
                check(gotError[0], "provider error returned");
                check(binds.get() == 1, "provider binding reused");
                info.enabled = false;
                check(!client.geocoderPresent(), "disabled provider absent");
            } finally {
                client.close();
                server.close();
                clientBridge.close();
                serverBridge.close();
            }
        }
        check(unbinds.get() == 1, "provider unbound on channel close");
        System.out.println("SharedMicrogGeocoderTest PASS");
    }
}
