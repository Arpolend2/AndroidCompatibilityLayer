package android.view;
public abstract class AbsSavedState implements android.os.Parcelable {
    public static final AbsSavedState EMPTY_STATE = new AbsSavedState() {};
    private final android.os.Parcelable mSuperState;
    private AbsSavedState() { mSuperState = null; }
    protected AbsSavedState(android.os.Parcelable superState) {
        if (superState == null) throw new IllegalArgumentException("superState must not be null");
        mSuperState = superState != EMPTY_STATE ? superState : null;
    }
    protected AbsSavedState(android.os.Parcel source) { this(source, null); }
    protected AbsSavedState(android.os.Parcel source, ClassLoader loader) { android.os.Parcelable s = source.readParcelable(loader); mSuperState = s != null ? s : EMPTY_STATE; }
    public final android.os.Parcelable getSuperState() { return mSuperState; }
    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel dest, int flags) {
        dest.writeParcelable(mSuperState == EMPTY_STATE ? null : mSuperState, flags);
    }
    public static final android.os.Parcelable.Creator<AbsSavedState> CREATOR =
            new android.os.Parcelable.ClassLoaderCreator<AbsSavedState>() {
        public AbsSavedState createFromParcel(android.os.Parcel in) { return createFromParcel(in, null); }
        public AbsSavedState createFromParcel(android.os.Parcel in, ClassLoader loader) {
            if (in.readParcelable(loader) != null) throw new IllegalStateException("superState must be null");
            return EMPTY_STATE;
        }
        public AbsSavedState[] newArray(int n) { return new AbsSavedState[n]; }
    };
}
