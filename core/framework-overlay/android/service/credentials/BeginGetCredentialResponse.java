// Overlay of core/framework/gen-src/android/service/credentials/BeginGetCredentialResponse.java (tools/build-framework.sh):
// the original's builder dropped every entry added one at a time (addCredentialEntry, addAction, addAuthenticationAction),
// which is how Google Play services' credential provider fills its answer: the accounts and passwords it found came back
// as an empty list. Written out whole here as Android 14's.
package android.service.credentials;

import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.List;

public final class BeginGetCredentialResponse implements Parcelable {
    public static final Parcelable.Creator<BeginGetCredentialResponse> CREATOR = megler.Parcels.kept(BeginGetCredentialResponse.class);

    private final List<CredentialEntry> mCredentialEntries;
    private final List<Action> mAuthenticationEntries;
    private final List<Action> mActions;
    private final RemoteEntry mRemoteCredentialEntry;

    /** An empty answer: no credential, no action. */
    public BeginGetCredentialResponse() {
        this(new ArrayList<CredentialEntry>(), new ArrayList<Action>(), new ArrayList<Action>(), null);
    }

    private BeginGetCredentialResponse(List<CredentialEntry> credentialEntries, List<Action> authenticationEntries, List<Action> actions,
            RemoteEntry remoteCredentialEntry) {
        mCredentialEntries = new ArrayList<>(credentialEntries);
        mAuthenticationEntries = new ArrayList<>(authenticationEntries);
        mActions = new ArrayList<>(actions);
        mRemoteCredentialEntry = remoteCredentialEntry;
    }

    public List<CredentialEntry> getCredentialEntries() { return mCredentialEntries; }
    public List<Action> getAuthenticationActions() { return mAuthenticationEntries; }
    public List<Action> getActions() { return mActions; }
    public RemoteEntry getRemoteCredentialEntry() { return mRemoteCredentialEntry; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    public static final class Builder {
        private List<CredentialEntry> mCredentialEntries = new ArrayList<>();
        private List<Action> mAuthenticationEntries = new ArrayList<>();
        private List<Action> mActions = new ArrayList<>();
        private RemoteEntry mRemoteCredentialEntry;

        public Builder() {}

        public Builder setRemoteCredentialEntry(RemoteEntry remoteCredentialEntry) {
            mRemoteCredentialEntry = remoteCredentialEntry;
            return this;
        }

        public Builder addAuthenticationAction(Action authenticationAction) {
            mAuthenticationEntries.add(nonNull(authenticationAction, "authenticationAction"));
            return this;
        }

        public Builder setAuthenticationActions(List<Action> authenticationActions) {
            mAuthenticationEntries = noNulls(authenticationActions, "authenticationActions");
            return this;
        }

        public Builder addCredentialEntry(CredentialEntry credentialEntry) {
            mCredentialEntries.add(nonNull(credentialEntry, "credentialEntry"));
            return this;
        }

        public Builder setCredentialEntries(List<CredentialEntry> credentialEntries) {
            mCredentialEntries = noNulls(credentialEntries, "credentialEntries");
            return this;
        }

        public Builder addAction(Action action) {
            mActions.add(nonNull(action, "action"));
            return this;
        }

        public Builder setActions(List<Action> actions) {
            mActions = noNulls(actions, "actions");
            return this;
        }

        public BeginGetCredentialResponse build() {
            return new BeginGetCredentialResponse(mCredentialEntries, mAuthenticationEntries, mActions, mRemoteCredentialEntry);
        }
    }

    static <T> T nonNull(T o, String what) {
        if (o == null) throw new NullPointerException(what + " must not be null");
        return o;
    }

    static <T> List<T> noNulls(List<T> list, String what) {
        if (list == null) throw new NullPointerException(what + " must not be null");
        for (T o : list) if (o == null) throw new NullPointerException(what + " must not have null elements");
        return new ArrayList<>(list);
    }
}
