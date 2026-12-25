// Overlay of core/framework/gen-src/android/service/credentials/GetCredentialRequest.java (tools/build-framework.sh): the
// original's is a signature, whose constructor dropped the calling app and the options it was given. What a credential
// provider's activity reads of the entry the user picked; kept here as Android 14 keeps it.
package android.service.credentials;

import android.credentials.CredentialOption;
import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.List;

public final class GetCredentialRequest implements Parcelable {
    public static final Parcelable.Creator<GetCredentialRequest> CREATOR = megler.Parcels.kept(GetCredentialRequest.class);

    private final CallingAppInfo mCallingAppInfo;
    private final List<CredentialOption> mCredentialOptions;

    public GetCredentialRequest(CallingAppInfo callingAppInfo, List<CredentialOption> credentialOptions) {
        mCallingAppInfo = BeginGetCredentialResponse.nonNull(callingAppInfo, "callingAppInfo");
        mCredentialOptions = new ArrayList<>(BeginGetCredentialResponse.nonNull(credentialOptions, "credentialOptions"));
    }

    public CallingAppInfo getCallingAppInfo() { return mCallingAppInfo; }
    public List<CredentialOption> getCredentialOptions() { return mCredentialOptions; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }
}
