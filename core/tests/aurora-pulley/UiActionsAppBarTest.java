package megler;

public final class UiActionsAppBarTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        Native.acceptUiRequests = true;
        int[] events = new int[3];
        int appBar = UiActions.openAppBar("{}", (action, value) -> {
            events[0]++;
            events[1] = action;
            events[2] = value;
            if (action == UiActions.SELECT && value >= 0) UiActions.noteAppBarTouch();
        }, null, null);
        check(appBar > 0 && Native.lastUiOperation == UiActions.APPBAR_OPEN, "AppBar opens independently");
        int modal = UiActions.open("{}", (action, value) -> {});
        check(modal > 0 && modal != appBar && Native.lastUiOperation == UiActions.OPEN,
                "modal request coexists with AppBar");
        check(UiActions.updateAppBar(appBar, "{}") && Native.lastUiOperation == UiActions.APPBAR_UPDATE,
                "AppBar update uses its own operation");
        check(!UiActions.update(appBar, "{}") && !UiActions.updateAppBar(modal, "{}"),
                "modal and AppBar updates cannot cross channels");
        UiActions.deliver(appBar, UiActions.SELECT, -1);
        UiActions.deliver(appBar, UiActions.SELECT, 65536);
        check(events[0] == 2 && events[1] == UiActions.SELECT && events[2] == 65536,
                "readiness and actions reach the AppBar listener");
        UiActions.deliverText(appBar, "{\"value\":65536,\"x\":720,\"y\":220}");
        android.graphics.Point point = HeldTouch.take(null);
        check(events[0] == 3 && events[2] == 65536 && point != null && point.x == 720 && point.y == 220,
                "native action preserves its release point even outside the Android anchor");
        check(HeldTouch.takeRecent(500) == null, "native release is consumed by only one popup");
        UiActions.noteAppBarTouch();
        check(HeldTouch.takeRecent(500) == null, "action point is scoped to its callback");
        HeldTouch.nativeRelease(720, 220);
        java.lang.reflect.Field releasedAt = HeldTouch.class.getDeclaredField("sReleasedAt");
        releasedAt.setAccessible(true);
        releasedAt.setLong(null, android.os.SystemClock.uptimeMillis() - 501);
        check(HeldTouch.take(null) == null, "delayed unrelated popups do not reuse an expired native release");
        HeldTouch.nativeRelease(720, 220);
        UiActions.deliver(appBar, UiActions.SELECT, 65536);
        check(events[0] == 4 && HeldTouch.takeRecent(500) == null,
                "a keyboard action clears any unconsumed native release");
        UiActions.deliverText(appBar, "{\"value\":65536,\"x\":800,\"y\":220}");
        check(events[0] == 5 && events[1] == UiActions.FAILED && HeldTouch.takeRecent(500) == null,
                "out-of-screen action points are rejected");
        UiActions.close(appBar);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE && Native.lastUiId == appBar,
                "AppBar closes on its own channel");
        UiActions.deliver(appBar, UiActions.SELECT, 65536);
        UiActions.deliverText(appBar, "{\"value\":65536,\"x\":720,\"y\":220}");
        check(events[0] == 5 && !UiActions.updateAppBar(appBar, "{}")
                && HeldTouch.takeRecent(500) == null, "closed requests reject stale events and coordinates");
        check(UiActions.update(modal, "{}"), "modal remains usable after AppBar closes");
        UiActions.close(modal);
        check(Native.lastUiOperation == UiActions.CLOSE && Native.lastUiId == modal, "modal closes normally");
        Native.acceptUiRequests = false;
        System.out.println("UiActionsAppBarTest passed");
    }
}
