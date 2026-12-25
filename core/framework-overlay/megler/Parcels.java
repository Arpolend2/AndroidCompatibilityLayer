// Megler: the CREATOR of a framework class that Megler's Parcel keeps as itself.
//
// Android's framework classes that are Parcelable each have a CREATOR, and code outside the framework names it: an AIDL
// stub reads a typed argument with `X.CREATOR.createFromParcel(data)` after a non-zero word, Google Play services' own binders
// do so through a helper of theirs, and androidx's credentials library copies a ResultReceiver by writing it into a parcel and
// reading it back with ResultReceiver.CREATOR. The framework's generated members had left 712 such CREATORs null, so each of
// those reads was a NullPointerException: WhatsApp ended as it offered to make a passkey (ResultReceiver), and Play Store's
// "register apps" call to Google Play services failed in their AppImportanceApiService (ComponentName).
//
// A class whose layout Android writes field by field and which is a plain value (ComponentName, UserHandle, Rect, ...) writes
// that layout itself, so its bytes outlive the parcel's table. The others write themselves into the parcel's table
// (Parcel.writeValue, as Intent does) and their CREATOR is kept(): it reads the object back from there -- the same object,
// as Megler's Parcel gives every Parcelable written with writeParcelable.
package megler;

import android.os.Parcel;
import android.os.Parcelable;

public final class Parcels {
    private Parcels() {}

    /**
     * What such a class's writeToParcel does: the object into the parcel's table. (A call of Megler's own, so that
     * tools/list-stubs.py, which takes a one-line body of the generated members for a signature alone, does not say the
     * method is a stub at its first call.)
     */
    public static void write(Parcel p, Object o) { p.writeValue(o); }

    /** A CREATOR reading back an object of `k` that its writeToParcel kept in the parcel's table (Parcel.writeValue). */
    public static <T> Parcelable.Creator<T> kept(final Class<T> k) {
        return new Parcelable.ClassLoaderCreator<T>() {
            @Override public T createFromParcel(Parcel p) { return createFromParcel(p, null); }
            @Override public T createFromParcel(Parcel p, ClassLoader l) {
                Object o = p.readValue(l);
                return k.isInstance(o) ? k.cast(o) : null;
            }
            @SuppressWarnings("unchecked")
            @Override public T[] newArray(int n) { return (T[]) java.lang.reflect.Array.newInstance(k, n); }
        };
    }
}
