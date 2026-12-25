package megler;

import android.net.ConnectivityManager;
import android.net.IpPrefix;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.NetworkRequest;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;
import android.os.SystemClock;
import android.util.Log;
import megler.MdnsPacket.Record;
import java.io.IOException;
import java.net.DatagramPacket;
import java.net.Inet4Address;
import java.net.Inet6Address;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.MulticastSocket;
import java.net.NetworkInterface;
import java.net.SocketException;
import java.net.UnknownHostException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.IdentityHashMap;
import java.util.Iterator;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.Executor;
import java.util.concurrent.Executors;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.ScheduledThreadPoolExecutor;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

import static megler.MdnsPacket.*;

/** DNS-SD on the host's current link, not on all interfaces in the guest. */
public final class Mdns {
    private static final String TAG = "MeglerNsd";
    private static final int PORT = 5353, MAX_TASKS = 32, MAX_QUEUED_PACKETS = 64;
    private static final List<String> SERVICE_TYPES = name(null, "_services._dns-sd._udp.local");
    private static final ConnectivityManager CONNECTIVITY = new ConnectivityManager();
    private static final ScheduledThreadPoolExecutor WORK = new ScheduledThreadPoolExecutor(1, r -> daemon(r, "MeglerNsd"));
    private static final Executor CALLBACKS = Executors.newSingleThreadExecutor(r -> daemon(r, "NsdManager"));
    private static final Map<Object, Operation> ACTIVE = new IdentityHashMap<>();
    private static Transport transport;

    private Mdns() {}

    private static Thread daemon(Runnable r, String name) {
        Thread t = new Thread(r, name);
        t.setDaemon(true);
        return t;
    }

    private static InetAddress group() throws UnknownHostException {
        return InetAddress.getByAddress(new byte[] {(byte)224, 0, 0, (byte)251});
    }

    public static String serviceType(String type) {
        if (type == null) return null;
        String s = type.toLowerCase(Locale.ROOT);
        if (s.endsWith(".")) s = s.substring(0, s.length() - 1);
        if (s.endsWith(".local")) s = s.substring(0, s.length() - 6);
        if (!s.matches("_[a-z0-9_-]{1,61}[a-z0-9]\\._(tcp|udp)|_[a-z0-9]\\._(tcp|udp)")) return null;
        return s;
    }

    public static final class DiscoveryType {
        private final String serviceType;
        private final String subtype;
        private DiscoveryType(String serviceType, String subtype) {
            this.serviceType = serviceType;
            this.subtype = subtype;
        }
    }

    public static DiscoveryType discoveryType(String type, String subtype) {
        if (type == null) return null;
        String s = type.trim();
        int comma = s.indexOf(',');
        if (comma >= 0) {
            if (subtype != null || s.indexOf(',', comma + 1) >= 0) return null;
            subtype = s.substring(comma + 1);
            s = s.substring(0, comma);
        }
        int sub = s.toLowerCase(Locale.ROOT).indexOf("._sub.");
        if (sub >= 0) {
            if (subtype != null) return null;
            subtype = s.substring(0, sub);
            s = s.substring(sub + 6);
        }
        String base = serviceType(s);
        if (base == null || (subtype != null && !subtype.matches(NsdManager.SUBTYPE_LABEL_REGEX))) return null;
        return new DiscoveryType(base, subtype == null ? null : subtype.toLowerCase(Locale.ROOT));
    }

    public static boolean validInstance(String name) {
        return name != null && !name.isEmpty() && name.indexOf('\0') < 0 && name.getBytes(StandardCharsets.UTF_8).length <= 63;
    }

    public static void callback(Executor executor, Runnable action) {
        try { (executor == null ? CALLBACKS : executor).execute(action); }
        catch (RejectedExecutionException e) { Log.w(TAG, "mDNS callback executor rejected work", e); }
    }

    private static final class Link {
        final Network network;
        final NetworkInterface iface;
        final List<InetAddress> addresses = new ArrayList<>();
        final List<IpPrefix> ipv4Prefixes = new ArrayList<>();
        final Inet4Address source;

