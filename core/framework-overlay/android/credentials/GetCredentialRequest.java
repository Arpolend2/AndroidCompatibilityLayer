// Overlay of core/framework/gen-src/android/credentials/GetCredentialRequest.java (tools/build-framework.sh): the original's
// is a signature, whose builder dropped the request's data and every option added to it, so a request reached the Credential
// Manager (megler.Credentials) with nothing asked in it. The WebView's CredManHelper builds Google's sign-in passkey request so
// (the options, the data, the page's origin). Kept here as Android 14 keeps it.
package android.credentials;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public final class GetCredentialRequest implements Parcelable {
    public static final Parcelable.Creator<GetCredentialRequest> CREATOR = megler.Parcels.kept(GetCredentialRequest.class);

    private final List<CredentialOption> mCredentialOptions;
    private final Bundle mData;
    private final String mOrigin;
    private final boolean mAlwaysSendAppInfoToProvider;

    private GetCredentialRequest(List<CredentialOption> options, Bundle data, String origin, boolean alwaysSendAppInfoToProvider) {
        mCredentialOptions = options;
        mData = data;
        mOrigin = origin;
        mAlwaysSendAppInfoToProvider = alwaysSendAppInfoToProvider;
    }

    public List<CredentialOption> getCredentialOptions() { return mCredentialOptions; }
    public Bundle getData() { return mData; }
    public String getOrigin() { return mOrigin; }
    public boolean alwaysSendAppInfoToProvider() { return mAlwaysSendAppInfoToProvider; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    @Override public String toString() {
        return "GetCredentialRequest {credentialOption=" + mCredentialOptions + ", data=" + mData + ", origin=" + mOrigin
            + ", alwaysSendAppInfoToProvider=" + mAlwaysSendAppInfoToProvider + "}";
    }

    public static final class Builder {
        private List<CredentialOption> mCredentialOptions = new ArrayList<>();
        private final Bundle mData;
        private String mOrigin;
        private boolean mAlwaysSendAppInfoToProvider = true;

        public Builder(Bundle data) {
            if (data == null) throw new NullPointerException("data must not be null");
            mData = data;
        }

        public Builder addCredentialOption(CredentialOption credentialOption) {
            if (credentialOption == null) throw new NullPointerException("credentialOption must not be null");
            mCredentialOptions.add(credentialOption);
            return this;
        }

        public Builder setCredentialOptions(List<CredentialOption> credentialOptions) {
            if (credentialOptions == null) throw new NullPointerException("credentialOptions must not be null");
            for (CredentialOption o : credentialOptions) if (o == null) throw new NullPointerException("credentialOptions must not contain null");
            mCredentialOptions = new ArrayList<>(credentialOptions);
            return this;
        }

        public Builder setAlwaysSendAppInfoToProvider(boolean value) { mAlwaysSendAppInfoToProvider = value; return this; }

        public Builder setOrigin(String origin) { mOrigin = origin; return this; }

        public GetCredentialRequest build() {
            if (mCredentialOptions.isEmpty()) throw new IllegalArgumentException("credentialOptions must not be empty");
            int passwords = 0;
            for (CredentialOption o : mCredentialOptions) if (Credential.TYPE_PASSWORD_CREDENTIAL.equals(o.getType())) passwords++;
            if (passwords > 1) throw new IllegalArgumentException("Multiple password options are not supported");
            return new GetCredentialRequest(Collections.unmodifiableList(new ArrayList<>(mCredentialOptions)), mData, mOrigin, mAlwaysSendAppInfoToProvider);
        }
    }
}
