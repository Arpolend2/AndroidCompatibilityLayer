package megler;

import android.app.Activity;
import java.util.ArrayList;

final class ViewRoot {
    static final ArrayList<String> events = new ArrayList<>();
    private static long next;
    static final class FragmentFrame {}
    static FragmentFrame beforeFragmentNavigation(Activity owner) { return new FragmentFrame(); }
    static long afterFragmentNavigation(Activity owner, FragmentFrame frame, boolean forward) {
        if (!forward) { events.add("reset"); return 0; }
        events.add(frame == null ? "missing" : "push");
        return ++next;
    }
    static void afterFragmentPop(Activity owner, long token) { events.add("pop:" + token); }
}
