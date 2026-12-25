// Overlay of core/framework/gen-src/android/service/credentials/BeginCreateCredentialResponse.java (tools/build-framework.sh):
// the original's builder dropped the entries added one at a time (addCreateEntry): a provider's places to save a password
// or passkey came back as none. Written out whole here as Android 14's.
package android.service.credentials;

import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.List;

public final class BeginCreateCredentialResponse implements Parcelable {
    public static final Parcelable.Creator<BeginCreateCredentialResponse> CREATOR = megler.Parcels.kept(BeginCreateCredentialResponse.class);

    private final List<CreateEntry> mCreateEntries;
    private final RemoteEntry mRemoteCreateEntry;

    /** An empty answer: nowhere to save. */
    public BeginCreateCredentialResponse() { this(new ArrayList<CreateEntry>(), null); }

    private BeginCreateCredentialResponse(List<CreateEntry> createEntries, RemoteEntry remoteCreateEntry) {
        mCreateEntries = new ArrayList<>(createEntries);
        mRemoteCreateEntry = remoteCreateEntry;
    }

    public List<CreateEntry> getCreateEntries() { return mCreateEntries; }
    public RemoteEntry getRemoteCreateEntry() { return mRemoteCreateEntry; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    public static final class Builder {
        private List<CreateEntry> mCreateEntries = new ArrayList<>();
        private RemoteEntry mRemoteCreateEntry;

        public Builder() {}

        public Builder setCreateEntries(List<CreateEntry> createEntries) {
            mCreateEntries = BeginGetCredentialResponse.noNulls(createEntries, "createEntries");
            return this;
        }

        public Builder addCreateEntry(CreateEntry createEntry) {
            mCreateEntries.add(BeginGetCredentialResponse.nonNull(createEntry, "createEntry"));
            return this;
        }

        public Builder setRemoteCreateEntry(RemoteEntry remoteCreateEntry) {
            mRemoteCreateEntry = remoteCreateEntry;
            return this;
        }

        public BeginCreateCredentialResponse build() { return new BeginCreateCredentialResponse(mCreateEntries, mRemoteCreateEntry); }
    }
}
