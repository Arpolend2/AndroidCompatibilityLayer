// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's hidden
// ParceledListSlice: a list of Parcelables as the package service hands one over (IPackageManager's getInstalledPackages,
// queryIntentActivities...), which the caller reads with getList. megler.PlatformInterfaces makes one of the package manager's
// list where the interface returns one. An app of the platform's own (Android's Settings) reads it so too (getList,
// emptyList), on Android 9's class before; this one comes first now.
package android.content.pm;

import android.os.Parcel;
import android.os.Parcelable;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/** A list of Parcelables handed over by a service. */
public class ParceledListSlice<T extends Parcelable> implements Parcelable {
    private final List<T> mList;
    private int mInlineCountLimit = Integer.MAX_VALUE;

    public ParceledListSlice(List<T> list) {
        mList = list;
    }

    public static <T extends Parcelable> ParceledListSlice<T> emptyList() {
        return new ParceledListSlice<T>(Collections.<T>emptyList());
    }

    public List<T> getList() {
        return mList;
    }

    /** How many items go in the parcel itself (Android sends the rest over a binder of their own; here all go in it). */
    public void setInlineCountLimit(int maxCount) {
        mInlineCountLimit = maxCount;
    }

    @Override public int describeContents() {
        int contents = 0;
        for (T t : mList) contents |= t.describeContents();
        return contents;
    }

    @Override public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(mList.size());
        for (T t : mList) dest.writeParcelable(t, flags);
    }

    @SuppressWarnings({ "rawtypes", "unchecked" })
    public static final Parcelable.ClassLoaderCreator<ParceledListSlice> CREATOR = new Parcelable.ClassLoaderCreator<ParceledListSlice>() {
        @Override public ParceledListSlice createFromParcel(Parcel in) {
            return createFromParcel(in, null);
        }
        @Override public ParceledListSlice createFromParcel(Parcel in, ClassLoader loader) {
            int n = in.readInt();
            ArrayList list = new ArrayList(n);
            for (int i = 0; i < n; i++) list.add(in.readParcelable(loader));
            return new ParceledListSlice(list);
        }
        @Override public ParceledListSlice[] newArray(int size) {
            return new ParceledListSlice[size];
        }
    };
}
