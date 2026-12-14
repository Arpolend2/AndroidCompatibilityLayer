package com.google.android.gms.auth.api.signin;

import android.os.Parcel;
import android.os.Parcelable;

public final class GoogleSignInAccount implements Parcelable {
    public final int fixtureId;
    public GoogleSignInAccount(int fixtureId) { this.fixtureId = fixtureId; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel parcel, int flags) {
        parcel.writeInt(0xffff4f45);
        parcel.writeInt(8);
        parcel.writeInt(0x00040001);
        parcel.writeInt(fixtureId);
    }
    public static final Creator<GoogleSignInAccount> CREATOR = new Creator<GoogleSignInAccount>() {
        @Override public GoogleSignInAccount createFromParcel(Parcel parcel) {
            if (parcel.readInt() != 0xffff4f45 || parcel.readInt() != 8 || parcel.readInt() != 0x00040001)
                throw new IllegalArgumentException("Invalid fixture account");
            return new GoogleSignInAccount(parcel.readInt());
        }
        @Override public GoogleSignInAccount[] newArray(int size) { return new GoogleSignInAccount[size]; }
    };
}
