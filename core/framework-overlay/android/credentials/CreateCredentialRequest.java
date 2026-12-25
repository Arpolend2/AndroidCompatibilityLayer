// Overlay of core/framework/gen-src/android/credentials/CreateCredentialRequest.java (tools/build-framework.sh): the
// original's is a signature, whose builder dropped the type and the two bundles it was given: a site's or an app's request
// to make a passkey (the WebView's CredManHelper, AndroidX) reached the Credential Manager empty. Kept here as Android 14
// keeps it.
package android.credentials;

import android.content.ComponentName;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

import java.util.Collections;
import java.util.HashSet;
import java.util.Set;

public final class CreateCredentialRequest implements Parcelable {
    public static final Parcelable.Creator<CreateCredentialRequest> CREATOR = megler.Parcels.kept(CreateCredentialRequest.class);

    private final String mType;
    private final Bundle mCredentialData;
    private final Bundle mCandidateQueryData;
    private final boolean mIsSystemProviderRequired;
    private final boolean mAlwaysSendAppInfoToProvider;
    private final String mOrigin;
    private final Set<ComponentName> mAllowedProviders;

    private CreateCredentialRequest(Builder b) {
        mType = b.mType;
        mCredentialData = b.mCredentialData;
        mCandidateQueryData = b.mCandidateQueryData;
        mIsSystemProviderRequired = b.mIsSystemProviderRequired;
        mAlwaysSendAppInfoToProvider = b.mAlwaysSendAppInfoToProvider;
        mOrigin = b.mOrigin;
        mAllowedProviders = Collections.unmodifiableSet(new HashSet<>(b.mAllowedProviders));
    }

    public String getType() { return mType; }
    public Bundle getCredentialData() { return mCredentialData; }
    public Bundle getCandidateQueryData() { return mCandidateQueryData; }
    public boolean isSystemProviderRequired() { return mIsSystemProviderRequired; }
    public boolean alwaysSendAppInfoToProvider() { return mAlwaysSendAppInfoToProvider; }
    public String getOrigin() { return mOrigin; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    @Override public String toString() {
        return "CreateCredentialRequest {type=" + mType + ", isSystemProviderRequired=" + mIsSystemProviderRequired
            + ", alwaysSendAppInfoToProvider=" + mAlwaysSendAppInfoToProvider + ", origin=" + mOrigin + "}";
    }

    public static final class Builder {
        private final String mType;
        private final Bundle mCredentialData;
        private final Bundle mCandidateQueryData;
        private boolean mIsSystemProviderRequired;
        private boolean mAlwaysSendAppInfoToProvider = true;
        private String mOrigin;
        private Set<ComponentName> mAllowedProviders = new HashSet<>();

        public Builder(String type, Bundle credentialData, Bundle candidateQueryData) {
            if (type == null || type.isEmpty()) throw new IllegalArgumentException("type must not be null or empty");
            if (credentialData == null) throw new NullPointerException("credentialData must not be null");
            if (candidateQueryData == null) throw new NullPointerException("candidateQueryData must not be null");
            mType = type;
            mCredentialData = credentialData;
            mCandidateQueryData = candidateQueryData;
        }

        public Builder setAlwaysSendAppInfoToProvider(boolean value) { mAlwaysSendAppInfoToProvider = value; return this; }
        public Builder setIsSystemProviderRequired(boolean value) { mIsSystemProviderRequired = value; return this; }
        public Builder setOrigin(String origin) { mOrigin = origin; return this; }

        public CreateCredentialRequest build() { return new CreateCredentialRequest(this); }
    }
}
