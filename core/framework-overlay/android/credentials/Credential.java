// Overlay of core/framework/gen-src/android/credentials/Credential.java (tools/build-framework.sh): the original's is a
// signature, whose constructor dropped the type and the data it was given: a passkey's assertion (the data's
// androidx.credentials.BUNDLE_KEY_AUTHENTICATION_RESPONSE_JSON) came to the app as nothing. Kept here as Android 14 keeps it.
package android.credentials;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

public final class Credential implements Parcelable {
    public static final Parcelable.Creator<Credential> CREATOR = megler.Parcels.kept(Credential.class);

    public static final String TYPE_PASSWORD_CREDENTIAL = "android.credentials.TYPE_PASSWORD_CREDENTIAL";

    private final String mType;
    private final Bundle mData;

    public Credential(String type, Bundle data) {
        if (type == null || type.isEmpty()) throw new IllegalArgumentException("type must not be empty");
        if (data == null) throw new NullPointerException("data must not be null");
        mType = type;
        mData = data;
    }

    public String getType() { return mType; }
    public Bundle getData() { return mData; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    /* (Not its data: a password or an assertion is not for the log.) */
    @Override public String toString() { return "Credential {type=" + mType + "}"; }
}
