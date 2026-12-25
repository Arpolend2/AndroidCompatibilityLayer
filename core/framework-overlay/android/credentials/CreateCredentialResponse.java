// Overlay of core/framework/gen-src/android/credentials/CreateCredentialResponse.java (tools/build-framework.sh): the
// original's is a signature, whose constructor dropped the data it was given: the passkey a provider made (its
// androidx.credentials.BUNDLE_KEY_REGISTRATION_RESPONSE_JSON) came to the app as nothing. Kept here as Android 14 keeps it.
package android.credentials;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

public final class CreateCredentialResponse implements Parcelable {
    public static final Parcelable.Creator<CreateCredentialResponse> CREATOR = megler.Parcels.kept(CreateCredentialResponse.class);

    private final Bundle mData;

    public CreateCredentialResponse(Bundle data) {
        if (data == null) throw new NullPointerException("data must not be null");
        mData = data;
    }

    public Bundle getData() { return mData; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    @Override public String toString() { return "CreateCredentialResponse {data=...}"; }
}
