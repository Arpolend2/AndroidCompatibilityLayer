package android.widget;

import android.os.Parcel;
import android.os.Parcelable;
import android.preference.Preference;
import android.view.AbsSavedState;
import android.view.View;

public final class SavedStateParcelTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static <T extends Parcelable> T restore(T value, Parcelable.Creator<T> creator) {
        Parcel p = Parcel.obtain();
        try {
            value.writeToParcel(p, 0);
            p.writeInt(71);
            p.setDataPosition(0);
            T restored = creator.createFromParcel(p);
            check(p.readInt() == 71, "restore did not consume exactly the saved fields");
            return restored;
        } finally {
            p.recycle();
        }
    }

    public static void main(String[] args) {
        AbsSavedState empty = AbsSavedState.EMPTY_STATE;
        check(restore(empty, AbsSavedState.CREATOR) == empty, "empty state identity was lost");
        View.BaseSavedState parent = restore(new View.BaseSavedState(empty), View.BaseSavedState.CREATOR);
        check(parent.getSuperState() == empty, "missing empty parent");
        check(restore(parent, View.BaseSavedState.CREATOR).getSuperState() == empty, "empty parent changed on second save");
        Preference.BaseSavedState pref = restore(new Preference.BaseSavedState(parent), Preference.BaseSavedState.CREATOR);
        check(pref.getSuperState() instanceof View.BaseSavedState, "preference lost its parent state");

        TextView.SavedState saved = new TextView.SavedState(parent);
        saved.text = "saved text";
        saved.selStart = 2;
        saved.selEnd = 8;
        TextView.SavedState restored = restore(saved, TextView.SavedState.CREATOR);
        check(restored != saved && "saved text".contentEquals(restored.text)
                && restored.selStart == 2 && restored.selEnd == 8
                && restored.getSuperState() instanceof View.BaseSavedState, "text, selection or parent state was lost");
        saved = new TextView.SavedState(empty);
        saved.selStart = saved.selEnd = -1;
        restored = restore(saved, TextView.SavedState.CREATOR);
        check(restored.text == null && restored.selStart == -1 && restored.selEnd == -1, "null text or unset selection was lost");

        Parcel bad = Parcel.obtain();
        try {
            bad.writeParcelable(parent, 0);
            bad.setDataPosition(0);
            try {
                AbsSavedState.CREATOR.createFromParcel(bad);
                throw new AssertionError("an abstract saved state accepted a non-empty parent");
            } catch (IllegalStateException expected) {
                check("superState must be null".equals(expected.getMessage()), "unexpected parcel error");
            }
        } finally {
            bad.recycle();
        }
    }
}
