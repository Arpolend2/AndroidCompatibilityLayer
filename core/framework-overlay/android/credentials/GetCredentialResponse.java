// Overlay of core/framework/gen-src/android/credentials/GetCredentialResponse.java (tools/build-framework.sh): the original's
// is a signature, whose constructor dropped the credential it was given, so getCredential() said null. A credential
// provider's screen (Google Play services' passkey screens) answers the Credential Manager with one of these, and the app
// (the WebView's CredManHelper, AndroidX) reads the credential out of it. Kept here as Android 14 keeps it.
package android.credentials;

import android.os.Parcel;
import android.os.Parcelable;

public final class GetCredentialResponse implements Parcelable {
    public static final Parcelable.Creator<GetCredentialResponse> CREATOR = megler.Parcels.kept(GetCredentialResponse.class);

    private final Credential mCredential;

    public GetCredentialResponse(Credential credential) {
        if (credential == null) throw new NullPointerException("credential must not be null");
        mCredential = credential;
    }

    public Credential getCredential() { return mCredential; }
    /* (The autofill field a credential was asked for in: none here, as an app's own request has none on Android.) */
    public android.view.autofill.AutofillId getAutofillId() { return null; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    @Override public String toString() { return "GetCredentialResponse {credential=" + mCredential + "}"; }
}
