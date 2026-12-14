// Overlay of core/framework/gen-src/android/content/Entity.java, the generated stub (tools/build-framework.sh).
// It differs in everything: the stub kept neither its values nor its sub-values (getEntityValues null, addSubValue doing
// nothing). Now Android's: a row's values and the named values of its sub-rows (a raw contact and its data rows,
// ContactsContract.RawContacts.newEntityIterator).
package android.content;

import android.net.Uri;
import java.util.ArrayList;

public final class Entity {
    private final ContentValues mValues;
    private final ArrayList<NamedContentValues> mSubValues;

    public Entity(ContentValues values) {
        mValues = values;
        mSubValues = new ArrayList<NamedContentValues>();
    }
    public ContentValues getEntityValues() { return mValues; }
    public ArrayList<NamedContentValues> getSubValues() { return mSubValues; }
    public void addSubValue(Uri uri, ContentValues values) { mSubValues.add(new Entity.NamedContentValues(uri, values)); }

    public static class NamedContentValues {
        public final Uri uri;
        public final ContentValues values;
        public NamedContentValues(Uri uri, ContentValues values) {
            this.uri = uri;
            this.values = values;
        }
    }

    @Override public String toString() {
        final StringBuilder sb = new StringBuilder();
        sb.append("Entity: ").append(getEntityValues());
        for (Entity.NamedContentValues namedValue : getSubValues()) {
            sb.append("\n  ").append(namedValue.uri);
            sb.append("\n  -> ").append(namedValue.values);
        }
        return sb.toString();
    }
}