        Link() throws IOException {
            network = CONNECTIVITY.getActiveNetwork();
            LinkProperties props = network == null ? null : CONNECTIVITY.getLinkProperties(network);
            String name = props == null ? null : props.getInterfaceName();
            iface = name == null ? null : NetworkInterface.getByName(name);
            if (iface == null || !iface.isUp()) throw new SocketException("No active interface for mDNS");
            Inet4Address first = null;
            for (LinkAddress link : props.getLinkAddresses()) {
                InetAddress a = link.getAddress();
                if (a.isAnyLocalAddress() || a.isMulticastAddress()) continue;
                if (a instanceof Inet4Address && link.getPrefixLength() > 0) {
                    if (first == null) first = (Inet4Address) a;
                    ipv4Prefixes.add(new IpPrefix(a, link.getPrefixLength()));
                }
                addresses.add(a);
            }
            if (first == null) throw new SocketException("No IPv4 address on the active mDNS interface");
            source = first;
        }

        boolean matches(Link other) {
            return network.equals(other.network) && iface.getIndex() == other.iface.getIndex()
                && iface.getName().equals(other.iface.getName()) && source.equals(other.source)
                && addresses.size() == other.addresses.size() && addresses.containsAll(other.addresses)
                && ipv4Prefixes.size() == other.ipv4Prefixes.size() && ipv4Prefixes.containsAll(other.ipv4Prefixes);
        }

        boolean onLink(InetAddress source) {
            for (IpPrefix prefix : ipv4Prefixes) if (prefix.contains(source)) return true;
            return false;
        }
    }

    private static final class Transport {
        final Link link;
        final MulticastSocket query;
        final List<Operation> operations = new ArrayList<>();
        final AtomicInteger pending = new AtomicInteger();
        final List<String> host = name(null, String.format(Locale.ROOT, "Android_%016x.local", new java.security.SecureRandom().nextLong()));
        MulticastSocket multicast;
        boolean groupUnavailable;

        Transport(Link link) throws IOException {
            this.link = link;
            query = open(false);
            read(query, false);
        }

        private MulticastSocket open(boolean receiveGroup) throws IOException {
            MulticastSocket socket = new MulticastSocket(null);
            boolean ready = false;
            try {
                InetSocketAddress endpoint = new InetSocketAddress(group(), PORT);
                socket.setReuseAddress(receiveGroup);
                socket.bind(receiveGroup ? new InetSocketAddress(PORT) : new InetSocketAddress(link.source, 0));
                socket.setNetworkInterface(link.iface);
                socket.setTimeToLive(255);
                if (receiveGroup) socket.joinGroup(endpoint, link.iface);
                ready = true;
                return socket;
            } finally {
                if (!ready) socket.close();
            }
        }

        void join() {
            if (multicast != null || groupUnavailable) return;
            try {
                multicast = open(true);
                read(multicast, true);
            } catch (IOException | SecurityException e) {
                groupUnavailable = true;
                Log.w(TAG, "Cannot listen on the active mDNS multicast interface; trying direct replies", e);
            }
        }

        void read(MulticastSocket socket, boolean onGroup) {
            daemon(() -> {
                byte[] buf = new byte[MAX_PACKET + 1];
                DatagramPacket p = new DatagramPacket(buf, buf.length);
                while (!socket.isClosed()) {
                    MdnsPacket message;
                    p.setLength(buf.length);
                    try { socket.receive(p); }
                    catch (IOException e) {
                        if (!socket.isClosed()) WORK.execute(() -> failTransport(this, e));
                        return;
                    }
                    if (!link.onLink(p.getAddress())) continue;
                    try { message = parse(buf, p.getLength()); }
                    catch (IllegalArgumentException e) { continue; }
                    if (message.response && p.getPort() != PORT) continue;
                    if (pending.incrementAndGet() > MAX_QUEUED_PACKETS) { pending.decrementAndGet(); continue; }
                    InetSocketAddress from = (InetSocketAddress) p.getSocketAddress();
                    WORK.execute(() -> {
                        pending.decrementAndGet();
                        if (transport != this) return;
                        for (Operation op : new ArrayList<>(operations))
                            if (!op.done && !op.stopping) op.receive(message, from, onGroup);
                    });
                }
            }, onGroup ? "MeglerNsd multicast" : "MeglerNsd unicast").start();
        }

