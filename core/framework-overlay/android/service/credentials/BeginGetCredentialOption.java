// Overlay of core/framework/gen-src/android/service/credentials/BeginGetCredentialOption.java (tools/build-framework.sh):
// the original's is a signature, whose constructor dropped the id, the type and the query data it was given, so a
// credential provider asked for a sign-in read a null id and type (Google Play services' provider: a NullPointerException
// and no answer: CallingAppInfo.java beside this one says what followed). Kept here as Android 14 keeps it, the id put
// into the query data under BUNDLE_ID_KEY, as Android's does, for AndroidX's provider to find it there.
package android.service.credentials;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

public final class BeginGetCredentialOption implements Parcelable {
    public static final Parcelable.Creator<BeginGetCredentialOption> CREATOR = megler.Parcels.kept(BeginGetCredentialOption.class);

    private static final String BUNDLE_ID_KEY = "android.service.credentials.BeginGetCredentialOption.BUNDLE_ID_KEY";

    private final String mId;
    private final String mType;
    private final Bundle mCandidateQueryData;

    public BeginGetCredentialOption(String id, String type, Bundle candidateQueryData) {
        if (id == null || id.isEmpty()) throw new IllegalArgumentException("id must not be empty");
        if (type == null || type.isEmpty()) throw new IllegalArgumentException("type must not be empty");
        if (candidateQueryData == null) throw new NullPointerException("candidateQueryData must not be null");
        mId = id;
        mType = type;
        /* (A copy, as Android's: the caller's bundle -- Bundle.EMPTY, as Google Play services pass -- is not written to.) */
        mCandidateQueryData = new Bundle();
        mCandidateQueryData.putAll(candidateQueryData);
        mCandidateQueryData.putString(BUNDLE_ID_KEY, id);
    }

    public String getId() { return mId; }
    public String getType() { return mType; }
    public Bundle getCandidateQueryData() { return mCandidateQueryData; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    @Override public String toString() { return "BeginGetCredentialOption {id=" + mId + ", type=" + mType + "}"; }
}
