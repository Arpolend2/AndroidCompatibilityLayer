// Overlay of core/framework/gen-src/android/app/slice/SliceItem.java (tools/build-framework.sh): the original's is a
// signature, whose constructors dropped what they were given, so every item of a slice said no format, no text, no
// action and no hints. A slice is how Android 14's credential providers describe each entry of a credential list (its
// title, its account, its PendingIntent, its last use); here they are kept as Android keeps them: one object of the
// format's kind (an action's a PendingIntent with its slice), the subtype and the hints.
package android.app.slice;

import android.app.PendingIntent;
import android.app.RemoteInput;
import android.graphics.drawable.Icon;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;
import android.util.Pair;
import android.widget.RemoteViews;

import java.util.Arrays;
import java.util.List;

public final class SliceItem implements Parcelable {
    public static final Parcelable.Creator<SliceItem> CREATOR = megler.Parcels.kept(SliceItem.class);

    public static final String FORMAT_ACTION = "action";
    public static final String FORMAT_BUNDLE = "bundle";
    public static final String FORMAT_IMAGE = "image";
    public static final String FORMAT_INT = "int";
    public static final String FORMAT_LONG = "long";
    public static final String FORMAT_REMOTE_INPUT = "input";
    public static final String FORMAT_SLICE = "slice";
    public static final String FORMAT_TEXT = "text";

    protected String[] mHints;
    private final String mFormat;
    private final String mSubType;
    private final Object mObj;

    public SliceItem(Object obj, String format, String subType, List<String> hints) {
        this(obj, format, subType, hints == null ? new String[0] : hints.toArray(new String[0]));
    }

    public SliceItem(Object obj, String format, String subType, String[] hints) {
        mHints = hints == null ? new String[0] : hints;
        mFormat = format;
        mSubType = subType;
        mObj = obj;
    }

    public SliceItem(PendingIntent intent, Slice slice, String format, String subType, String[] hints) {
        this(new Pair<Object, Slice>(intent, slice), format, subType, hints);
    }

    /* (Megler's Parcel keeps the object written, as for the framework's other such classes: megler.Parcels.) */
    public SliceItem(Parcel source) {
        SliceItem kept = CREATOR.createFromParcel(source);
        mHints = kept != null ? kept.mHints : new String[0];
        mFormat = kept != null ? kept.mFormat : null;
        mSubType = kept != null ? kept.mSubType : null;
        mObj = kept != null ? kept.mObj : null;
    }

    public List<String> getHints() { return Arrays.asList(mHints); }
    public String getFormat() { return mFormat; }
    public String getSubType() { return mSubType; }

    public CharSequence getText() { return (CharSequence) mObj; }
    public Bundle getBundle() { return (Bundle) mObj; }
    public Icon getIcon() { return (Icon) mObj; }
    public RemoteInput getRemoteInput() { return (RemoteInput) mObj; }
    public int getInt() { return (Integer) mObj; }
    public long getLong() { return (Long) mObj; }
    public RemoteViews getRemoteView() { return (RemoteViews) mObj; }

    @SuppressWarnings("unchecked")
    public PendingIntent getAction() {
        Object first = ((Pair<Object, Slice>) mObj).first;
        return first instanceof PendingIntent ? (PendingIntent) first : null;
    }

    @SuppressWarnings("unchecked")
    public Slice getSlice() {
        if (FORMAT_ACTION.equals(mFormat)) return ((Pair<Object, Slice>) mObj).second;
        return (Slice) mObj;
    }

    public boolean hasHint(String hint) {
        for (String h : mHints) if (h != null && h.equals(hint)) return true;
        return false;
    }

    public boolean hasHints(String[] hints) {
        if (hints == null) return true;
        for (String h : hints) if (h != null && !h.isEmpty() && !hasHint(h)) return false;
        return true;
    }

    public boolean hasAnyHints(String[] hints) {
        if (hints == null) return false;
        for (String h : hints) if (hasHint(h)) return true;
        return false;
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    @Override public String toString() {
        return "SliceItem{" + mFormat + (mSubType != null ? "/" + mSubType : "") + " " + Arrays.toString(mHints) + "}";
    }
}
