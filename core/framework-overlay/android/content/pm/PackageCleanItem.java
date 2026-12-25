// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's hidden
// PackageCleanItem, a package whose external storage is to be cleaned, which the platform's IPackageManager
// (android.content.pm.IPackageManager) names in its signatures: every type a signature names is there to be looked up
// (java.lang.reflect.Proxy, which megler.PlatformInterfaces makes of that interface, reads all its methods' types). Megler's
// package service answers none.
package android.content.pm;

/** A package whose external storage the system is to clean, for a user, with its code or without. */
public class PackageCleanItem implements android.os.Parcelable {
    public final int userId;
    public final String packageName;
    public final boolean andCode;

    public PackageCleanItem(int userId, String packageName, boolean andCode) {
        this.userId = userId;
        this.packageName = packageName;
        this.andCode = andCode;
    }

    @Override public boolean equals(Object o) {
        if (!(o instanceof PackageCleanItem)) return false;
        PackageCleanItem p = (PackageCleanItem) o;
        return userId == p.userId && andCode == p.andCode && java.util.Objects.equals(packageName, p.packageName);
    }
    @Override public int hashCode() { return java.util.Objects.hash(userId, packageName, andCode); }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(android.os.Parcel out, int flags) {
        out.writeInt(userId);
        out.writeString(packageName);
        out.writeInt(andCode ? 1 : 0);
    }

    public static final android.os.Parcelable.Creator<PackageCleanItem> CREATOR = new android.os.Parcelable.Creator<PackageCleanItem>() {
        @Override public PackageCleanItem createFromParcel(android.os.Parcel in) { return new PackageCleanItem(in.readInt(), in.readString(), in.readInt() != 0); }
        @Override public PackageCleanItem[] newArray(int size) { return new PackageCleanItem[size]; }
    };
}
