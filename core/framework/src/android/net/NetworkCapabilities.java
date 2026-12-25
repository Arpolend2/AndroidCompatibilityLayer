package android.net;
// A network's capabilities and transports, as Android keeps them: a set of each (bits by their numbers), which
// ConnectivityManager fills for the network the phone has (megler.Connectivity) -- INTERNET, VALIDATED only when it reaches the
// Internet, NOT_METERED when it is not metered, its transport --, and which a NetworkRequest is matched against. A new one has
// Android's defaults (NOT_RESTRICTED, TRUSTED, NOT_VPN) and no transport. Each answered the same before, a Wi-Fi network that is
// not metered and reaches the Internet, whatever the phone had.
public final class NetworkCapabilities implements android.os.Parcelable {
    public static final int NET_CAPABILITY_MMS = 0, NET_CAPABILITY_SUPL = 1, NET_CAPABILITY_INTERNET = 12, NET_CAPABILITY_NOT_METERED = 11, NET_CAPABILITY_NOT_RESTRICTED = 13,
        NET_CAPABILITY_TRUSTED = 14, NET_CAPABILITY_NOT_VPN = 15, NET_CAPABILITY_VALIDATED = 16, NET_CAPABILITY_CAPTIVE_PORTAL = 17, NET_CAPABILITY_NOT_ROAMING = 18,
        NET_CAPABILITY_FOREGROUND = 19, NET_CAPABILITY_NOT_CONGESTED = 20, NET_CAPABILITY_NOT_SUSPENDED = 21, NET_CAPABILITY_TEMPORARILY_NOT_METERED = 25;
    public static final int TRANSPORT_CELLULAR = 0, TRANSPORT_WIFI = 1, TRANSPORT_BLUETOOTH = 2, TRANSPORT_ETHERNET = 3, TRANSPORT_VPN = 4, TRANSPORT_WIFI_AWARE = 5, TRANSPORT_LOWPAN = 6, TRANSPORT_USB = 8;
    /** Android's default capabilities, a new one's. */
    private static final long DEFAULT_CAPABILITIES = (1L << NET_CAPABILITY_NOT_RESTRICTED) | (1L << NET_CAPABILITY_TRUSTED) | (1L << NET_CAPABILITY_NOT_VPN);
    private long mCaps = DEFAULT_CAPABILITIES, mForbidden, mTransports;
    private long mKnownAbsent;
    private boolean mPartialSnapshot;
    private int mDown, mUp, mSignal = SIGNAL_STRENGTH_UNSPECIFIED;
    private android.net.TransportInfo mTransportInfo;
    NetworkCapabilities(int snapshot) {
        clearAll();
        if ((snapshot & 3) == 3) {
            int[] capabilities = { NET_CAPABILITY_INTERNET, NET_CAPABILITY_VALIDATED, NET_CAPABILITY_NOT_METERED,
                NET_CAPABILITY_NOT_RESTRICTED, NET_CAPABILITY_TRUSTED, NET_CAPABILITY_NOT_VPN, NET_CAPABILITY_NOT_ROAMING,
                NET_CAPABILITY_FOREGROUND, NET_CAPABILITY_NOT_CONGESTED, NET_CAPABILITY_NOT_SUSPENDED };
            for (int c : capabilities) addCapability(c);
            addTransportType(TRANSPORT_WIFI);
            mDown = 100000; mUp = 50000; mSignal = -50;
            return;
        }
        mPartialSnapshot = true;
        if ((snapshot & 32) != 0) addCapability(NET_CAPABILITY_INTERNET);
        if ((snapshot & 64) != 0) addCapability(NET_CAPABILITY_VALIDATED);
        if ((snapshot & 128) != 0) addCapability(NET_CAPABILITY_TRUSTED);
        if ((snapshot & 256) != 0) addCapability(NET_CAPABILITY_NOT_METERED);
        if ((snapshot & 512) != 0) mKnownAbsent |= 1L << NET_CAPABILITY_NOT_METERED;
        if ((snapshot & 1024) != 0) addCapability(NET_CAPABILITY_NOT_ROAMING);
        if ((snapshot & 2048) != 0) mKnownAbsent |= 1L << NET_CAPABILITY_NOT_ROAMING;
        if ((snapshot & 4096) != 0) addCapability(NET_CAPABILITY_NOT_RESTRICTED);
        if ((snapshot & 8192) != 0) addCapability(NET_CAPABILITY_NOT_VPN);
        switch (snapshot & 28) {
        case 4: addTransportType(TRANSPORT_WIFI); break;
        case 8: addTransportType(TRANSPORT_CELLULAR); break;
        case 12: addTransportType(TRANSPORT_ETHERNET); break;
        case 16: addTransportType(TRANSPORT_BLUETOOTH); break;
        }
    }
    private static boolean valid(int c) { return c >= 0 && c < 64; }
    public boolean hasCapability(int c) { return valid(c) && (mCaps & (1L << c)) != 0; }
    boolean isCapabilityKnownAbsent(int c) {
        return valid(c) && !hasCapability(c) && (!mPartialSnapshot || (mKnownAbsent & (1L << c)) != 0);
    }
    public boolean hasForbiddenCapability(int c) { return valid(c) && (mForbidden & (1L << c)) != 0; }
    public boolean hasTransport(int t) { return valid(t) && (mTransports & (1L << t)) != 0; }
    private static int[] bits(long v) {
        int[] out = new int[Long.bitCount(v)];
        for (int i = 0, n = 0; i < 64; i++) if ((v & (1L << i)) != 0) out[n++] = i;
        return out;
    }
    public int[] getCapabilities() { return bits(mCaps); }
    public int[] getForbiddenCapabilities() { return bits(mForbidden); }
    public int[] getTransportTypes() { return bits(mTransports); }
    public long getCapabilitiesInternal() { return mCaps; }
    public long getTransportTypesInternal() { return mTransports; }
    public NetworkCapabilities addCapability(int c) { if (valid(c)) { mCaps |= 1L << c; mForbidden &= ~(1L << c); mKnownAbsent &= ~(1L << c); } return this; }
    public NetworkCapabilities removeCapability(int c) { if (valid(c)) { mCaps &= ~(1L << c); mKnownAbsent |= 1L << c; } return this; }
    public NetworkCapabilities addForbiddenCapability(int c) { if (valid(c)) { mForbidden |= 1L << c; mCaps &= ~(1L << c); } return this; }
    public NetworkCapabilities removeForbiddenCapability(int c) { if (valid(c)) mForbidden &= ~(1L << c); return this; }
    public NetworkCapabilities setCapability(int c, boolean on) { return on ? addCapability(c) : removeCapability(c); }
    public NetworkCapabilities addTransportType(int t) { if (valid(t)) mTransports |= 1L << t; return this; }
    public NetworkCapabilities removeTransportType(int t) { if (valid(t)) mTransports &= ~(1L << t); return this; }
    public NetworkCapabilities setTransportType(int t, boolean on) { return on ? addTransportType(t) : removeTransportType(t); }
    public void setCapabilities(int[] caps) { setCapabilities(caps, new int[0]); }
    public void setCapabilities(int[] caps, int[] forbidden) {
        mCaps = mForbidden = mKnownAbsent = 0;
        mPartialSnapshot = false;
        if (caps != null) for (int c : caps) addCapability(c);
        if (forbidden != null) for (int c : forbidden) addForbiddenCapability(c);
    }
    public void setTransportTypes(int[] types) { mTransports = 0; if (types != null) for (int t : types) addTransportType(t); }
    public int getLinkDownstreamBandwidthKbps() { return mDown; } public int getLinkUpstreamBandwidthKbps() { return mUp; } public int getSignalStrength() { return mSignal; }
    public NetworkCapabilities setLinkDownstreamBandwidthKbps(int kbps) { mDown = kbps; return this; }
    public NetworkCapabilities setLinkUpstreamBandwidthKbps(int kbps) { mUp = kbps; return this; }
    public NetworkCapabilities setSignalStrength(int strength) { mSignal = strength; return this; }
    public boolean hasSignalStrength() { return mSignal > SIGNAL_STRENGTH_UNSPECIFIED; }
    public android.net.TransportInfo getTransportInfo() { return mTransportInfo; }
    public NetworkCapabilities setTransportInfo(android.net.TransportInfo info) { mTransportInfo = info; return this; }
    /** Android's hidden isMetered: the network has no NOT_METERED. */
    public boolean isMetered() { return !hasCapability(NET_CAPABILITY_NOT_METERED); }
    public void clearAll() { mCaps = mForbidden = mTransports = mKnownAbsent = 0; mPartialSnapshot = false; mDown = mUp = 0; mSignal = SIGNAL_STRENGTH_UNSPECIFIED; mTransportInfo = null; }
    public void set(NetworkCapabilities nc) {
        if (nc == null) { clearAll(); return; }
        mCaps = nc.mCaps; mForbidden = nc.mForbidden; mTransports = nc.mTransports; mKnownAbsent = nc.mKnownAbsent; mPartialSnapshot = nc.mPartialSnapshot;
        mDown = nc.mDown; mUp = nc.mUp; mSignal = nc.mSignal; mTransportInfo = nc.mTransportInfo;
    }
    /** As Android's, these capabilities taken for a request's: `nc` has each of them, none of those forbidden, and one of their transports if they name any. */
    public boolean satisfiedByNetworkCapabilities(NetworkCapabilities nc) {
        if (nc == null || (nc.mCaps & mCaps) != mCaps || (nc.mCaps & mForbidden) != 0) return false;
        for (int c = 0; c < 64; c++) if ((mForbidden & (1L << c)) != 0 && !nc.isCapabilityKnownAbsent(c)) return false;
        if (mTransports != 0 && (nc.mTransports & mTransports) == 0) return false;
        return mDown <= nc.mDown && mUp <= nc.mUp && (mSignal == SIGNAL_STRENGTH_UNSPECIFIED || mSignal <= nc.mSignal);
    }
    public boolean satisfiedByImmutableNetworkCapabilities(NetworkCapabilities nc) { return satisfiedByNetworkCapabilities(nc); }
    public boolean equalsNetCapabilities(NetworkCapabilities nc) { return nc != null && nc.mCaps == mCaps && nc.mForbidden == mForbidden; }
    public boolean equalsTransportTypes(NetworkCapabilities nc) { return nc != null && nc.mTransports == mTransports; }
    public boolean hasSingleTransport(int t) { return valid(t) && mTransports == 1L << t; }
    @Override public boolean equals(Object o) {
        if (!(o instanceof NetworkCapabilities)) return false;
        NetworkCapabilities nc = (NetworkCapabilities) o;
        return nc.mCaps == mCaps && nc.mForbidden == mForbidden && nc.mTransports == mTransports
                && nc.mKnownAbsent == mKnownAbsent && nc.mPartialSnapshot == mPartialSnapshot && nc.mDown == mDown && nc.mUp == mUp && nc.mSignal == mSignal
                && java.util.Objects.equals(nc.mTransportInfo, mTransportInfo);
    }
    @Override public int hashCode() { return java.util.Objects.hash(mCaps, mForbidden, mTransports, mKnownAbsent, mPartialSnapshot, mDown, mUp, mSignal, mTransportInfo); }
    private static final String[] CAPABILITY_NAMES = { "MMS", "SUPL", "DUN", "FOTA", "IMS", "CBS", "WIFI_P2P", "IA", "RCS", "XCAP", "EIMS", "NOT_METERED",
        "INTERNET", "NOT_RESTRICTED", "TRUSTED", "NOT_VPN", "VALIDATED", "CAPTIVE_PORTAL", "NOT_ROAMING", "FOREGROUND", "NOT_CONGESTED", "NOT_SUSPENDED",
        "OEM_PAID", "MCX", "PARTIAL_CONNECTIVITY", "TEMPORARILY_NOT_METERED", "OEM_PRIVATE", "VEHICLE_INTERNAL", "NOT_VCN_MANAGED", "ENTERPRISE", "VSIM", "BIP",
        "HEAD_UNIT", "MMTEL", "PRIORITIZE_LATENCY", "PRIORITIZE_BANDWIDTH", "LOCAL_NETWORK", "NOT_BANDWIDTH_CONSTRAINED" };
    private static final String[] TRANSPORT_NAMES = { "CELLULAR", "WIFI", "BLUETOOTH", "ETHERNET", "VPN", "WIFI_AWARE", "LOWPAN", "TEST", "USB", "THREAD", "SATELLITE" };
    public static String capabilityNameOf(int c) { return c >= 0 && c < CAPABILITY_NAMES.length ? CAPABILITY_NAMES[c] : Integer.toString(c); }
    public static String transportNameOf(int t) { return t >= 0 && t < TRANSPORT_NAMES.length ? TRANSPORT_NAMES[t] : "UNKNOWN"; }
    public static String capabilityNamesOf(int[] caps) { StringBuilder b = new StringBuilder(); if (caps != null) for (int c : caps) b.append(b.length() > 0 ? "&" : "").append(capabilityNameOf(c)); return b.toString(); }
    public static String transportNamesOf(int[] types) { StringBuilder b = new StringBuilder(); if (types != null) for (int t : types) b.append(b.length() > 0 ? "|" : "").append(transportNameOf(t)); return b.toString(); }
    public static boolean isValidTransport(int t) { return t >= MIN_TRANSPORT && t <= MAX_TRANSPORT; }
    /** As Android writes one: "[ Transports: WIFI Capabilities: NOT_METERED&INTERNET&... LinkUpBandwidth>=...Kbps LinkDnBandwidth>=...Kbps ]". */
    @Override public String toString() {
        StringBuilder b = new StringBuilder("[");
        if (mTransports != 0) b.append(" Transports: ").append(transportNamesOf(getTransportTypes()));
        if (mCaps != 0) b.append(" Capabilities: ").append(capabilityNamesOf(getCapabilities()));
        if (mForbidden != 0) b.append(" Forbidden: ").append(capabilityNamesOf(getForbiddenCapabilities()));
        if (mUp > 0) b.append(" LinkUpBandwidth>=").append(mUp).append("Kbps");
        if (mDown > 0) b.append(" LinkDnBandwidth>=").append(mDown).append("Kbps");
        if (hasSignalStrength()) b.append(" SignalStrength: ").append(mSignal);
        return b.append(" ]").toString();
    }
    public int describeContents() { return 0; }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public NetworkCapabilities() {}
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public static final long CONNECTIVITY_MANAGED_CAPABILITIES = 17498112L;
    public static final android.os.Parcelable.Creator CREATOR = megler.Parcels.kept(android.net.NetworkCapabilities.class);
    public void writeToParcel(android.os.Parcel p0, int p1) { megler.Parcels.write(p0, this); }
    public static final int LINK_BANDWIDTH_UNSPECIFIED = 0;
    public static final int MAX_TRANSPORT = 10;
    public static final int MIN_TRANSPORT = 0;
    public static final int NET_CAPABILITY_BIP = 31;
    public static final int NET_CAPABILITY_CBS = 5;
    public static final int NET_CAPABILITY_DUN = 2;
    public static final int NET_CAPABILITY_EIMS = 10;
    public static final int NET_CAPABILITY_ENTERPRISE = 29;
    public static final int NET_CAPABILITY_FOTA = 3;
    public static final int NET_CAPABILITY_HEAD_UNIT = 32;
    public static final int NET_CAPABILITY_IA = 7;
    public static final int NET_CAPABILITY_IMS = 4;
    public static final int NET_CAPABILITY_LOCAL_NETWORK = 36;
    public static final int NET_CAPABILITY_MCX = 23;
    public static final int NET_CAPABILITY_MMTEL = 33;
    public static final int NET_CAPABILITY_NOT_BANDWIDTH_CONSTRAINED = 37;
    public static final int NET_CAPABILITY_NOT_VCN_MANAGED = 28;
    public static final int NET_CAPABILITY_OEM_PAID = 22;
    public static final int NET_CAPABILITY_OEM_PRIVATE = 26;
    public static final int NET_CAPABILITY_PARTIAL_CONNECTIVITY = 24;
    public static final int NET_CAPABILITY_PRIORITIZE_BANDWIDTH = 35;
    public static final int NET_CAPABILITY_PRIORITIZE_LATENCY = 34;
    public static final int NET_CAPABILITY_RCS = 8;
    public static final int NET_CAPABILITY_VEHICLE_INTERNAL = 27;
    public static final int NET_CAPABILITY_VSIM = 30;
    public static final int NET_CAPABILITY_WIFI_P2P = 6;
    public static final int NET_CAPABILITY_XCAP = 9;
    public static final int NET_ENTERPRISE_ID_1 = 1;
    public static final int NET_ENTERPRISE_ID_2 = 2;
    public static final int NET_ENTERPRISE_ID_3 = 3;
    public static final int NET_ENTERPRISE_ID_4 = 4;
    public static final int NET_ENTERPRISE_ID_5 = 5;
    public static final long REDACT_ALL = -1L;
    public static final long REDACT_FOR_ACCESS_FINE_LOCATION = 1L;
    public static final long REDACT_FOR_LOCAL_MAC_ADDRESS = 2L;
    public static final long REDACT_FOR_NETWORK_SETTINGS = 4L;
    public static final long REDACT_FOR_THREAD_NETWORK_PRIVILEGED = 8L;
    public static final long REDACT_NONE = 0L;
    public static final int RES_ID_MATCH_ALL_RESERVATIONS = -1;
    public static final int RES_ID_UNSET = 0;
    public static final int SIGNAL_STRENGTH_UNSPECIFIED = -2147483648;
    public static final int TRANSPORT_SATELLITE = 10;
    public static final int TRANSPORT_TEST = 7;
    public static final int TRANSPORT_THREAD = 9;
    public NetworkCapabilities(android.net.NetworkCapabilities p0) { this(); set(p0); }
    public NetworkCapabilities(android.net.NetworkCapabilities p0, long p1) { this(); set(p0); }
    public static java.lang.String getCapabilityCarrierName(int p0) { return null; }
    public static int maxBandwidth(int p0, int p1) { return 0; }
    public static int minBandwidth(int p0, int p1) { return 0; }
    public boolean appliesToUid(int p0) { return false; }
    public java.lang.String describeCapsDifferencesFrom(android.net.NetworkCapabilities p0) { return null; }
    public java.lang.String describeFirstNonRequestableCapability() { return null; }
    public java.lang.String describeImmutableDifferences(android.net.NetworkCapabilities p0) { return null; }
    public boolean equalRequestableCapabilities(android.net.NetworkCapabilities p0) { return false; }
    public boolean equalsAdministratorUids(android.net.NetworkCapabilities p0) { return false; }
    public boolean equalsSSID(android.net.NetworkCapabilities p0) { return false; }
    public boolean equalsUids(android.net.NetworkCapabilities p0) { return false; }
    public int[] getAdministratorUids() { return null; }
    public java.util.Set getAllowedUids() { return new java.util.HashSet(); }
    public android.util.ArraySet getAllowedUidsNoCopy() { return null; }
    public long getApplicableRedactions() { return 0L; }
    public int[] getEnterpriseIds() { return null; }
    public int getEnterpriseIdsInternal() { return 0; }
    public boolean getMatchNonThreadLocalNetworks() { return (megler.Fill.get(meglerFill, "MatchNonThreadLocalNetworks") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "MatchNonThreadLocalNetworks") : false); }
    public android.net.NetworkSpecifier getNetworkSpecifier() { return null; }
    public int getOwnerUid() { return 0; }
    public java.lang.String getRequestorPackageName() { return null; }
    public int getRequestorUid() { return 0; }
    public int getReservationId() { return (megler.Fill.get(meglerFill, "ReservationId") instanceof Integer ? (Integer) megler.Fill.get(meglerFill, "ReservationId") : 0); }
    public java.lang.String getSsid() { return null; }
    public java.util.Set getSubscriptionIds() { return new java.util.HashSet(); }
    public java.util.Set getUidRanges() { return new java.util.HashSet(); }
    public java.util.Set getUids() { return new java.util.HashSet(); }
    public java.util.List getUnderlyingNetworks() { return new java.util.ArrayList(); }
    public boolean hasAllowedUids() { return false; }
    public boolean hasConnectivityManagedCapability() { return false; }
    public boolean hasEnterpriseId(int p0) { return false; }
    public boolean hasSingleTransportBesidesTest(int transport) { return valid(transport) && (mTransports & ~(1L << TRANSPORT_TEST)) == (1L << transport); }
    public boolean isPrivateDnsBroken() { return (megler.Fill.get(meglerFill, "PrivateDnsBroken") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "PrivateDnsBroken") : false); }
    public boolean isUidWithAccess(int p0) { return false; }
    public void maybeMarkCapabilitiesRestricted() {}
    public android.net.NetworkCapabilities removeAllForbiddenCapabilities() { return this; }
    public void restrictCapabilitesForTestNetwork(int p0) {}
    public void restrictCapabilitiesForTestNetwork(int p0) {}
    public boolean satisfiedBySSID(android.net.NetworkCapabilities p0) { return true; }
    public boolean satisfiedByUids(android.net.NetworkCapabilities p0) { return true; }
    public void setMatchNonThreadLocalNetworks(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "MatchNonThreadLocalNetworks", Boolean.valueOf(p0)); }
    public void setPrivateDnsBroken(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "PrivateDnsBroken", Boolean.valueOf(p0)); }
    public android.net.NetworkCapabilities setRequestorUidAndPackageName(int p0, java.lang.String p1) { return this; }
    public void setReservationId(int p0) { meglerFill = megler.Fill.put(meglerFill, "ReservationId", Integer.valueOf(p0)); }
    public android.net.NetworkCapabilities setSSID(java.lang.String p0) { return this; }
    public android.net.NetworkCapabilities setSingleUid(int p0) { return this; }
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class Builder {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        /* (What it builds: the capabilities, transports, bandwidths and signal it is given, as Android's; the rest it keeps aside.) */
        private final NetworkCapabilities mNc = new NetworkCapabilities();
        public Builder() {}
        public Builder(android.net.NetworkCapabilities p0) { mNc.set(p0); }
        public static android.net.NetworkCapabilities.Builder withoutDefaultCapabilities() { Builder b = new Builder(); b.mNc.clearAll(); return b; }
        public android.net.NetworkCapabilities.Builder addCapability(int p0) { mNc.addCapability(p0); return this; }
        public android.net.NetworkCapabilities.Builder addEnterpriseId(int p0) { return this; }
        public android.net.NetworkCapabilities.Builder addForbiddenCapability(int p0) { mNc.addForbiddenCapability(p0); return this; }
        public android.net.NetworkCapabilities.Builder addTransportType(int p0) { mNc.addTransportType(p0); return this; }
        public android.net.NetworkCapabilities build() { return new NetworkCapabilities(mNc); }
        public android.net.NetworkCapabilities.Builder removeCapability(int p0) { mNc.removeCapability(p0); return this; }
        public android.net.NetworkCapabilities.Builder removeEnterpriseId(int p0) { return this; }
        public android.net.NetworkCapabilities.Builder removeForbiddenCapability(int p0) { mNc.removeForbiddenCapability(p0); return this; }
        public android.net.NetworkCapabilities.Builder removeTransportType(int p0) { mNc.removeTransportType(p0); return this; }
        public android.net.NetworkCapabilities.Builder setAdministratorUids(int[] p0) { meglerProps.put("AdministratorUids", p0); return this; }
        public android.net.NetworkCapabilities.Builder setAllowedUids(java.util.Set p0) { meglerProps.put("AllowedUids", p0); return this; }
        public android.net.NetworkCapabilities.Builder setLinkDownstreamBandwidthKbps(int p0) { mNc.setLinkDownstreamBandwidthKbps(p0); return this; }
        public android.net.NetworkCapabilities.Builder setLinkUpstreamBandwidthKbps(int p0) { mNc.setLinkUpstreamBandwidthKbps(p0); return this; }
        public android.net.NetworkCapabilities.Builder setNetworkSpecifier(android.net.NetworkSpecifier p0) { meglerProps.put("NetworkSpecifier", p0); return this; }
        public android.net.NetworkCapabilities.Builder setOwnerUid(int p0) { meglerProps.put("OwnerUid", Integer.valueOf(p0)); return this; }
        public android.net.NetworkCapabilities.Builder setRequestorPackageName(java.lang.String p0) { meglerProps.put("RequestorPackageName", p0); return this; }
        public android.net.NetworkCapabilities.Builder setRequestorUid(int p0) { meglerProps.put("RequestorUid", Integer.valueOf(p0)); return this; }
        public android.net.NetworkCapabilities.Builder setSignalStrength(int p0) { mNc.setSignalStrength(p0); return this; }
        public android.net.NetworkCapabilities.Builder setSsid(java.lang.String p0) { meglerProps.put("Ssid", p0); return this; }
        public android.net.NetworkCapabilities.Builder setSubscriptionIds(java.util.Set p0) { meglerProps.put("SubscriptionIds", p0); return this; }
        public android.net.NetworkCapabilities.Builder setTransportInfo(android.net.TransportInfo p0) { mNc.setTransportInfo(p0); return this; }
        public android.net.NetworkCapabilities.Builder setUids(java.util.Set p0) { meglerProps.put("Uids", p0); return this; }
        public android.net.NetworkCapabilities.Builder setUnderlyingNetworks(java.util.List p0) { meglerProps.put("UnderlyingNetworks", p0); return this; }
    }
    public static final class RedactionHelper {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public static long getSpecifierApplicableRedactions(android.net.NetworkSpecifier p0) { return 0L; }
        public static android.net.NetworkSpecifier getSpecifierRedactResult(android.net.NetworkSpecifier p0, long p1) { return null; }
        protected RedactionHelper() {}
    }
    // ---- end of generated nested classes
}