        void send(Writer w, boolean answer, InetSocketAddress dest, int id) throws IOException {
            byte[] bytes = w.bytes(id);
            if (bytes.length > MAX_PACKET) throw new SocketException("mDNS packet is too large");
            if (dest == null) dest = new InetSocketAddress(group(), PORT);
            (answer ? multicast : query).send(new DatagramPacket(bytes, bytes.length, dest));
        }

        void close() {
            query.close();
            if (multicast != null) multicast.close();
        }
    }

    private static void failTransport(Transport t, Exception e) {
        if (transport != t) return;
        Log.w(TAG, "mDNS active link is unavailable", e);
        for (Operation op : new ArrayList<>(t.operations)) {
            if (op.stopping) op.stop();
            else op.fail(NsdManager.FAILURE_INTERNAL_ERROR);
        }
    }

    private static void watch(Transport t) {
        if (t != transport) return;
        try {
            if (!t.link.matches(new Link())) throw new SocketException("The default mDNS link changed");
        } catch (IOException | SecurityException e) {
            failTransport(t, e);
            return;
        }
        long now = SystemClock.elapsedRealtime();
        for (Operation op : new ArrayList<>(t.operations)) if (!op.stopping) op.tick(now);
        if (t == transport) WORK.schedule(() -> watch(t), 250, TimeUnit.MILLISECONDS);
    }

    private abstract static class Operation {
        final Object listener;
        final Executor executor;
        final Network requested;
        final NetworkRequest request;
        Transport sockets;
        volatile boolean done, stopping;
        boolean started;

        Operation(Object listener, Executor executor, Network requested, NetworkRequest request) {
            if (listener == null) throw new IllegalArgumentException("Null NSD listener");
            this.listener = listener;
            this.executor = executor;
            this.requested = requested;
            this.request = request;
        }

        void open() {
            if (stopping) return;
            try {
                Link link = new Link();
                NetworkCapabilities caps = request == null ? null : CONNECTIVITY.getNetworkCapabilities(link.network);
                if ((requested != null && !requested.equals(link.network))
                        || (request != null && (caps == null || !request.canBeSatisfiedBy(caps)))) {
                    throw new SocketException("Requested network is not the active mDNS link");
                }
                if (transport != null && !transport.link.matches(link)) failTransport(transport, new SocketException("The default mDNS link changed"));
                boolean first = transport == null;
                if (first) transport = new Transport(link);
                sockets = transport;
                sockets.operations.add(this);
                sockets.join();
                if (first) {
                    Log.i(TAG, "ACL network: opened DNS-SD on the active link");
                    Transport watching = sockets;
                    WORK.schedule(() -> watch(watching), 250, TimeUnit.MILLISECONDS);
                }
                start();
            } catch (IOException | SecurityException e) {
                Log.w(TAG, "Cannot start mDNS on the requested link", e);
                if (!stopping) fail(NsdManager.FAILURE_INTERNAL_ERROR);
            }
        }

        boolean finish(boolean stopped) {
            synchronized (ACTIVE) {
                if (done || (!stopped && stopping)) return false;
                done = true;
                if (ACTIVE.get(listener) == this) ACTIVE.remove(listener);
            }
            if (sockets != null && sockets.operations.remove(this) && sockets.operations.isEmpty()) {
                sockets.close();
                if (transport == sockets) transport = null;
            }
            return true;
        }
        void send(Writer w, boolean answer, InetSocketAddress dest, int id) throws IOException {
            sockets.send(w, answer, dest, id);
        }
        void accept(Runnable action) { callback(executor, action); }
        void acceptRunning(Runnable action) { accept(() -> { if (!done && !stopping) action.run(); }); }
        abstract void start() throws IOException;
        abstract void fail(int code);
        abstract void stop();
        void tick(long now) {}
        abstract void receive(MdnsPacket packet, InetSocketAddress from, boolean onGroup);
    }

    private static void submit(Operation op) {
        synchronized (ACTIVE) {
            if (ACTIVE.containsKey(op.listener)) throw new IllegalArgumentException("NSD listener already in use");
            if (ACTIVE.size() >= MAX_TASKS) {
                WORK.execute(() -> op.fail(NsdManager.FAILURE_MAX_LIMIT));
                return;
            }
            ACTIVE.put(op.listener, op);
            WORK.execute(op::open);
        }
    }

