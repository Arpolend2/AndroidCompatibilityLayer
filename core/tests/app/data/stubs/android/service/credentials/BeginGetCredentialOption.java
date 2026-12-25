package android.service.credentials;

/** Compile-only (tools/build-test-app.sh, "stubs"): what the step credential-provider-values calls of Android 14's class (android.jar 29 has none). */
public final class BeginGetCredentialOption implements android.os.Parcelable {
    public BeginGetCredentialOption(String id, String type, android.os.Bundle candidateQueryData) {}
    public String getId() { return null; }
    public String getType() { return null; }
    public android.os.Bundle getCandidateQueryData() { return null; }
    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel dest, int flags) {}
}
