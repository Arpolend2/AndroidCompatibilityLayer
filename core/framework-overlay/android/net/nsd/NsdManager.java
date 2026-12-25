package android.net.nsd;

import android.content.Context;
import android.net.Network;
import android.net.NetworkRequest;
import java.util.IdentityHashMap;
import java.util.Map;
import java.util.concurrent.Executor;
import megler.Mdns;

public final class NsdManager {
    public static final String ACTION_NSD_STATE_CHANGED = "android.net.nsd.STATE_CHANGED";
    public static final String EXTRA_NSD_STATE = "nsd_state";
    public static final int NSD_STATE_DISABLED = 1, NSD_STATE_ENABLED = 2, PROTOCOL_DNS_SD = 1;
    public static final int FAILURE_INTERNAL_ERROR = 0, FAILURE_ALREADY_ACTIVE = 3, FAILURE_MAX_LIMIT = 4,
            FAILURE_OPERATION_NOT_RUNNING = 5, FAILURE_BAD_PARAMETERS = 6;
    public static final int DISCOVER_SERVICES = 1, DISCOVER_SERVICES_STARTED = 2, DISCOVER_SERVICES_FAILED = 3,
            SERVICE_FOUND = 4, SERVICE_LOST = 5, STOP_DISCOVERY = 6, STOP_DISCOVERY_FAILED = 7,
            STOP_DISCOVERY_SUCCEEDED = 8, REGISTER_SERVICE = 9, REGISTER_SERVICE_FAILED = 10,
            REGISTER_SERVICE_SUCCEEDED = 11, UNREGISTER_SERVICE = 12, UNREGISTER_SERVICE_FAILED = 13,
            UNREGISTER_SERVICE_SUCCEEDED = 14, RESOLVE_SERVICE = 15, RESOLVE_SERVICE_FAILED = 16,
            RESOLVE_SERVICE_SUCCEEDED = 17, DAEMON_CLEANUP = 18, DAEMON_STARTUP = 19, MDNS_SERVICE_EVENT = 20,
            REGISTER_CLIENT = 21, UNREGISTER_CLIENT = 22, MDNS_DISCOVERY_MANAGER_EVENT = 23,
            STOP_RESOLUTION = 24, STOP_RESOLUTION_FAILED = 25, STOP_RESOLUTION_SUCCEEDED = 26,
            REGISTER_SERVICE_CALLBACK = 27, REGISTER_SERVICE_CALLBACK_FAILED = 28, SERVICE_UPDATED = 29,
            SERVICE_UPDATED_LOST = 30, UNREGISTER_SERVICE_CALLBACK = 31, UNREGISTER_SERVICE_CALLBACK_SUCCEEDED = 32,
            REGISTER_OFFLOAD_ENGINE = 33, UNREGISTER_OFFLOAD_ENGINE = 34;
    public static final String SUBTYPE_LABEL_REGEX = "_[\\x20-\\x2b\\x2d\\x2f-\\x7e]{1,62}";
    public static final String TYPE_LABEL_REGEX = "_[a-zA-Z0-9-_]{1,61}[a-zA-Z0-9]";
    public static final String TYPE_REGEX = "^(?:(_[\\x20-\\x2b\\x2d\\x2f-\\x7e]{1,62})\\.)?(_[a-zA-Z0-9-_]{1,61}[a-zA-Z0-9]\\._(?:tcp|udp))\\.?((?:,_[\\x20-\\x2b\\x2d\\x2f-\\x7e]{1,62})*)$";
    public static final long TTL_SECONDS_MIN = 30, TTL_SECONDS_MAX = 36000;
    private final Map<ServiceInfoCallback, InfoCallback> callbacks = new IdentityHashMap<>();

    public NsdManager(Context context, INsdManager service) {}
    NsdManager() { this(null, null); }

    private static void checkProtocol(int protocol) {
        if (protocol != PROTOCOL_DNS_SD) throw new IllegalArgumentException("Unsupported NSD protocol");
    }

    public static String nameOf(int what) { return Integer.toString(what); }
    public static void checkServiceInfoForRegistration(NsdServiceInfo info) {
        if (info == null || !Mdns.validInstance(info.getServiceName()) || info.getServiceType() == null
                || info.getPort() <= 0 || info.getPort() > 65535)
            throw new IllegalArgumentException("Invalid DNS-SD service to register");
    }

    public void discoverServices(String serviceType, int protocol, DiscoveryListener listener) {
        discoverServices(serviceType, protocol, (Network) null, null, listener);
    }
    public void discoverServices(String serviceType, int protocol, Network network, Executor executor, DiscoveryListener listener) {
        discover(serviceType, protocol, network, null, executor, listener);
    }
    public void discoverServices(String serviceType, int protocol, NetworkRequest request, Executor executor, DiscoveryListener listener) {
        discover(serviceType, protocol, null, request, executor, listener);
    }
    public void discoverServices(DiscoveryRequest request, Executor executor, DiscoveryListener listener) {
        if (request == null || listener == null) throw new IllegalArgumentException("Null NSD request or listener");
        discover(request.getServiceType(), request.getSubtype(), request.getProtocolType(), request.getNetwork(), null, executor, listener);
    }
    private void discover(String type, int protocol, Network network, NetworkRequest request, Executor executor, DiscoveryListener listener) {
        discover(type, null, protocol, network, request, executor, listener);
    }
    private void discover(String type, String subtype, int protocol, Network network, NetworkRequest request, Executor executor, DiscoveryListener listener) {
        checkProtocol(protocol);
        if (type == null || type.isEmpty() || listener == null) throw new IllegalArgumentException("Missing NSD type or listener");
        Mdns.DiscoveryType normalized = Mdns.discoveryType(type, subtype);
        if (normalized == null) Mdns.callback(executor, () -> listener.onStartDiscoveryFailed(type, FAILURE_BAD_PARAMETERS));
        else Mdns.discover(normalized, type, network, request, executor, listener);
    }
    public void stopServiceDiscovery(DiscoveryListener listener) { Mdns.stopDiscovery(listener); }

