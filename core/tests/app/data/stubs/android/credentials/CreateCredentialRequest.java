package android.credentials;

/** Compile-only (tools/build-test-app.sh, "stubs"): what the step credential-request-values calls of Android 14's class (android.jar 29 has none). */
public final class CreateCredentialRequest implements android.os.Parcelable {
    public String getType() { return null; }
    public android.os.Bundle getCredentialData() { return null; }
    public android.os.Bundle getCandidateQueryData() { return null; }
    public String getOrigin() { return null; }
    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel dest, int flags) {}
    public static final class Builder {
        public Builder(String type, android.os.Bundle credentialData, android.os.Bundle candidateQueryData) {}
        public Builder setOrigin(String origin) { return this; }
        public CreateCredentialRequest build() { return null; }
    }
}
