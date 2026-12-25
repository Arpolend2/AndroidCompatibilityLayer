// Overlay of core/framework/gen-src/android/credentials/CredentialOption.java (tools/build-framework.sh): the original's is a
// signature, whose constructor and builder dropped the type and the two bundles they were given, so an option of a sign-in
// request said getType() null. What an app asks Android 14's Credential Manager for -- a passkey (the WebView's
// CredManHelper, AndroidX's framework provider), a password -- is one of these, and the credential provider's screen reads it
// back from the request the manager hands it (android.service.credentials.GetCredentialRequest, megler.Credentials). Kept
// here as Android 14 keeps it.
package android.credentials;

import android.content.ComponentName;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

import java.util.Collections;
import java.util.HashSet;
import java.util.Set;

public final class CredentialOption implements Parcelable {
    public static final Parcelable.Creator<CredentialOption> CREATOR = megler.Parcels.kept(CredentialOption.class);

    public static final String SUPPORTED_ELEMENT_KEYS = "android.credentials.GetCredentialOption.SUPPORTED_ELEMENT_KEYS";

    private final String mType;
    private final Bundle mCredentialRetrievalData;
    private final Bundle mCandidateQueryData;
    private final boolean mIsSystemProviderRequired;
    private final Set<ComponentName> mAllowedProviders;

    public CredentialOption(String type, Bundle credentialRetrievalData, Bundle candidateQueryData, boolean isSystemProviderRequired) {
        this(type, credentialRetrievalData, candidateQueryData, isSystemProviderRequired, new HashSet<ComponentName>());
    }

    private CredentialOption(String type, Bundle credentialRetrievalData, Bundle candidateQueryData, boolean isSystemProviderRequired,
                             Set<ComponentName> allowedProviders) {
        if (type == null || type.isEmpty()) throw new IllegalArgumentException("type must not be empty");
        if (credentialRetrievalData == null) throw new NullPointerException("credentialRetrievalData must not be null");
        if (candidateQueryData == null) throw new NullPointerException("candidateQueryData must not be null");
        if (allowedProviders == null) throw new NullPointerException("providerFilter must not be null");
        mType = type;
        mCredentialRetrievalData = credentialRetrievalData;
        mCandidateQueryData = candidateQueryData;
        mIsSystemProviderRequired = isSystemProviderRequired;
        mAllowedProviders = allowedProviders;
    }

    public String getType() { return mType; }
    public Bundle getCredentialRetrievalData() { return mCredentialRetrievalData; }
    public Bundle getCandidateQueryData() { return mCandidateQueryData; }
    public boolean isSystemProviderRequired() { return mIsSystemProviderRequired; }
    public Set<ComponentName> getAllowedProviders() { return mAllowedProviders; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    @Override public String toString() {
        return "CredentialOption {type=" + mType + ", requestData=" + mCredentialRetrievalData + ", candidateQueryData=" + mCandidateQueryData
            + ", isSystemProviderRequired=" + mIsSystemProviderRequired + ", allowedProviders=" + mAllowedProviders + "}";
    }

    public static final class Builder {
        private final String mType;
        private final Bundle mCredentialRetrievalData;
        private final Bundle mCandidateQueryData;
        private boolean mIsSystemProviderRequired;
        private Set<ComponentName> mAllowedProviders = new HashSet<>();

        public Builder(String type, Bundle credentialRetrievalData, Bundle candidateQueryData) {
            if (type == null || type.isEmpty()) throw new IllegalArgumentException("type must not be empty");
            if (credentialRetrievalData == null) throw new NullPointerException("credentialRetrievalData must not be null");
            if (candidateQueryData == null) throw new NullPointerException("candidateQueryData must not be null");
            mType = type;
            mCredentialRetrievalData = credentialRetrievalData;
            mCandidateQueryData = candidateQueryData;
        }

        public Builder setIsSystemProviderRequired(boolean isSystemProviderRequired) { mIsSystemProviderRequired = isSystemProviderRequired; return this; }

        public Builder addAllowedProvider(ComponentName allowedProvider) {
            if (allowedProvider == null) throw new NullPointerException("allowedProvider must not be null");
            mAllowedProviders.add(allowedProvider);
            return this;
        }

        public Builder setAllowedProviders(Set<ComponentName> allowedProviders) {
            if (allowedProviders == null) throw new NullPointerException("allowedProviders must not be null");
            for (ComponentName c : allowedProviders) if (c == null) throw new NullPointerException("allowedProviders must not contain null");
            mAllowedProviders = new HashSet<>(allowedProviders);
            return this;
        }

        public CredentialOption build() {
            return new CredentialOption(mType, mCredentialRetrievalData, mCandidateQueryData, mIsSystemProviderRequired,
                                        Collections.unmodifiableSet(new HashSet<>(mAllowedProviders)));
        }
    }
}
