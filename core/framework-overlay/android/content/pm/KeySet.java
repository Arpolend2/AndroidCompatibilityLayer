// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's KeySet, a
// package's set of signing keys known by its token, which the platform's IPackageManager (android.content.pm.IPackageManager)
// names in its signatures: every type a signature names is there to be looked up (java.lang.reflect.Proxy, which
// megler.PlatformInterfaces makes of that interface, reads all its methods' types). Megler's package service answers no key set.
package android.content.pm;

/** A set of signing keys, known by the token the package service gives it. */
public class KeySet implements android.os.Parcelable {
    private final android.os.IBinder token;

    public KeySet(android.os.IBinder token) {
        if (token == null) throw new NullPointerException("null value for KeySet IBinder token");
        this.token = token;
    }

    public android.os.IBinder getToken() { return token; }

    @Override public boolean equals(Object o) { return o instanceof KeySet && ((KeySet) o).token == token; }
    @Override public int hashCode() { return token.hashCode(); }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(android.os.Parcel out, int flags) { out.writeStrongBinder(token); }

    public static final android.os.Parcelable.Creator<KeySet> CREATOR = new android.os.Parcelable.Creator<KeySet>() {
        @Override public KeySet createFromParcel(android.os.Parcel in) { return new KeySet(in.readStrongBinder()); }
        @Override public KeySet[] newArray(int size) { return new KeySet[size]; }
    };
}
