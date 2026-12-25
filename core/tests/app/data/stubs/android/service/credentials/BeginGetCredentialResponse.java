package android.service.credentials;

/** Compile-only (tools/build-test-app.sh, "stubs"): what the step credential-provider-values calls of Android 14's class (android.jar 29 has none). */
public final class BeginGetCredentialResponse implements android.os.Parcelable {
    public java.util.List<CredentialEntry> getCredentialEntries() { return null; }
    public java.util.List<Action> getActions() { return null; }
    public java.util.List<Action> getAuthenticationActions() { return null; }
    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel dest, int flags) {}
    public static final class Builder {
        public Builder addCredentialEntry(CredentialEntry entry) { return this; }
        public Builder addAction(Action action) { return this; }
        public Builder addAuthenticationAction(Action action) { return this; }
        public BeginGetCredentialResponse build() { return null; }
    }
}
