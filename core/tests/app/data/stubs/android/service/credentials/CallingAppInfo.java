package android.service.credentials;

/** Compile-only (tools/build-test-app.sh, "stubs"): what the step credential-provider-values calls of Android 14's class (android.jar 29 has none). */
public final class CallingAppInfo implements android.os.Parcelable {
    public CallingAppInfo(String packageName, android.content.pm.SigningInfo signingInfo, String origin) {}
    public String getPackageName() { return null; }
    public android.content.pm.SigningInfo getSigningInfo() { return null; }
    public String getOrigin() { return null; }
    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel dest, int flags) {}
}
