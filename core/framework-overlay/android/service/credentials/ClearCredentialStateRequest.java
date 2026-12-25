// Overlay of core/framework/gen-src/android/service/credentials/ClearCredentialStateRequest.java (tools/build-framework.sh):
// the original's is a signature, whose constructor dropped the calling app and the data it was given. Kept here as
// Android 14 keeps it.
package android.service.credentials;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

public final class ClearCredentialStateRequest implements Parcelable {
    public static final Parcelable.Creator<ClearCredentialStateRequest> CREATOR = megler.Parcels.kept(ClearCredentialStateRequest.class);

    private final CallingAppInfo mCallingAppInfo;
    private final Bundle mData;

    public ClearCredentialStateRequest(CallingAppInfo callingAppInfo, Bundle data) {
        mCallingAppInfo = BeginGetCredentialResponse.nonNull(callingAppInfo, "callingAppInfo");
        mData = BeginGetCredentialResponse.nonNull(data, "data");
    }

    public CallingAppInfo getCallingAppInfo() { return mCallingAppInfo; }
    public Bundle getData() { return mData; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }
}
