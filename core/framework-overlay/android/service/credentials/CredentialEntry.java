// Overlay of core/framework/gen-src/android/service/credentials/CredentialEntry.java (tools/build-framework.sh): the
// original's is a signature, whose constructors dropped the option id, the type and the slice: an entry of a credential
// list (an account to sign in with, a saved password) held nothing. Kept here as Android 14 keeps it.
package android.service.credentials;

import android.app.slice.Slice;
import android.os.Parcel;
import android.os.Parcelable;

public final class CredentialEntry implements Parcelable {
    public static final Parcelable.Creator<CredentialEntry> CREATOR = megler.Parcels.kept(CredentialEntry.class);

    private final String mBeginGetCredentialOptionId;
    private final String mType;
    private final Slice mSlice;

    public CredentialEntry(String beginGetCredentialOptionId, String type, Slice slice) {
        if (beginGetCredentialOptionId == null || beginGetCredentialOptionId.isEmpty())
            throw new IllegalArgumentException("beginGetCredentialOptionId must not be null, or empty");
        mBeginGetCredentialOptionId = beginGetCredentialOptionId;
        mType = notEmpty(type);
        mSlice = BeginGetCredentialResponse.nonNull(slice, "slice");
    }

    public CredentialEntry(BeginGetCredentialOption beginGetCredentialOption, Slice slice) {
        this(BeginGetCredentialResponse.nonNull(beginGetCredentialOption, "beginGetCredentialOption").getId(), beginGetCredentialOption.getType(), slice);
    }

    /** An entry of no option: one registered with the credential manager ahead of a request (Android's has no option id then). */
    public CredentialEntry(String type, Slice slice) {
        mBeginGetCredentialOptionId = null;
        mType = notEmpty(type);
        mSlice = BeginGetCredentialResponse.nonNull(slice, "slice");
    }

    private static String notEmpty(String type) {
        if (type == null || type.isEmpty()) throw new IllegalArgumentException("type must not be null, or empty");
        return type;
    }

    public String getBeginGetCredentialOptionId() { return mBeginGetCredentialOptionId; }
    public String getType() { return mType; }
    public Slice getSlice() { return mSlice; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }
}
