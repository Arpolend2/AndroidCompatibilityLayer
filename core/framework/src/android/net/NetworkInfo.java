package android.net;

import android.os.Parcel;
import android.os.Parcelable;

public class NetworkInfo implements Parcelable {
    public enum State { CONNECTING, CONNECTED, SUSPENDED, DISCONNECTING, DISCONNECTED, UNKNOWN }
    public enum DetailedState { IDLE, SCANNING, CONNECTING, AUTHENTICATING, OBTAINING_IPADDR, CONNECTED, SUSPENDED, DISCONNECTING, DISCONNECTED, FAILED, BLOCKED, VERIFYING_POOR_LINK, CAPTIVE_PORTAL_CHECK }
    private int type, subtype;
    private String typeName, subtypeName, reason, extraInfo;
    private State state = State.UNKNOWN;
    private DetailedState detailedState = DetailedState.IDLE;
    private boolean available, failover, roaming;

    public NetworkInfo() { this(ConnectivityManager.TYPE_WIFI, true); }
    NetworkInfo(int type, boolean connected) {
        this(type, 0, nameOf(type), "");
        state = connected ? State.CONNECTED : State.DISCONNECTED;
        detailedState = connected ? DetailedState.CONNECTED : DetailedState.DISCONNECTED;
        available = connected;
    }
    public NetworkInfo(int type, int subtype, String typeName, String subtypeName) {
        this.type = type;
        this.subtype = subtype;
        this.typeName = typeName;
        this.subtypeName = subtypeName;
    }
    public NetworkInfo(NetworkInfo source) {
        this();
        if (source == null) return;
        synchronized (source) {
            type = source.type;
            subtype = source.subtype;
            typeName = source.typeName;
            subtypeName = source.subtypeName;
            reason = source.reason;
            extraInfo = source.extraInfo;
            state = source.state;
            detailedState = source.detailedState;
            available = source.available;
            failover = source.failover;
            roaming = source.roaming;
        }
    }
    private static String nameOf(int type) {
        switch (type) {
            case ConnectivityManager.TYPE_WIFI: return "WIFI";
            case ConnectivityManager.TYPE_MOBILE: return "MOBILE";
            case ConnectivityManager.TYPE_ETHERNET: return "ETHERNET";
            case ConnectivityManager.TYPE_BLUETOOTH: return "BLUETOOTH";
            default: return "UNKNOWN";
        }
    }
    public synchronized int getType() { return type; }
    public synchronized int getSubtype() { return subtype; }
    public synchronized String getTypeName() { return typeName; }
    public synchronized String getSubtypeName() { return subtypeName; }
    public synchronized boolean isConnectedOrConnecting() { return state == State.CONNECTED || state == State.CONNECTING; }
    public synchronized boolean isConnected() { return state == State.CONNECTED; }
    public synchronized boolean isAvailable() { return available; }
    public synchronized boolean isFailover() { return failover; }
    public synchronized boolean isRoaming() { return roaming; }
    public synchronized boolean isSuspended() { return state == State.SUSPENDED; }
    public synchronized State getState() { return state; }
    public synchronized DetailedState getDetailedState() { return detailedState; }
    public synchronized String getReason() { return reason; }
    public synchronized String getExtraInfo() { return extraInfo; }
    public synchronized void setDetailedState(DetailedState detailed, String reason, String extraInfo) {
        switch (detailed) {
            case CONNECTING: case AUTHENTICATING: case OBTAINING_IPADDR: case VERIFYING_POOR_LINK: case CAPTIVE_PORTAL_CHECK:
                state = State.CONNECTING; break;
            case CONNECTED: state = State.CONNECTED; break;
            case SUSPENDED: state = State.SUSPENDED; break;
            case DISCONNECTING: state = State.DISCONNECTING; break;
            default: state = State.DISCONNECTED;
        }
        detailedState = detailed;
        this.reason = reason;
        this.extraInfo = extraInfo;
    }
    public synchronized void setExtraInfo(String info) { extraInfo = info; }
    public synchronized void setFailover(boolean value) { failover = value; }
    public synchronized void setIsAvailable(boolean value) { available = value; }
    public synchronized void setRoaming(boolean value) { roaming = value; }
    public synchronized void setSubtype(int subtype, String name) { this.subtype = subtype; subtypeName = name; }
    public synchronized void setType(int value) { type = value; }
    public synchronized String toShortString() { return typeName + "[" + subtypeName + "]/" + state + "/" + detailedState; }
    @Override public synchronized String toString() {
        return "[type: " + typeName + "[" + subtypeName + "], state: " + state + "/" + detailedState
                + ", reason: " + (reason == null ? "(unspecified)" : reason)
                + ", extra: " + (extraInfo == null ? "(none)" : extraInfo)
                + ", failover: " + failover + ", available: " + available + ", roaming: " + roaming + "]";
    }
    public int describeContents() { return 0; }
    @Override public synchronized void writeToParcel(Parcel out, int flags) {
        out.writeInt(type); out.writeInt(subtype);
        out.writeString(typeName); out.writeString(subtypeName);
        out.writeString(state.name()); out.writeString(detailedState.name());
        out.writeInt(failover ? 1 : 0); out.writeInt(available ? 1 : 0); out.writeInt(roaming ? 1 : 0);
        out.writeString(reason); out.writeString(extraInfo);
    }
    public static final Parcelable.Creator<NetworkInfo> CREATOR = new Parcelable.Creator<NetworkInfo>() {
        @Override public NetworkInfo createFromParcel(Parcel in) {
            NetworkInfo info = new NetworkInfo(in.readInt(), in.readInt(), in.readString(), in.readString());
            info.state = State.valueOf(in.readString());
            info.detailedState = DetailedState.valueOf(in.readString());
            info.failover = in.readInt() != 0;
            info.available = in.readInt() != 0;
            info.roaming = in.readInt() != 0;
            info.reason = in.readString();
            info.extraInfo = in.readString();
            return info;
        }
        @Override public NetworkInfo[] newArray(int size) { return new NetworkInfo[size]; }
    };
}
