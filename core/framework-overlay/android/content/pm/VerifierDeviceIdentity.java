// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's hidden
// VerifierDeviceIdentity, the device's identity as package verifiers are told it, which the platform's IPackageManager
// (android.content.pm.IPackageManager) names in its signatures: every type a signature names is there to be looked up
// (java.lang.reflect.Proxy, which megler.PlatformInterfaces makes of that interface, reads all its methods' types). Megler's
// package service answers none: there is no package verifier here.
package android.content.pm;

/** The device's identity as package verifiers are told it: a 64-bit number. */
public class VerifierDeviceIdentity implements android.os.Parcelable {
    private final long mIdentity;

    public VerifierDeviceIdentity(long identity) { mIdentity = identity; }

    @Override public boolean equals(Object o) { return o instanceof VerifierDeviceIdentity && ((VerifierDeviceIdentity) o).mIdentity == mIdentity; }
    @Override public int hashCode() { return (int) mIdentity; }
    @Override public String toString() { return Long.toHexString(mIdentity); }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(android.os.Parcel out, int flags) { out.writeLong(mIdentity); }

    public static final android.os.Parcelable.Creator<VerifierDeviceIdentity> CREATOR = new android.os.Parcelable.Creator<VerifierDeviceIdentity>() {
        @Override public VerifierDeviceIdentity createFromParcel(android.os.Parcel in) { return new VerifierDeviceIdentity(in.readLong()); }
        @Override public VerifierDeviceIdentity[] newArray(int size) { return new VerifierDeviceIdentity[size]; }
    };
}
