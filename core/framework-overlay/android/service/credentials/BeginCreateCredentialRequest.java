// Overlay of core/framework/gen-src/android/service/credentials/BeginCreateCredentialRequest.java (tools/build-framework.sh):
// the original's is a signature, whose constructors dropped the type, the data and the calling app: Google Play services'
// credential chooser asks its provider where a new password or passkey can be saved with one of these, and the provider
// read nulls, as it did of BeginGetCredentialRequest's (CallingAppInfo.java beside this one). Kept as Android 14 keeps it.
package android.service.credentials;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

public final class BeginCreateCredentialRequest implements Parcelable {
    public static final Parcelable.Creator<BeginCreateCredentialRequest> CREATOR = megler.Parcels.kept(BeginCreateCredentialRequest.class);

    private final CallingAppInfo mCallingAppInfo;
    private final String mType;
    private final Bundle mData;

    public BeginCreateCredentialRequest(String type, Bundle data, CallingAppInfo callingAppInfo) {
        if (type == null || type.isEmpty()) throw new IllegalArgumentException("type must not be null or empty");
        mType = type;
        mData = new Bundle();
        mData.putAll(BeginGetCredentialResponse.nonNull(data, "data"));
        mCallingAppInfo = callingAppInfo;
    }

    public BeginCreateCredentialRequest(String type, Bundle data) { this(type, data, null); }

    public CallingAppInfo getCallingAppInfo() { return mCallingAppInfo; }
    public String getType() { return mType; }
    public Bundle getData() { return mData; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }
}