    private static boolean tryStop(Object listener, Class<? extends Operation> type) {
        synchronized (ACTIVE) {
            Operation op = ACTIVE.get(listener);
            if (!type.isInstance(op) || op.stopping) return false;
            op.stopping = true;
            WORK.execute(() -> { if (!op.done) op.stop(); });
            return true;
        }
    }

    private static void stop(Object listener, Class<? extends Operation> type) {
        if (!tryStop(listener, type)) throw new IllegalArgumentException("NSD listener not registered");
    }

    public static void discover(DiscoveryType type, String asked, Network network, NetworkRequest request,
            Executor executor, NsdManager.DiscoveryListener listener) {
        submit(new Discovery(type, asked, network, request, executor, listener));
    }
    public static void stopDiscovery(NsdManager.DiscoveryListener listener) { stop(listener, Discovery.class); }

    private static final class Discovery extends Operation {
        final String type, asked;
        final List<String> labels, serviceLabels;
        final NsdManager.DiscoveryListener target;
        final Map<String, Found> found = new HashMap<>();
        long next, interval = 1000;

        private static final class Found {
            final String name;
            final long expires;
            Found(String name, long expires) { this.name = name; this.expires = expires; }
        }

        Discovery(DiscoveryType type, String asked, Network network, NetworkRequest request, Executor executor, NsdManager.DiscoveryListener target) {
            super(target, executor, network, request);
            this.target = target;
            this.type = type.serviceType;
            this.asked = asked;
            serviceLabels = name(null, type.serviceType + ".local");
            labels = new ArrayList<>();
            if (type.subtype != null) {
                labels.add(type.subtype);
                labels.add("_sub");
            }
            labels.addAll(serviceLabels);
        }

        private void ask(long now) throws IOException {
            Writer w = new Writer(false, false);
            w.question(labels, PTR);
            send(w, false, null, 0);
            next = now + interval;
            interval = Math.min(60000, interval * 2);
        }
        @Override void start() throws IOException {
            ask(SystemClock.elapsedRealtime());
            started = true;
            accept(() -> target.onDiscoveryStarted(asked));
        }
        @Override void tick(long now) {
            Iterator<Found> it = found.values().iterator();
            while (it.hasNext()) {
                Found value = it.next();
                if (now >= value.expires) {
                    it.remove();
                    NsdServiceInfo info = info(value.name);
                    acceptRunning(() -> target.onServiceLost(info));
                }
            }
            if (now >= next) {
                try { ask(now); }
                catch (IOException e) { Log.w(TAG, "mDNS discovery send failed", e); fail(NsdManager.FAILURE_INTERNAL_ERROR); }
            }
        }
        NsdServiceInfo info(String instance) {
            NsdServiceInfo info = new NsdServiceInfo(instance, type + ".");
            info.setNetwork(sockets.link.network);
            info.setInterfaceIndex(sockets.link.iface.getIndex());
            return info;
        }
        @Override void receive(MdnsPacket packet, InetSocketAddress from, boolean onGroup) {
            if (!packet.response) return;
            for (Record r : packet.records) {
                if (!matches(r)) continue;
                String instance = r.target.get(0), key = instance.toLowerCase(Locale.ROOT);
                Found old = found.get(key);
                if (r.ttl == 0) {
                    if (old != null) {
                        found.remove(key);
                        NsdServiceInfo info = info(old.name);
                        acceptRunning(() -> target.onServiceLost(info));
                    }
                } else if (old != null || found.size() < 128) {
                    found.put(key, new Found(old == null ? instance : old.name, SystemClock.elapsedRealtime() + r.ttl * 1000L));
                    if (old == null) {
                        NsdServiceInfo info = info(instance);
                        acceptRunning(() -> target.onServiceFound(info));
                    }
                }
            }
        }
        private boolean matches(Record r) {
            return r.type == PTR && sameName(r.name, labels) && r.target != null
                    && r.target.size() == serviceLabels.size() + 1
                    && sameName(r.target.subList(1, r.target.size()), serviceLabels);
        }
        @Override void fail(int code) {
            if (!finish(false)) return;
            accept(() -> { if (started) target.onStopDiscoveryFailed(asked, code); else target.onStartDiscoveryFailed(asked, code); });
        }
        @Override void stop() { if (finish(true)) accept(() -> target.onDiscoveryStopped(asked)); }
    }