    public void resolveService(NsdServiceInfo info, ResolveListener listener) { resolveService(info, null, listener); }
    public void resolveService(NsdServiceInfo info, Executor executor, ResolveListener listener) {
        if (info == null || listener == null) throw new IllegalArgumentException("Null NSD service or listener");
        String type = Mdns.serviceType(info.getServiceType());
        if (type == null || !Mdns.validInstance(info.getServiceName())) {
            NsdServiceInfo copy = new NsdServiceInfo(info);
            Mdns.callback(executor, () -> listener.onResolveFailed(copy, FAILURE_BAD_PARAMETERS));
        } else Mdns.resolve(type, info, executor, listener);
    }
    public void stopServiceResolution(ResolveListener listener) { Mdns.stopResolution(listener); }

    public void registerService(NsdServiceInfo info, int protocol, RegistrationListener listener) {
        registerService(info, protocol, null, listener);
    }
    public void registerService(NsdServiceInfo info, int protocol, Executor executor, RegistrationListener listener) {
        checkProtocol(protocol);
        checkServiceInfoForRegistration(info);
        if (listener == null) throw new IllegalArgumentException("Null NSD listener");
        String type = Mdns.serviceType(info.getServiceType());
        if (type == null || !info.getSubtypes().isEmpty()) {
            NsdServiceInfo copy = new NsdServiceInfo(info);
            Mdns.callback(executor, () -> listener.onRegistrationFailed(copy, FAILURE_BAD_PARAMETERS));
        } else Mdns.register(type, info, executor, listener);
    }
    public void registerService(AdvertisingRequest request, Executor executor, RegistrationListener listener) {
        if (request == null || listener == null) throw new IllegalArgumentException("Null NSD request or listener");
        Mdns.callback(executor, () -> listener.onRegistrationFailed(null, FAILURE_BAD_PARAMETERS));
    }
    public void unregisterService(RegistrationListener listener) { Mdns.unregister(listener); }

    private final class InfoCallback implements ResolveListener {
        final Executor executor;
        final ServiceInfoCallback target;
        InfoCallback(Executor executor, ServiceInfoCallback target) { this.executor = executor; this.target = target; }
        @Override public void onServiceResolved(NsdServiceInfo info) {
            synchronized (callbacks) { if (callbacks.get(target) != this) return; }
            target.onServiceUpdated(info);
        }
        @Override public void onResolveFailed(NsdServiceInfo info, int code) {
            synchronized (callbacks) { if (callbacks.get(target) != this) return; callbacks.remove(target); }
            target.onServiceInfoCallbackRegistrationFailed(code);
        }
    }

    public void registerServiceInfoCallback(NsdServiceInfo info, Executor executor, ServiceInfoCallback callback) {
        if (info == null || callback == null) throw new IllegalArgumentException("Null NSD service or callback");
        synchronized (callbacks) {
            if (callbacks.containsKey(callback)) throw new IllegalArgumentException("NSD callback already registered");
            InfoCallback adapter = new InfoCallback(executor, callback);
            callbacks.put(callback, adapter);
            resolveService(info, executor, adapter);
        }
    }
    public void unregisterServiceInfoCallback(ServiceInfoCallback callback) {
        InfoCallback adapter;
        synchronized (callbacks) { adapter = callbacks.remove(callback); }
        if (adapter == null) throw new IllegalArgumentException("NSD callback not registered");
        Mdns.cancelInfoResolution(adapter);
        Mdns.callback(adapter.executor, callback::onServiceInfoCallbackUnregistered);
    }
    public void registerOffloadEngine(String iface, long capabilities, long priority, Executor executor, OffloadEngine engine) {
        throw new UnsupportedOperationException("NSD offload is unavailable");
    }
    public void unregisterOffloadEngine(OffloadEngine engine) {
        throw new UnsupportedOperationException("NSD offload is unavailable");
    }

    public interface DiscoveryListener {
        void onDiscoveryStarted(String type);
        void onDiscoveryStopped(String type);
        void onServiceFound(NsdServiceInfo info);
        void onServiceLost(NsdServiceInfo info);
        void onStartDiscoveryFailed(String type, int code);
        void onStopDiscoveryFailed(String type, int code);
    }
    public interface RegistrationListener {
        void onRegistrationFailed(NsdServiceInfo info, int code);
        void onServiceRegistered(NsdServiceInfo info);
        void onServiceUnregistered(NsdServiceInfo info);
        void onUnregistrationFailed(NsdServiceInfo info, int code);
    }
    public interface ResolveListener {
        default void onResolutionStopped(NsdServiceInfo info) {}
        void onResolveFailed(NsdServiceInfo info, int code);
        void onServiceResolved(NsdServiceInfo info);
        default void onStopResolutionFailed(NsdServiceInfo info, int code) {}
    }
    public interface ServiceInfoCallback {
        void onServiceInfoCallbackRegistrationFailed(int code);
        void onServiceInfoCallbackUnregistered();
        void onServiceLost();
        void onServiceUpdated(NsdServiceInfo info);
    }
}
