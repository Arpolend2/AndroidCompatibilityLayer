// Overlay of core/framework/gen-src/android/service/credentials/CallingAppInfo.java (tools/build-framework.sh): the
// original's is a signature, whose constructors dropped the package, the signing info and the origin they were given, so
// getPackageName() said null. Google Play services' credential chooser (identitycredentials' SignInCredentialChooserActivity,
// run in the app's process here) sends its credential provider a BeginGetCredentialRequest holding one of these, and the
// provider read a null package name: a NullPointerException on its binder thread, no answer ever, and the chooser's empty
// full-screen window over Spotify's sign-in taking every tap (a Lumia 950 XL, 0.1.0.902). Kept here as Android keeps it.
package android.service.credentials;

import android.content.pm.SigningInfo;
import android.os.Parcel;
import android.os.Parcelable;

public final class CallingAppInfo implements Parcelable {
    public static final Parcelable.Creator<CallingAppInfo> CREATOR = megler.Parcels.kept(CallingAppInfo.class);

    private final String mPackageName;
    private final SigningInfo mSigningInfo;
    private final String mOrigin;

    public CallingAppInfo(String packageName, SigningInfo signingInfo) { this(packageName, signingInfo, null); }

    public CallingAppInfo(String packageName, SigningInfo signingInfo, String origin) {
        if (packageName == null || packageName.isEmpty()) throw new IllegalArgumentException("package name must not be empty");
        if (signingInfo == null) throw new NullPointerException("signingInfo must not be null");
        mPackageName = packageName;
        mSigningInfo = signingInfo;
        mOrigin = origin;
    }

    public String getPackageName() { return mPackageName; }
    public SigningInfo getSigningInfo() { return mSigningInfo; }
    public String getOrigin() { return mOrigin; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    @Override public String toString() {
        return "CallingAppInfo {packageName= " + mPackageName + ", origin= " + mOrigin + "}";
    }
}
