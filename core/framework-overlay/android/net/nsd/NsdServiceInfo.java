package android.net.nsd;

import android.net.Network;
import android.os.Parcel;
import android.os.Parcelable;
import java.io.ByteArrayOutputStream;
import java.net.Inet6Address;
import java.net.InetAddress;
import java.net.UnknownHostException;
import java.nio.charset.StandardCharsets;
import java.time.Instant;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

public final class NsdServiceInfo implements Parcelable {
    private static final int TXT_LIMIT = 1300;
    private String name, type, hostname;
    private int port, interfaceIndex;
    private Network network;
    private Instant expiration;
    private byte[] publicKey;
    private final Map<String, byte[]> attributes = new LinkedHashMap<>();
    private List<InetAddress> addresses = new ArrayList<>();
    private Set<String> subtypes = new LinkedHashSet<>();

    public NsdServiceInfo() {}
    public NsdServiceInfo(String name, String type) { this.name = name; this.type = type; }
    public NsdServiceInfo(NsdServiceInfo o) {
        if (o == null) return;
        name = o.name;
        type = o.type;
        hostname = o.hostname;
        port = o.port;
        interfaceIndex = o.interfaceIndex;
        network = o.network;
        expiration = o.expiration;
        publicKey = copy(o.publicKey);
        addresses = new ArrayList<>(o.addresses);
        subtypes = new LinkedHashSet<>(o.subtypes);
        for (Map.Entry<String, byte[]> a : o.attributes.entrySet()) attributes.put(a.getKey(), copy(a.getValue()));
    }

    public String getServiceName() { return name; }
    public void setServiceName(String n) { name = n; }
    public String getServiceType() { return type; }
    public void setServiceType(String t) { type = t; }
    public String getHostname() { return hostname; }
    public void setHostname(String h) { hostname = h; }
    public int getPort() { return port; }
    public void setPort(int p) { port = p; }
    public int getInterfaceIndex() { return interfaceIndex; }
    public void setInterfaceIndex(int i) { interfaceIndex = i; }
    public Network getNetwork() { return network; }
    public void setNetwork(Network n) { network = n; }
    public Instant getExpirationTime() { return expiration; }
    public void setExpirationTime(Instant t) { expiration = t; }
    public byte[] getPublicKey() { return copy(publicKey); }
    public void setPublicKey(byte[] k) { publicKey = copy(k); }
    public InetAddress getHost() { return addresses.isEmpty() ? null : addresses.get(0); }
    public void setHost(InetAddress a) {
        addresses.clear();
        if (a != null) addresses.add(a);
    }
    public List<InetAddress> getHostAddresses() { return new ArrayList<>(addresses); }
    public void setHostAddresses(List<InetAddress> a) { addresses = a == null ? new ArrayList<>() : new ArrayList<>(a); }
    public Set<String> getSubtypes() { return Collections.unmodifiableSet(new LinkedHashSet<>(subtypes)); }
    public void setSubtypes(Set<String> s) { subtypes = s == null ? new LinkedHashSet<>() : new LinkedHashSet<>(s); }