    public static void resolve(String type, NsdServiceInfo info, Executor executor, NsdManager.ResolveListener listener) {
        submit(new Resolution(type, info, executor, listener));
    }
    public static void stopResolution(NsdManager.ResolveListener listener) { stop(listener, Resolution.class); }
    public static void cancelInfoResolution(NsdManager.ResolveListener listener) { tryStop(listener, Resolution.class); }

    private static final class Resolution extends Operation {
        final NsdServiceInfo info;
        final List<String> labels;
        final NsdManager.ResolveListener target;
        final List<InetAddress> addresses = new ArrayList<>();
        List<String> host;
        int port;
        long next, deadline, readyAt;
        byte[] txt;

        Resolution(String type, NsdServiceInfo info, Executor executor, NsdManager.ResolveListener target) {
            super(target, executor, info.getNetwork(), null);
            this.info = new NsdServiceInfo(info);
            this.target = target;
            labels = name(info.getServiceName(), type + ".local");
        }
        private void ask(long now) throws IOException {
            Writer w = new Writer(false, false);
            if (host == null) w.question(labels, SRV);
            if (txt == null) w.question(labels, TXT);
            if (host != null && addresses.isEmpty()) { w.question(host, A); w.question(host, AAAA); }
            if (w.queryCount != 0) send(w, false, null, 0);
            next = now + 1000;
        }
        @Override void start() throws IOException {
            long now = SystemClock.elapsedRealtime();
            deadline = now + 6000;
            ask(now);
        }
        @Override void tick(long now) {
            if (readyAt != 0 && now >= readyAt) { succeed(); return; }
            if (now >= deadline) { fail(NsdManager.FAILURE_INTERNAL_ERROR); return; }
            if (now >= next) {
                try { ask(now); }
                catch (IOException e) { Log.w(TAG, "mDNS resolution send failed", e); fail(NsdManager.FAILURE_INTERNAL_ERROR); }
            }
        }
        @Override void receive(MdnsPacket packet, InetSocketAddress from, boolean onGroup) {
            if (!packet.response) return;
            for (Record r : packet.records) {
                if (r.ttl == 0 || !sameName(labels, r.name)) continue;
                if (r.type == SRV && r.port > 0) {
                    if (host == null || !sameName(host, r.target)) { addresses.clear(); readyAt = 0; next = 0; }
                    host = r.target;
                    port = r.port;
                } else if (r.type == TXT) txt = r.data;
            }
            if (host == null) return;
            for (Record r : packet.records) {
                if (r.ttl == 0 || addresses.size() >= 32 || !sameName(host, r.name)) continue;
                try {
                    InetAddress a;
                    if (r.type == A && r.data.length == 4) a = InetAddress.getByAddress(r.data);
                    else if (r.type == AAAA && r.data.length == 16) {
                        a = Inet6Address.getByAddress(null, r.data, 0);
                        if (a.isLinkLocalAddress()) a = Inet6Address.getByAddress(null, r.data, sockets.link.iface.getIndex());
                    } else continue;
                    if (!a.isMulticastAddress() && !a.isAnyLocalAddress() && !addresses.contains(a)) addresses.add(a);
                } catch (UnknownHostException e) { Log.w(TAG, "Invalid DNS-SD address", e); }
            }
            if (!addresses.isEmpty()) {
                if (txt != null) succeed();
                else if (readyAt == 0) readyAt = Math.min(deadline, SystemClock.elapsedRealtime() + 750);
            }
        }
        void succeed() {
            if (!finish(false)) return;
            addresses.sort((a, b) -> Boolean.compare(a instanceof Inet6Address, b instanceof Inet6Address));
            info.setHostAddresses(addresses);
            info.setPort(port);
            info.setHostname(String.join(".", host));
            info.setTxtRecords(txt);
            info.setNetwork(sockets.link.network);
            info.setInterfaceIndex(sockets.link.iface.getIndex());
            accept(() -> target.onServiceResolved(info));
        }
        @Override void fail(int code) { if (finish(false)) accept(() -> target.onResolveFailed(info, code)); }
        @Override void stop() { if (finish(true)) accept(() -> target.onResolutionStopped(info)); }
    }

