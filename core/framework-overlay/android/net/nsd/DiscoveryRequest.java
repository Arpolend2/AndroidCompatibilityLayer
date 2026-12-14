package android.net.nsd;

import android.net.Network;
import android.os.Parcel;
import android.os.Parcelable;

public final class DiscoveryRequest implements Parcelable {
    private final int protocol;
    private final String type, subtype;
    private final Network network;

    private DiscoveryRequest(int protocol, String type, String subtype, Network network) {
        this.protocol = protocol; this.type = type; this.subtype = subtype; this.network = network;
    }

    protected DiscoveryRequest() { this(NsdManager.PROTOCOL_DNS_SD, null, null, null); }
    public int getProtocolType() { return protocol; }
    public String getServiceType() { return type; }
    public String getSubtype() { return subtype; }
    public Network getNetwork() { return network; }

    public static final class Builder {
        private final int protocol;
        private String type, subtype;
        private Network network;
        public Builder(int protocol, String type) { this.protocol = protocol; this.type = type; }
        public Builder(String type) { this(NsdManager.PROTOCOL_DNS_SD, type); }
        Builder() { this((String) null); }
        public Builder setServiceType(String newType) { type = newType; return this; }
        public Builder setSubtype(String newSubtype) { subtype = newSubtype; return this; }
        public Builder setNetwork(Network newNetwork) { network = newNetwork; return this; }
        public DiscoveryRequest build() { return new DiscoveryRequest(protocol, type, subtype, network); }
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel p, int flags) {
        p.writeInt(protocol); p.writeString(type); p.writeString(subtype);
        p.writeInt(network == null ? 0 : network.getNetId());
    }
    public static final Parcelable.Creator<DiscoveryRequest> CREATOR = new Parcelable.Creator<DiscoveryRequest>() {
        @Override public DiscoveryRequest createFromParcel(Parcel p) {
            int protocol = p.readInt();
            String type = p.readString(), subtype = p.readString();
            int id = p.readInt();
            return new DiscoveryRequest(protocol, type, subtype, id == 0 ? null : new Network(id));
        }
        @Override public DiscoveryRequest[] newArray(int n) { return new DiscoveryRequest[n]; }
    };
}
