package android.service.credentials;

/** Compile-only (tools/build-test-app.sh, "stubs"): what the step credential-provider-values calls of Android 14's class (android.jar 29 has none). */
public final class CredentialEntry implements android.os.Parcelable {
    public CredentialEntry(BeginGetCredentialOption option, android.app.slice.Slice slice) {}
    public String getBeginGetCredentialOptionId() { return null; }
    public String getType() { return null; }
    public android.app.slice.Slice getSlice() { return null; }
    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel dest, int flags) {}
}