    public static void register(String type, NsdServiceInfo info, Executor executor, NsdManager.RegistrationListener listener) {
        submit(new Registration(type, info, executor, listener));
    }
    public static void unregister(NsdManager.RegistrationListener listener) { stop(listener, Registration.class); }

    private static final class Registration extends Operation {
        final NsdServiceInfo info;
        final List<String> labels, instance;
        final NsdManager.RegistrationListener target;
        long repeat;

        Registration(String type, NsdServiceInfo info, Executor executor, NsdManager.RegistrationListener target) {
            super(target, executor, info.getNetwork(), null);
            this.info = new NsdServiceInfo(info);
            this.target = target;
            labels = name(null, type + ".local");
            instance = name(info.getServiceName(), type + ".local");
        }
        @Override void start() throws IOException {
            if (sockets.multicast == null) throw new SocketException("Cannot advertise without joining mDNS");
            for (Operation op : sockets.operations) {
                if (op != this && op.started && op instanceof Registration && sameName(instance, ((Registration) op).instance)) {
                    fail(NsdManager.FAILURE_ALREADY_ACTIVE);
                    return;
                }
            }
            announce(false);
            started = true;
            repeat = SystemClock.elapsedRealtime() + 1000;
            accept(() -> target.onServiceRegistered(new NsdServiceInfo(info)));
        }
        @Override void tick(long now) {
            if (repeat == 0 || now < repeat) return;
            repeat = 0;
            try { announce(false); }
            catch (IOException e) { Log.w(TAG, "mDNS announcement failed", e); fail(NsdManager.FAILURE_INTERNAL_ERROR); }
        }
        private void records(Writer w, List<String> asked, int type, boolean goodbye) {
            boolean all = asked == null, any = type == ANY;
            boolean browse = all || ((type == PTR || any) && sameName(asked, labels));
            boolean service = browse || sameName(asked, instance);
            boolean host = browse || (service && (any || type == SRV)) || sameName(asked, sockets.host);
            int recordTtl = goodbye ? 0 : w.legacy ? 10 : 4500;
            int addressTtl = goodbye ? 0 : w.legacy ? 10 : 120;
            if (all || ((any || type == PTR) && sameName(asked, SERVICE_TYPES))) w.answer(SERVICE_TYPES, PTR, recordTtl, MdnsPacket.target(labels, 0));
            if (browse) w.answer(labels, PTR, recordTtl, MdnsPacket.target(instance, 0));
            if (service && (browse || any || type == SRV)) w.answer(instance, SRV, addressTtl, MdnsPacket.target(sockets.host, info.getPort()));
            if (service && (browse || any || type == TXT)) w.answer(instance, TXT, recordTtl, info.getTxtRecord());
            if (host)
                for (InetAddress a : sockets.link.addresses) {
                    int kind = a instanceof Inet4Address ? A : AAAA;
                    if (service || any || type == kind) w.answer(sockets.host, kind, addressTtl, a.getAddress());
                }
        }
        private void announce(boolean goodbye) throws IOException {
            Writer w = new Writer(true, false);
            records(w, null, ANY, goodbye);
            send(w, true, null, 0);
        }
        @Override void receive(MdnsPacket packet, InetSocketAddress from, boolean onGroup) {
            if (packet.response || !onGroup || !started) return;
            boolean legacy = from.getPort() != PORT;
            Writer group = new Writer(true, false), direct = new Writer(true, legacy);
            for (Question q : packet.questions) {
                if (legacy) direct.question(q.name, q.type);
                records(legacy || q.unicast ? direct : group, q.name, q.type, false);
            }
            try {
                if (direct.answerCount > 0) send(direct, true, from, legacy ? packet.id : 0);
                if (group.answerCount > 0) send(group, true, null, 0);
            } catch (IOException e) { Log.w(TAG, "mDNS response could not be sent", e); }
        }
        @Override void fail(int code) {
            if (!finish(false)) return;
            accept(() -> {
                if (started) target.onUnregistrationFailed(new NsdServiceInfo(info), code);
                else target.onRegistrationFailed(new NsdServiceInfo(info), code);
            });
        }
        @Override void stop() {
            if (started) {
                try { announce(true); }
                catch (IOException e) { Log.w(TAG, "mDNS goodbye could not be sent", e); }
            }
            if (finish(true)) accept(() -> target.onServiceUnregistered(new NsdServiceInfo(info)));
        }
    }
}
