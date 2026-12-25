// Overlay of core/framework/gen-src/android/service/credentials/CreateEntry.java (tools/build-framework.sh): the original's is a
// signature, whose constructor dropped the slice it was given, so an entry of a list of places to save a credential in
// held nothing. Kept here as Android 14 keeps it.
package android.service.credentials;

import android.app.slice.Slice;
import android.os.Parcel;
import android.os.Parcelable;

public final class CreateEntry implements Parcelable {
    public static final Parcelable.Creator<CreateEntry> CREATOR = megler.Parcels.kept(CreateEntry.class);

    private final Slice mSlice;

    public CreateEntry(Slice slice) { mSlice = BeginGetCredentialResponse.nonNull(slice, "slice"); }

    public Slice getSlice() { return mSlice; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }
}
