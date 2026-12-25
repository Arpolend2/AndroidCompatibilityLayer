// Overlay of core/framework/gen-src/android/service/credentials/Action.java (tools/build-framework.sh): the original's is a
// signature, whose constructor dropped the slice it was given, so an action of a credential list ("Manage passwords", an account's sign-in to unlock its entries)
// held nothing. Kept here as Android 14 keeps it.
package android.service.credentials;

import android.app.slice.Slice;
import android.os.Parcel;
import android.os.Parcelable;

public final class Action implements Parcelable {
    public static final Parcelable.Creator<Action> CREATOR = megler.Parcels.kept(Action.class);

    private final Slice mSlice;

    public Action(Slice slice) { mSlice = BeginGetCredentialResponse.nonNull(slice, "slice"); }

    public Slice getSlice() { return mSlice; }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }
}
