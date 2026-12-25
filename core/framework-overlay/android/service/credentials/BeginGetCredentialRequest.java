// Overlay of core/framework/gen-src/android/service/credentials/BeginGetCredentialRequest.java (tools/build-framework.sh):
// the original's builder kept the options and the calling app, but its options (BeginGetCredentialOption) and calling app
// (CallingAppInfo) were signatures that dropped what they held. Written out whole here as Android 14's, with the builder's
// checks: an option list of at least one, no null among them.
package android.service.credentials;

import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.List;

public final class BeginGetCredentialRequest implements Parcelable {
    public static final Parcelable.Creator<BeginGetCredentialRequest> CREATOR = megler.Parcels.kept(BeginGetCredentialRequest.class);

    private final CallingAppInfo mCallingAppInfo;
    private final List<BeginGetCredentialOption> mBeginGetCredentialOptions;

    private BeginGetCredentialRequest(CallingAppInfo callingAppInfo, List<BeginGetCredentialOption> options) {
        mCallingAppInfo = callingAppInfo;
        mBeginGetCredentialOptions = options;
    }

    public CallingAppInfo getCallingAppInfo() { return mCallingAppInfo; }
    public List<BeginGetCredentialOption> getBeginGetCredentialOptions() { return mBeginGetCredentialOptions; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    public static final class Builder {
        private CallingAppInfo mCallingAppInfo;
        private List<BeginGetCredentialOption> mBeginGetCredentialOptions = new ArrayList<>();

        public Builder() {}

        public Builder setCallingAppInfo(CallingAppInfo callingAppInfo) {
            mCallingAppInfo = callingAppInfo;
            return this;
        }

        public Builder setBeginGetCredentialOptions(List<BeginGetCredentialOption> options) {
            if (options == null) throw new NullPointerException("beginGetCredentialOptions must not be null");
            for (BeginGetCredentialOption o : options) if (o == null) throw new NullPointerException("beginGetCredentialOptions must not have null elements");
            mBeginGetCredentialOptions = options;
            return this;
        }

        public Builder addBeginGetCredentialOption(BeginGetCredentialOption option) {
            if (option == null) throw new NullPointerException("beginGetCredentialOption must not be null");
            mBeginGetCredentialOptions.add(option);
            return this;
        }

        public BeginGetCredentialRequest build() {
            if (mBeginGetCredentialOptions.isEmpty()) throw new IllegalArgumentException("beginGetCredentialOptions must not be empty");
            return new BeginGetCredentialRequest(mCallingAppInfo, mBeginGetCredentialOptions);
        }
    }
}
