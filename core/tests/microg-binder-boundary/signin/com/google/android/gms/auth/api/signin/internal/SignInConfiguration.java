package com.google.android.gms.auth.api.signin.internal;

import android.os.Parcel;
import android.os.Parcelable;

/** Minimal SafeParcelable fixture for the public sign-in activity contract. */
public final class SignInConfiguration implements Parcelable {
    private final String packageName;

    public SignInConfiguration(String packageName) { this.packageName = packageName; }
    public String getPackageName() { return packageName; }
    @Override public int describeContents() { return 0; }

    @Override public void writeToParcel(Parcel parcel, int flags) {
        parcel.writeInt(0xffff4f45);
        parcel.writeInt(0);
        parcel.writeInt(0xffff0002);
        parcel.writeInt(0);
        parcel.writeString(packageName);
        int end = parcel.dataPosition();
        parcel.setDataPosition(4);
        parcel.writeInt(end - 8);
        parcel.setDataPosition(12);
        parcel.writeInt(end - 16);
        parcel.setDataPosition(end);
    }

    public static final Creator<SignInConfiguration> CREATOR = new Creator<SignInConfiguration>() {
        @Override public SignInConfiguration createFromParcel(Parcel parcel) {
            if (parcel.readInt() != 0xffff4f45 || parcel.readInt() != parcel.dataAvail() ||
                    parcel.readInt() != 0xffff0002 || parcel.readInt() != parcel.dataAvail())
                throw new IllegalArgumentException("Invalid fixture configuration");
            return new SignInConfiguration(parcel.readString());
        }
        @Override public SignInConfiguration[] newArray(int size) { return new SignInConfiguration[size]; }
    };
}
