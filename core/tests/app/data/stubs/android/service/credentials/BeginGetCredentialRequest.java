package android.service.credentials;

/** Compile-only (tools/build-test-app.sh, "stubs"): what the step credential-provider-values calls of Android 14's class (android.jar 29 has none). */
public final class BeginGetCredentialRequest implements android.os.Parcelable {
    public CallingAppInfo getCallingAppInfo() { return null; }
    public java.util.List<BeginGetCredentialOption> getBeginGetCredentialOptions() { return null; }
    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel dest, int flags) {}
    public static final class Builder {
        public Builder setCallingAppInfo(CallingAppInfo callingAppInfo) { return this; }
        public Builder setBeginGetCredentialOptions(java.util.List<BeginGetCredentialOption> options) { return this; }
        public Builder addBeginGetCredentialOption(BeginGetCredentialOption option) { return this; }
        public BeginGetCredentialRequest build() { return null; }
    }
}
