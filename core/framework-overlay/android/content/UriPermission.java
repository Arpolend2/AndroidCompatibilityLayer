// Overlay of core/framework/gen-src/android/content/UriPermission.java (tools/build-framework.sh). Android's: a permission to a
// URI that the app has taken to keep (ContentResolver.takePersistableUriPermission), as getPersistedUriPermissions lists them:
// the URI, whether it reads and writes, and when it was taken. The original was the generated signatures, which kept nothing.
package android.content;

import android.net.Uri;
import android.os.Parcel;
import android.os.Parcelable;

/** A persisted permission to a URI: the URI, its modes and when it was taken. */
public final class UriPermission implements Parcelable {
    public static final long INVALID_TIME = Long.MIN_VALUE;
    private final Uri mUri;
    private final int mModeFlags;
    private final long mPersistedTime;

    public UriPermission(Uri uri, int modeFlags, long persistedTime) {
        mUri = uri;
        mModeFlags = modeFlags;
        mPersistedTime = persistedTime;
    }

    public UriPermission(Parcel in) {
        mUri = in.readParcelable(null);
        mModeFlags = in.readInt();
        mPersistedTime = in.readLong();
    }

    public Uri getUri() { return mUri; }
    public boolean isReadPermission() { return (mModeFlags & Intent.FLAG_GRANT_READ_URI_PERMISSION) != 0; }
    public boolean isWritePermission() { return (mModeFlags & Intent.FLAG_GRANT_WRITE_URI_PERMISSION) != 0; }
    public long getPersistedTime() { return mPersistedTime; }

    @Override public String toString() {
        return "UriPermission {uri=" + mUri + ", modeFlags=" + mModeFlags + ", persistedTime=" + mPersistedTime + "}";
    }

    @Override public int describeContents() { return 0; }

    @Override public void writeToParcel(Parcel dest, int flags) {
        dest.writeParcelable(mUri, flags);
        dest.writeInt(mModeFlags);
        dest.writeLong(mPersistedTime);
    }

    public static final Parcelable.Creator<UriPermission> CREATOR = new Parcelable.Creator<UriPermission>() {
        @Override public UriPermission createFromParcel(Parcel in) { return new UriPermission(in); }
        @Override public UriPermission[] newArray(int size) { return new UriPermission[size]; }
    };
}
