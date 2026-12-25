package megler;

public final class UiActionsTest {
    private static void check(boolean value) {
        if (!value) throw new AssertionError();
    }

    public static void main(String[] args) {
        int[] received = {0, 0, 0};
        Native.accept = false;
        int rejected = UiActions.open("{}", (action, value) -> received[0]++);
        check(rejected == 0);
        UiActions.deliver(Native.id, UiActions.SELECT, 10);
        check(received[0] == 0);
        Native.accept = true;
        int id = UiActions.open("{\"kind\":\"menu\"}", (action, value) -> {
            received[0]++;
            received[1] = action;
            received[2] = value;
        });
        check(id > 0 && Native.operation == UiActions.OPEN && Native.id == id);
        check(UiActions.update(id, "{\"items\":[]}") && Native.operation == UiActions.UPDATE);
        UiActions.deliver(id, UiActions.SELECT, 7);
        check(received[0] == 1 && received[1] == UiActions.SELECT && received[2] == 7);
        UiActions.deliver(id, UiActions.BACK, 0);
        check(received[0] == 2 && received[1] == UiActions.BACK);
        UiActions.deliver(id, 99, 0);
        check(received[0] == 2);
        UiActions.close(id);
        check(Native.operation == UiActions.CLOSE && Native.id == id);
        int calls = Native.calls;
        UiActions.close(id);
        check(!UiActions.update(id, "{}") && Native.calls == calls);
        UiActions.deliver(id, UiActions.DISMISS, 0);
        check(received[0] == 2);
        int toast = UiActions.openToast("{\"text\":\"hello\"}", (action, value) -> received[0]++);
        check(toast > 0 && Native.operation == UiActions.TOAST_OPEN);
        check(!UiActions.update(toast, "{}"));
        UiActions.close(toast);
        check(Native.operation == UiActions.TOAST_CLOSE && Native.id == toast);
        android.app.Activity owner = new android.app.Activity();
        int[] stops = {0};
        id = UiActions.open("{}", (action, value) -> received[0]++, owner, () -> stops[0]++);
        check(UiActions.ownerOf(new android.content.ContextWrapper(owner)) == owner);
        UiActions.ownerStopped(new android.app.Activity());
        check(stops[0] == 0);
        UiActions.ownerStopped(owner);
        check(stops[0] == 1);
        Native.accept = false;
        UiActions.close(id);
        check(Native.operation == UiActions.CLOSE && android.os.Handler.pending != null);
        UiActions.deliver(id, UiActions.SELECT, 0);
        check(received[0] == 2 && !UiActions.update(id, "{}"));
        Native.accept = true;
        android.os.Handler.runPending();
        check(Native.operation == UiActions.CLOSE && android.os.Handler.pending == null);
        calls = Native.calls;
        UiActions.close(id);
        check(Native.calls == calls);
        String[] text = {null};
        id = UiActions.open("{}", new UiActions.TextListener() {
            public void onAction(int action, int value) { received[1] = action; }
            public void onText(String payload) { text[0] = payload; }
        });
        UiActions.deliverText(id, "{\"text\":\"line\\n\\ud83d\\ude00\"}");
        check(text[0].contains("\\n") && text[0].contains("\\ud83d"));
        UiActions.deliverText(id, null);
        check(received[1] == UiActions.FAILED);
        UiActions.close(id);
        text[0] = null;
        UiActions.deliverText(id, "stale");
        check(text[0] == null);

        Native.nativeUi = false;
        NativeUi.reset();
        int nativeCalls = Native.calls;
        check(!NativeUi.enabled());
        check(UiActions.open("{\"kind\":\"menu\"}", (action, value) -> received[0]++) == 0);
        check(Native.calls == nativeCalls);
        id = UiActions.openWebView("{}", new UiActions.TextListener() {
            public void onAction(int action, int value) { received[1] = action; }
            public void onText(String payload) { text[0] = payload; }
        });
        check(id > 0 && Native.operation == UiActions.WEBVIEW_OPEN);
        check(UiActions.updateWebView(id, "{}") && Native.operation == UiActions.WEBVIEW_UPDATE);
        UiActions.deliverText(id, "android-only");
        check("android-only".equals(text[0]));
        UiActions.close(id);
        check(Native.operation == UiActions.WEBVIEW_CLOSE && Native.id == id);
        Native.accept = false;
        check(UiActions.openWebView("{}", new UiActions.TextListener() {
            public void onAction(int action, int value) {}
            public void onText(String payload) {}
        }) == 0);
        Native.accept = true;
        Native.nativeUi = true;
        NativeUi.reset();
        check(NativeUi.enabled());
        check(UiActions.open("{\"kind\":\"menu\"}", (action, value) -> {}) > 0);
        System.out.println("UiActions tests passed");
    }
}