    private static byte[] copy(byte[] bytes) { return bytes == null ? null : bytes.clone(); }
    private static boolean validKey(String key) {
        if (key == null || key.isEmpty()) return false;
        for (int i = 0; i < key.length(); i++) {
            char c = key.charAt(i);
            if (c < 32 || c > 126 || c == '=') return false;
        }
        return true;
    }
    private String existingKey(String key) {
        for (String saved : attributes.keySet()) if (saved.equalsIgnoreCase(key)) return saved;
        return null;
    }
    private static int entrySize(String key, byte[] value) { return key.length() + (value == null ? 0 : 1 + value.length); }
    public Map<String, byte[]> getAttributes() {
        Map<String, byte[]> result = new LinkedHashMap<>();
        for (Map.Entry<String, byte[]> a : attributes.entrySet()) result.put(a.getKey(), copy(a.getValue()));
        return Collections.unmodifiableMap(result);
    }
    public void setAttribute(String key, String value) {
        setAttribute(key, value == null ? null : value.getBytes(StandardCharsets.UTF_8));
    }
    public void setAttribute(String key, byte[] value) {
        if (!validKey(key) || entrySize(key, value) > 255) throw new IllegalArgumentException("Invalid DNS-SD TXT attribute");
        String old = existingKey(key);
        int size = 1 + entrySize(key, value);
        for (Map.Entry<String, byte[]> a : attributes.entrySet())
            if (!a.getKey().equals(old)) size += 1 + entrySize(a.getKey(), a.getValue());
        if (size > TXT_LIMIT) throw new IllegalArgumentException("DNS-SD TXT record is too large");
        if (old != null) attributes.remove(old);
        attributes.put(key, copy(value));
    }
    public void removeAttribute(String key) { attributes.remove(existingKey(key)); }
    public byte[] getTxtRecord() {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        for (Map.Entry<String, byte[]> a : attributes.entrySet()) {
            byte[] key = a.getKey().getBytes(StandardCharsets.US_ASCII), value = a.getValue();
            out.write(entrySize(a.getKey(), value));
            out.write(key, 0, key.length);
            if (value != null) { out.write('='); out.write(value, 0, value.length); }
        }
        return out.size() == 0 ? new byte[] {0} : out.toByteArray();
    }
    public void setTxtRecords(byte[] txt) {
        attributes.clear();
        if (txt == null || txt.length > TXT_LIMIT) return;
        for (int start = 0; start < txt.length; ) {
            int length = txt[start++] & 255, end = start + length, eq = start;
            if (end > txt.length) break;
            while (eq < end && txt[eq] != '=') eq++;
            String key = new String(txt, start, eq - start, StandardCharsets.US_ASCII);
            if (validKey(key) && existingKey(key) == null)
                attributes.put(key, eq == end ? null : Arrays.copyOfRange(txt, eq + 1, end));
            start = end;
        }
    }

    @Override public String toString() {
        StringBuilder b = new StringBuilder("name: ").append(name).append(", type: ").append(type)
                .append(", hostAddresses: ").append(addresses).append(", hostname: ").append(hostname).append(", port: ").append(port);
        if (!attributes.isEmpty()) b.append(", txtRecord: ").append(new String(getTxtRecord(), StandardCharsets.UTF_8));
        return b.toString();
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel p, int flags) {
        p.writeString(name); p.writeString(type); p.writeString(hostname);
        p.writeInt(port); p.writeInt(interfaceIndex); p.writeInt(network == null ? 0 : network.getNetId());
        p.writeByteArray(publicKey); p.writeByteArray(getTxtRecord());
        p.writeInt(addresses.size());
        for (InetAddress a : addresses) {
            p.writeByteArray(a.getAddress());
            p.writeInt(a instanceof Inet6Address ? ((Inet6Address) a).getScopeId() : 0);
        }
        p.writeInt(subtypes.size());
        for (String subtype : subtypes) p.writeString(subtype);
        p.writeInt(expiration == null ? 0 : 1);
        if (expiration != null) { p.writeLong(expiration.getEpochSecond()); p.writeInt(expiration.getNano()); }
    }

    public static final Parcelable.Creator<NsdServiceInfo> CREATOR = new Parcelable.Creator<NsdServiceInfo>() {
        @Override public NsdServiceInfo createFromParcel(Parcel p) {
            NsdServiceInfo s = new NsdServiceInfo(p.readString(), p.readString());
            s.hostname = p.readString(); s.port = p.readInt(); s.interfaceIndex = p.readInt();
            int netId = p.readInt();
            if (netId != 0) s.network = new Network(netId);
            s.publicKey = p.createByteArray();
            s.setTxtRecords(p.createByteArray());
            int n = p.readInt();
            if (n < 0 || n > p.dataAvail() / 8) throw new IllegalArgumentException("Invalid NSD address count");
            for (int i = 0; i < n; i++) {
                byte[] bytes = p.createByteArray();
                int scope = p.readInt();
                if (bytes == null || (bytes.length != 4 && bytes.length != 16))
                    throw new IllegalArgumentException("Invalid NSD address");
                try { s.addresses.add(bytes.length == 16 ? Inet6Address.getByAddress(null, bytes, scope) : InetAddress.getByAddress(bytes)); }
                catch (UnknownHostException e) { throw new IllegalArgumentException("Invalid NSD address", e); }
            }
            n = p.readInt();
            if (n < 0 || n > p.dataAvail() / 4) throw new IllegalArgumentException("Invalid NSD subtype count");
            for (int i = 0; i < n; i++) s.subtypes.add(p.readString());
            if (p.readInt() != 0) s.expiration = Instant.ofEpochSecond(p.readLong(), p.readInt());
            return s;
        }
        @Override public NsdServiceInfo[] newArray(int n) { return new NsdServiceInfo[n]; }
    };
}
