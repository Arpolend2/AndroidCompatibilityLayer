package megler;

import android.net.Network;
import android.net.nsd.DiscoveryRequest;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;
import android.os.Parcel;
import java.net.DatagramPacket;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.MulticastSocket;
import java.net.NetworkInterface;
import java.util.Arrays;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;

import static megler.MdnsPacket.*;

public final class MdnsIntegrationTest {
    private static final String TYPE = "_acl-parity._tcp", INSTANCE = "Local.fixture";
    private static final int NET_ID = 211, SERVICE_PORT = 11361;

    private static void require(boolean ok, String detail) {
        if (!ok) throw new AssertionError(detail);
    }
    private static void expect(LinkedBlockingQueue<String> events, String wanted) throws Exception {
        String actual = events.poll(5, TimeUnit.SECONDS);
        require(wanted.equals(actual), "expected " + wanted + ", got " + actual);
    }
    private static void rejects(byte[] bytes) {
        try { parse(bytes, bytes.length); }
        catch (IllegalArgumentException expected) { return; }
        throw new AssertionError("malformed DNS packet accepted");
    }

    private static void packetAndValues() throws Exception {
        byte[] compressed = {
            0,0,(byte)0x84,0,0,0,0,1,0,0,0,0,
            2,'_','s',4,'_','t','c','p',5,'l','o','c','a','l',0,
            0,12,0,1,0,0,0,7,0,4,1,'X',(byte)0xc0,12
        };
        Record record = parse(compressed, compressed.length).records.get(0);
        require(record.ttl == 7 && sameName(record.target, name("x", "_s._tcp.local")), "compressed PTR target");
        rejects(Arrays.copyOf(compressed, compressed.length - 1));
        byte[] bad = compressed.clone();
        bad[bad.length - 1] = (byte) (bad.length - 2);
        rejects(bad);
        bad = compressed.clone();
        bad[bad.length - 5] = 3;
        rejects(bad);

        NsdServiceInfo service = new NsdServiceInfo(INSTANCE, TYPE);
        service.setPort(SERVICE_PORT);
        service.setNetwork(new Network(NET_ID));
        service.setHost(InetAddress.getByName("127.0.0.1"));
        byte[] bytes = {1, 0, 3};
        service.setAttribute("version", bytes);
        service.setAttribute("flag", (byte[]) null);
        service.setAttribute("empty", "");
        NsdServiceInfo copy = new NsdServiceInfo(service);
        bytes[0] = 9;
        service.getAttributes().get("version")[1] = 9;
        require(Arrays.equals(copy.getAttributes().get("version"), new byte[] {1, 0, 3}), "TXT ownership");
        try {
            service.setAttribute("VERSION", new byte[255]);
            throw new AssertionError("oversized attribute accepted");
        } catch (IllegalArgumentException expected) {
            require(Arrays.equals(service.getTxtRecord(), copy.getTxtRecord()), "invalid attribute changed the previous value");
        }
        Parcel p = Parcel.obtain();
        service.writeToParcel(p, 0);
        p.setDataPosition(0);
        NsdServiceInfo restored = NsdServiceInfo.CREATOR.createFromParcel(p);
        require(restored.getNetwork().getNetId() == NET_ID && INSTANCE.equals(restored.getServiceName())
                && SERVICE_PORT == restored.getPort() && restored.getHost().equals(service.getHost())
                && Arrays.equals(restored.getTxtRecord(), service.getTxtRecord()) && p.dataAvail() == 0, "parcel layout round trip");
        p.recycle();
    }

    private static final class Browse implements NsdManager.DiscoveryListener {
        final LinkedBlockingQueue<String> events = new LinkedBlockingQueue<>();
        final LinkedBlockingQueue<NsdServiceInfo> services = new LinkedBlockingQueue<>();
        public void onDiscoveryStarted(String type) { events.add("started"); }
        public void onDiscoveryStopped(String type) { events.add("stopped"); }
        public void onStartDiscoveryFailed(String type, int code) { events.add("start failed:" + code); }
        public void onStopDiscoveryFailed(String type, int code) { events.add("link lost:" + code); }
        public void onServiceFound(NsdServiceInfo info) { services.add(info); events.add("found:" + info.getServiceName()); }
        public void onServiceLost(NsdServiceInfo info) { events.add("lost:" + info.getServiceName()); }
    }

