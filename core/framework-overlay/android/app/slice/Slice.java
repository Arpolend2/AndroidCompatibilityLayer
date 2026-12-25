// Overlay of core/framework/gen-src/android/app/slice/Slice.java (tools/build-framework.sh): the original's is a
// signature, whose builder dropped every item, hint, spec and URI it was given, so each slice built came out empty.
// Android 14's credential providers -- androidx.credentials.provider and Google Play services' copy of it -- write each
// entry of a credential list into a slice and read it back on the other side (CredentialEntry, Action, RemoteEntry of
// android.service.credentials); an empty one is an entry with nothing in it. Kept here as Android keeps it.
package android.app.slice;

import android.app.PendingIntent;
import android.app.RemoteInput;
import android.graphics.drawable.Icon;
import android.net.Uri;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

public final class Slice implements Parcelable {
    public static final Parcelable.Creator<Slice> CREATOR = megler.Parcels.kept(Slice.class);

    public static final String EXTRA_RANGE_VALUE = "android.app.slice.extra.RANGE_VALUE";
    public static final String EXTRA_TOGGLE_STATE = "android.app.slice.extra.TOGGLE_STATE";
    public static final String HINT_ACTIONS = "actions";
    public static final String HINT_CALLER_NEEDED = "caller_needed";
    public static final String HINT_ERROR = "error";
    public static final String HINT_HORIZONTAL = "horizontal";
    public static final String HINT_KEYWORDS = "keywords";
    public static final String HINT_LARGE = "large";
    public static final String HINT_LAST_UPDATED = "last_updated";
    public static final String HINT_LIST = "list";
    public static final String HINT_LIST_ITEM = "list_item";
    public static final String HINT_NO_TINT = "no_tint";
    public static final String HINT_PARTIAL = "partial";
    public static final String HINT_PERMISSION_REQUEST = "permission_request";
    public static final String HINT_SEE_MORE = "see_more";
    public static final String HINT_SELECTED = "selected";
    public static final String HINT_SHORTCUT = "shortcut";
    public static final String HINT_SUMMARY = "summary";
    public static final String HINT_TITLE = "title";
    public static final String HINT_TOGGLE = "toggle";
    public static final String HINT_TTL = "ttl";
    public static final String SUBTYPE_COLOR = "color";
    public static final String SUBTYPE_CONTENT_DESCRIPTION = "content_description";
    public static final String SUBTYPE_LAYOUT_DIRECTION = "layout_direction";
    public static final String SUBTYPE_MAX = "max";
    public static final String SUBTYPE_MESSAGE = "message";
    public static final String SUBTYPE_MILLIS = "millis";
    public static final String SUBTYPE_PRIORITY = "priority";
    public static final String SUBTYPE_RANGE = "range";
    public static final String SUBTYPE_SOURCE = "source";
    public static final String SUBTYPE_TOGGLE = "toggle";
    public static final String SUBTYPE_VALUE = "value";

    private final SliceItem[] mItems;
    private final String[] mHints;
    private final SliceSpec mSpec;
    private final Uri mUri;

    Slice(ArrayList<SliceItem> items, String[] hints, Uri uri, SliceSpec spec) {
        mHints = hints;
        mItems = items.toArray(new SliceItem[0]);
        mUri = uri;
        mSpec = spec;
    }

    /* (Megler's Parcel keeps the object written, as for the framework's other such classes: megler.Parcels.) */
    protected Slice(Parcel in) {
        Slice kept = CREATOR.createFromParcel(in);
        mItems = kept != null ? kept.mItems : new SliceItem[0];
        mHints = kept != null ? kept.mHints : new String[0];
        mSpec = kept != null ? kept.mSpec : null;
        mUri = kept != null ? kept.mUri : null;
    }

