package android.credentials;

/** Compile-only (tools/build-test-app.sh, "stubs"): what the step credential-request-values calls of Android 14's class (android.jar 29 has none). */
public final class GetCredentialRequest implements android.os.Parcelable {
    public java.util.List<CredentialOption> getCredentialOptions() { return null; }
    public android.os.Bundle getData() { return null; }
    public String getOrigin() { return null; }
    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel dest, int flags) {}
    public static final class Builder {
        public Builder(android.os.Bundle data) {}
        public Builder addCredentialOption(CredentialOption option) { return this; }
        public Builder setOrigin(String origin) { return this; }
        public GetCredentialRequest build() { return null; }
    }
}
