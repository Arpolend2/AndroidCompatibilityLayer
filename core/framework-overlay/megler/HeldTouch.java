package megler;

import android.view.MotionEvent;
import android.view.View;

/*
 * Where a finger is held on the screen now (ViewRoot.dispatchTouch): a menu an app asks for while it is -- a long press
 * that shows a PopupMenu, openContextMenu or a Compose DropdownMenu from its own listener -- opens at the finger, as
 * Aurora's menus do, rather than at the anchor as a whole. Taken once: a later menu without a new touch is anchored as
 * the app says.
 */
public final class HeldTouch {
    private static boolean sHeld, sReleased, sNativeReleased;
    /* The point of the touch now going on was taken: its release opens no other menu at it. */
    private static boolean sTaken;
    private static float sX, sY;
    private static long sReleasedAt;

    private HeldTouch() {}

    /** A touch in screen coordinates. */
    public static void update(MotionEvent e) {
        sNativeReleased = false;
        int action = e.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) sTaken = false;
        if (action == MotionEvent.ACTION_UP) {
            sHeld = false;
            sReleased = !sTaken;
            sReleasedAt = android.os.SystemClock.uptimeMillis();
            sX = e.getRawX();
            sY = e.getRawY();
        } else if (action == MotionEvent.ACTION_CANCEL) {
            sHeld = false;
            sReleased = false;
        } else if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_MOVE) {
            sHeld = !sTaken;
            sReleased = false;
            sX = e.getRawX();
            sY = e.getRawY();
        }
    }

    /** A native AppBar action can open its Android popup on the next main-thread turn. */
    public static void nativeRelease(int x, int y) {
        sHeld = false;
        sTaken = false;
        sReleased = true;
        sNativeReleased = true;
        sReleasedAt = android.os.SystemClock.uptimeMillis();
        sX = x;
        sY = y;
    }

    public static void clearNativeRelease() {
        if (sNativeReleased) sReleased = false;
        sNativeReleased = false;
    }

    /*
     * A window an app opens as the answer to a touch (a Compose DropdownMenu shown from a long press while the finger is
     * held, an overflow button's click on its release): the finger's point, or where it was lifted no more than `ms` ago;
     * taken once.
     */
    public static android.graphics.Point takeRecent(long ms) {
        boolean recent = sReleased && android.os.SystemClock.uptimeMillis() - sReleasedAt <= ms;
        if (!sHeld && !recent) return null;
        sTaken = sHeld;
        sHeld = false;
        sReleased = false;
        sNativeReleased = false;
        return new android.graphics.Point(Math.round(sX), Math.round(sY));
    }

    /** The held point on the screen if it is within view (or anywhere, for null), else null; taken once. */
    public static android.graphics.Point take(View view) {
        if (sNativeReleased) return takeRecent(500);
        if (!sHeld) return null;
        if (view != null) {
            if (view.getWidth() <= 0 || view.getHeight() <= 0) return null;
            int[] location = new int[2];
            view.getLocationOnScreen(location);
            if (sX < location[0] || sY < location[1] || sX >= location[0] + view.getWidth()
                    || sY >= location[1] + view.getHeight()) return null;
        }
        sHeld = false;
        sTaken = true;
        return new android.graphics.Point(Math.round(sX), Math.round(sY));
    }
}