    public SliceSpec getSpec() { return mSpec; }
    public Uri getUri() { return mUri; }
    public List<SliceItem> getItems() { return Arrays.asList(mItems); }
    public List<String> getHints() { return Arrays.asList(mHints); }
    public boolean isCallerNeeded() { return hasHint(HINT_CALLER_NEEDED); }

    public boolean hasHint(String hint) {
        for (String h : mHints) if (h != null && h.equals(hint)) return true;
        return false;
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) { megler.Parcels.write(dest, this); }

    @Override public String toString() {
        return "Slice{" + mUri + " " + mSpec + " " + Arrays.toString(mHints) + " " + Arrays.toString(mItems) + "}";
    }

    public static class Builder {
        private final Uri mUri;
        private final ArrayList<SliceItem> mItems = new ArrayList<>();
        private final ArrayList<String> mHints = new ArrayList<>();
        private SliceSpec mSpec;

        public Builder(Uri uri, SliceSpec spec) {
            mUri = uri;
            mSpec = spec;
        }

        /** A sub-slice's builder: as Android's, its URI is the parent's with "_gen" and the parent's item count after it. */
        public Builder(Slice.Builder parent) {
            Uri base = parent.mUri != null ? parent.mUri : Uri.EMPTY;
            mUri = base.buildUpon().appendPath("_gen").appendPath(String.valueOf(parent.mItems.size())).build();
        }

        public Builder setCallerNeeded(boolean callerNeeded) {
            if (callerNeeded) {
                if (!mHints.contains(HINT_CALLER_NEEDED)) mHints.add(HINT_CALLER_NEEDED);
            } else {
                mHints.remove(HINT_CALLER_NEEDED);
            }
            return this;
        }

        public Builder addHints(List<String> hints) {
            if (hints != null) mHints.addAll(hints);
            return this;
        }

        public Builder addSubSlice(Slice slice, String subType) {
            if (slice == null) throw new NullPointerException("Slice must not be null");
            mItems.add(new SliceItem(slice, SliceItem.FORMAT_SLICE, subType, slice.getHints()));
            return this;
        }

        public Builder addAction(PendingIntent action, Slice s, String subType) {
            if (action == null) throw new NullPointerException("Action must not be null");
            if (s == null) throw new NullPointerException("Slice must not be null");
            mItems.add(new SliceItem(action, s, SliceItem.FORMAT_ACTION, subType, s.getHints().toArray(new String[0])));
            return this;
        }

        public Builder addText(CharSequence text, String subType, List<String> hints) {
            mItems.add(new SliceItem(text, SliceItem.FORMAT_TEXT, subType, hints));
            return this;
        }

        public Builder addIcon(Icon icon, String subType, List<String> hints) {
            if (icon == null) throw new NullPointerException("Icon must not be null");
            mItems.add(new SliceItem(icon, SliceItem.FORMAT_IMAGE, subType, hints));
            return this;
        }

        public Builder addRemoteInput(RemoteInput remoteInput, String subType, List<String> hints) {
            if (remoteInput == null) throw new NullPointerException("RemoteInput must not be null");
            mItems.add(new SliceItem(remoteInput, SliceItem.FORMAT_REMOTE_INPUT, subType, hints));
            return this;
        }

        public Builder addInt(int value, String subType, List<String> hints) {
            mItems.add(new SliceItem(Integer.valueOf(value), SliceItem.FORMAT_INT, subType, hints));
            return this;
        }

        public Builder addLong(long value, String subType, List<String> hints) {
            mItems.add(new SliceItem(Long.valueOf(value), SliceItem.FORMAT_LONG, subType, hints));
            return this;
        }

        public Builder addBundle(Bundle bundle, String subType, List<String> hints) {
            if (bundle == null) throw new NullPointerException("Bundle must not be null");
            mItems.add(new SliceItem(bundle, SliceItem.FORMAT_BUNDLE, subType, hints));
            return this;
        }

        public Slice build() {
            return new Slice(mItems, mHints.toArray(new String[0]), mUri, mSpec);
        }
    }
}
