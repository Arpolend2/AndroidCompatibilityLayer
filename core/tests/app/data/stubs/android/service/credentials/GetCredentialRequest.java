package android.service.credentials;

/** Compile-only (tools/build-test-app.sh, "stubs"): what the step credential-providers' provider screen reads of Android 14's class (android.jar 29 has none). */
public final class GetCredentialRequest implements android.os.Parcelable {
    public CallingAppInfo getCallingAppInfo() { return null; }
    public java.util.List<android.credentials.CredentialOption> getCredentialOptions() { return null; }
    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel dest, int flags) {}
}
