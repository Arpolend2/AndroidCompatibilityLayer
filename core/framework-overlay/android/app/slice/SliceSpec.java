// Overlay of core/framework/gen-src/android/app/slice/SliceSpec.java (tools/build-framework.sh): the original's is a
// signature, whose constructor dropped the type and the revision it was given, so getType() said null. Android 14's
// credential providers mark each entry of a credential list with a slice of a spec whose type says what the entry is
// (androidx.credentials.provider's PasswordCredentialEntry and the like, and Google Play services' copies of them), and
// read the type back to rebuild the entry: kept here as Android keeps it.
package android.app.slice;

import android.os.Parcel;
import android.os.Parcelable;

public final class SliceSpec implements Parcelable {
    public static final Parcelable.Creator<SliceSpec> CREATOR = megler.Parcels.kept(SliceSpec.class);

    private final String mType;
    private final int mRevision;

    public SliceSpec(String type, int revision) {
        mType = type;
        mRevision = revision;
    }

    /* (Megler's Parcel keeps the object written, as for the framework's other such classes: megler.Parcels.) */
    public SliceSpec(Parcel source) {
        SliceSpec kept = CREATOR.createFromParcel(source);
        mType = kept != null ? kept.mType : null;
        mRevision = kept != null ? kept.mRevision : 0;
    }

    public String getType() { return mType; }
    public int getRevision() { return mRevision; }

    /** As Android's: a spec of the same type whose revision is this one's or older can be shown by what shows this one. */
    public boolean canRender(SliceSpec candidate) {
        if (candidate == null || mType == null || !mType.equals(candidate.mType)) return false;
        return mRevision >= candidate.mRevision;
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    @Override public boolean equals(Object other) {
        if (!(other instanceof SliceSpec)) return false;
        SliceSpec o = (SliceSpec) other;
        return mRevision == o.mRevision && java.util.Objects.equals(mType, o.mType);
    }
    @Override public int hashCode() { return java.util.Objects.hash(mType, mRevision); }
    @Override public String toString() { return "SliceSpec{" + mType + "," + mRevision + "}"; }
}
