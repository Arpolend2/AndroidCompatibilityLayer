import android.hardware.location.GeofenceHardware;
import android.hardware.location.GeofenceHardwareRequest;
import com.android.location.provider.GeofenceProvider;

public final class GeofenceProviderTest {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        GeofenceProvider provider = new GeofenceProvider() {
            @Override public void onGeofenceHardwareChange(GeofenceHardware hardware) {
                throw new AssertionError("The provider must not receive unsupported hardware");
            }
        };
        check(provider.getBinder() != null && provider.getBinder() == provider.getBinder(), "stable provider binder");

        GeofenceHardwareRequest request = GeofenceHardwareRequest.createCircularGeofence(58.5, 24.7, 42);
        check(request.getLatitude() == 58.5 && request.getLongitude() == 24.7 && request.getRadius() == 42,
                "circle parameters are preserved");
        check(request.getSourceTechnologies() == GeofenceHardware.SOURCE_TECHNOLOGY_GNSS
                && request.getLastTransition() == GeofenceHardware.GEOFENCE_UNCERTAIN, "initial request settings");
        int unknown = 1 << 20;
        request.setSourceTechnologies(unknown | GeofenceHardware.SOURCE_TECHNOLOGY_WIFI);
        check(request.getSourceTechnologies() == GeofenceHardware.SOURCE_TECHNOLOGY_WIFI, "unknown technology bits are ignored");
        try {
            request.setSourceTechnologies(unknown);
            throw new AssertionError("a mask without a known technology should fail");
        } catch (IllegalArgumentException expected) {}
    }
}
