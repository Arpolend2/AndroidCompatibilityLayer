// Overlay of core/framework/gen-src/android/service/credentials/CreateCredentialRequest.java (tools/build-framework.sh): the
// original's is a signature, whose constructor dropped the calling app, the type and the data it was given -- Google Play
// services' credential chooser puts one into the intent of the place picked to save a password or passkey in. Kept here
// as Android 14 keeps it.
package android.service.credentials;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

public final class CreateCredentialRequest implements Parcelable {
    public static final Parcelable.Creator<CreateCredentialRequest> CREATOR = megler.Parcels.kept(CreateCredentialRequest.class);

    private final CallingAppInfo mCallingAppInfo;
    private final String mType;
    private final Bundle mData;

    public CreateCredentialRequest(CallingAppInfo callingAppInfo, String type, Bundle data) {
        if (type == null || type.isEmpty()) throw new IllegalArgumentException("type must not be null or empty");
        mCallingAppInfo = BeginGetCredentialResponse.nonNull(callingAppInfo, "callingAppInfo");
        mType = type;
        mData = BeginGetCredentialResponse.nonNull(data, "data");
    }

    public CallingAppInfo getCallingAppInfo() { return mCallingAppInfo; }
    public String getType() { return mType; }
    public Bundle getData() { return mData; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }
}