    private static void wireAndLifecycle() throws Exception {
        NsdManager manager = new NsdManager(null, null);
        Browse browse = new Browse();
        manager.discoverServices(TYPE, 1, browse);
        expect(browse.events, "start failed:0");
        InetAddress loopback = InetAddress.getByName("127.0.0.1");
        NetworkInterface iface = NetworkInterface.getByInetAddress(loopback);
        require(iface != null && iface.isLoopback(), "run with an isolated loopback interface");
        NetworkNative.link = new String[] {iface.getName(), "1500", null, null, "127.0.0.1/8"};
        NetworkNative.publish(2 | 4, NET_ID);
        manager.discoverServices(TYPE, 1, new Network(NET_ID - 1), null, browse);
        expect(browse.events, "start failed:0");
        manager.discoverServices(new DiscoveryRequest.Builder(TYPE).setNetwork(new Network(NET_ID)).build(), null, browse);
        expect(browse.events, "started");
        try {
            manager.discoverServices(TYPE, 1, browse);
            throw new AssertionError("accepted duplicate active listener");
        } catch (IllegalArgumentException expected) {}

        NsdServiceInfo service = new NsdServiceInfo(INSTANCE, TYPE);
        service.setPort(SERVICE_PORT);
        service.setAttribute("state", new byte[] {42});
        LinkedBlockingQueue<String> registration = new LinkedBlockingQueue<>();
        NsdManager.RegistrationListener listener = new NsdManager.RegistrationListener() {
            public void onServiceRegistered(NsdServiceInfo info) { registration.add("registered"); }
            public void onServiceUnregistered(NsdServiceInfo info) { registration.add("unregistered"); }
            public void onRegistrationFailed(NsdServiceInfo info, int code) { registration.add("failed:" + code); }
            public void onUnregistrationFailed(NsdServiceInfo info, int code) { registration.add("unregister failed:" + code); }
        };
        manager.registerService(service, 1, listener);
        service.setPort(1);
        expect(registration, "registered");
        expect(browse.events, "found:" + INSTANCE);
        NsdServiceInfo found = browse.services.remove();
        require(found.getNetwork().getNetId() == NET_ID && (TYPE + ".").equals(found.getServiceType()), "discovered service identity");

        try (MulticastSocket peer = new MulticastSocket(new InetSocketAddress(loopback, 0))) {
            peer.setNetworkInterface(iface);
            peer.setSoTimeout(3500);
            InetAddress group = InetAddress.getByName("224.0.0.251");
            Writer request = new Writer(false, false);
            request.question(name(INSTANCE, TYPE + ".local"), SRV);
            byte[] query = request.bytes(173);
            peer.send(new DatagramPacket(query, query.length, group, 5353));
            DatagramPacket reply = new DatagramPacket(new byte[1500], 1500);
            peer.receive(reply);
            MdnsPacket packet = parse(reply.getData(), reply.getLength());
            require(reply.getPort() == 5353 && packet.response && packet.id == 173
                    && packet.records.stream().anyMatch(r -> r.type == SRV && r.port == SERVICE_PORT && r.ttl <= 10),
                    "legacy unicast response");
        }
        LinkedBlockingQueue<NsdServiceInfo> resolution = new LinkedBlockingQueue<>();
        NsdManager.ResolveListener resolve = new NsdManager.ResolveListener() {
            public void onServiceResolved(NsdServiceInfo info) { resolution.add(info); }
            public void onResolveFailed(NsdServiceInfo info, int code) { registration.add("resolve failed:" + code); }
            public void onResolutionStopped(NsdServiceInfo info) { registration.add("resolution stopped"); }
        };
        manager.resolveService(found, resolve);
        NsdServiceInfo resolved = resolution.poll(5, TimeUnit.SECONDS);
        require(resolved != null && resolved.getHost().equals(loopback) && resolved.getPort() == SERVICE_PORT
                && Arrays.equals(resolved.getAttributes().get("state"), new byte[] {42}), "resolved SRV, A and TXT");
        manager.resolveService(new NsdServiceInfo("absent", TYPE), resolve);
        manager.stopServiceResolution(resolve);
        expect(registration, "resolution stopped");

        manager.unregisterService(listener);
        expect(registration, "unregistered");
        expect(browse.events, "lost:" + INSTANCE);
        NetworkNative.publish(1, NET_ID);
        expect(browse.events, "link lost:0");
        NetworkNative.publish(2 | 4, NET_ID + 1);
        manager.discoverServices(TYPE, 1, browse);
        expect(browse.events, "started");
        manager.stopServiceDiscovery(browse);
        expect(browse.events, "stopped");
    }

    public static void main(String[] args) throws Exception {
        packetAndValues();
        wireAndLifecycle();
        System.out.println("NSD: codec, parcels, active-link discovery, resolution, announcement, goodbye and restart");
    }
}
