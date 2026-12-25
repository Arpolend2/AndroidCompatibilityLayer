package android.credentials;

/** Compile-only (tools/build-test-app.sh, "stubs"): what the step credential-request-values calls of Android 14's class (android.jar 29 has none). */
public final class GetCredentialResponse implements android.os.Parcelable {
    public GetCredentialResponse(Credential credential) {}
    public Credential getCredential() { return null; }
    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel dest, int flags) {}
}
