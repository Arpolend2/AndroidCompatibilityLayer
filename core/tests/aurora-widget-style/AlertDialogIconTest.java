package android.app;

import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.drawable.Animatable;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import java.lang.reflect.Constructor;
import java.lang.reflect.Method;

public final class AlertDialogIconTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static final class AnimatedIcon extends Drawable implements Animatable {
        public void draw(Canvas canvas) {}
        public void start() {}
        public void stop() {}
        public boolean isRunning() { return false; }
    }

    private static final class TrackedIcon extends Drawable {
        int draws;
        boolean invalidateDuringDraw;
        public void draw(Canvas canvas) {
            draws++;
            if (invalidateDuringDraw) invalidateSelf();
        }
        protected void onBoundsChange(android.graphics.Rect bounds) { invalidateSelf(); }
    }

    private static final class TrackedCallback implements Drawable.Callback {
        final Drawable.Callback original;
        int invalidations;
        TrackedCallback(Drawable.Callback original) { this.original = original; }
        public void invalidateDrawable(Drawable who) {
            invalidations++;
            if (original != null) original.invalidateDrawable(who);
        }
        public void scheduleDrawable(Drawable who, Runnable what, long when) {
            if (original != null) original.scheduleDrawable(who, what, when);
        }
        public void unscheduleDrawable(Drawable who, Runnable what) {
            if (original != null) original.unscheduleDrawable(who, what);
        }
    }

    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        Class<?> contextClass = Class.forName("android.app.AlertDialogSurfaceTest$TestContext");
        Constructor<?> constructor = contextClass.getDeclaredConstructor(int.class, int.class, float.class);
        constructor.setAccessible(true);
        Context context = (Context) constructor.newInstance(Configuration.UI_MODE_NIGHT_NO, 0xff000000, 1f);
        megler.Native.acceptUiRequest = true;
        Bitmap bitmap = Bitmap.createBitmap(96, 48, Bitmap.Config.ARGB_8888);
        BitmapDrawable icon = new BitmapDrawable(bitmap);
        int[] clicks = {0};
        AlertDialog dialog = new AlertDialog.Builder(context).setTitle("Title").setMessage("Message")
                .setIcon(icon).setPositiveButton("OK", (d, which) -> clicks[0]++).create();
        dialog.show();
        int id = megler.Native.uiId;
        org.json.JSONObject model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && model.getString("icon").startsWith("data:image/png;base64,"),
                "dialog icon is included in the native model");
        check(!bitmap.isRecycled(), "source bitmap remains available");
        Method update = AlertDialog.class.getDeclaredMethod("updateNative");
        update.setAccessible(true);
        bitmap.eraseColor(0xff000000);
        update.invoke(dialog);
        check(megler.Native.uiOperation == megler.UiActions.UPDATE
                && !model.getString("icon").equals(new org.json.JSONObject(megler.Native.uiPayload).getString("icon")),
                "changed icon reaches the native dialog");
        Method deliver = megler.UiActions.class.getDeclaredMethod("deliver", int.class, int.class, int.class);
        deliver.setAccessible(true);
        deliver.invoke(null, id, megler.UiActions.SELECT, 0);
        check(clicks[0] == 1 && !dialog.isShowing() && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "native icon preserves button action");

        Class<?> gfx = Class.forName("megler.Gfx");
        gfx.getField("failBitmapCompression").setBoolean(null, true);
        megler.Native.uiOperation = 0;
        dialog = new AlertDialog.Builder(context).setTitle("Title").setIcon(icon).create();
        dialog.show();
        check(dialog.isShowing() && megler.Native.uiOperation == 0,
                "encoding failure leaves the Android dialog");
        dialog.dismiss();
        gfx.getField("failBitmapCompression").setBoolean(null, false);

        dialog = new AlertDialog.Builder(context).setTitle("Title").setIcon(icon).create();
        dialog.show();
        id = megler.Native.uiId;
        gfx.getField("failBitmapCompression").setBoolean(null, true);
        bitmap.eraseColor(0xff111111);
        update.invoke(dialog);
        check(dialog.isShowing() && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "encoding failure during update restores the Android dialog");
        dialog.dismiss();
        gfx.getField("failBitmapCompression").setBoolean(null, false);

        TrackedIcon tracked = new TrackedIcon();
        dialog = new AlertDialog.Builder(context).setTitle("Title").setIcon(tracked)
                .setPositiveButton("OK", (d, which) -> {}).create();
        dialog.getButton(android.content.DialogInterface.BUTTON_POSITIVE);
        TrackedCallback callback = new TrackedCallback(tracked.getCallback());
        tracked.setCallback(callback);
        dialog.show();
        int draws = tracked.draws, invalidations = callback.invalidations;
        check(draws == 1 && invalidations == 0, "snapshot bounds do not invalidate the original");
        dialog.getWindow().getDecorView().getViewTreeObserver().dispatchOnPreDraw();
        dialog.getWindow().getDecorView().getViewTreeObserver().dispatchOnPreDraw();
        check(tracked.draws == draws && callback.invalidations == invalidations,
                "unchanged pre-draws reuse the encoded icon without invalidation: draws="
                + tracked.draws + "/" + draws + " invalidations=" + callback.invalidations + "/" + invalidations);
        tracked.invalidateSelf();
        dialog.getWindow().getDecorView().getViewTreeObserver().dispatchOnPreDraw();
        check(tracked.draws == draws + 1 && callback.invalidations == invalidations + 1,
                "drawable invalidation refreshes the snapshot and reaches its owner");
        tracked.setLevel(7);
        update.invoke(dialog);
        tracked.setState(new int[] {android.R.attr.state_checked});
        update.invoke(dialog);
        check(tracked.draws == draws + 3, "level and state changes refresh the cached snapshot");
        dialog.dismiss();
        check(tracked.getCallback() == callback, "closing restores the original drawable callback");

        megler.NativeUiIcon.Cache cache = new megler.NativeUiIcon.Cache();
        tracked = new TrackedIcon();
        tracked.setBounds(2, 3, 12, 14);
        callback = new TrackedCallback(null);
        tracked.setCallback(callback);
        cache.encode(tracked, 48);
        TrackedCallback replacement = new TrackedCallback(null);
        tracked.setCallback(replacement);
        cache.clear();
        check(tracked.getCallback() == replacement, "clearing does not overwrite a replaced callback");
        cache.encode(tracked, 48);
        TrackedIcon second = new TrackedIcon();
        cache.encode(second, 48);
        check(tracked.getCallback() == replacement, "switching drawable restores its callback");
        cache.clear();
        tracked.invalidateDuringDraw = true;
        int beforeDraw = tracked.draws, beforeInvalidation = replacement.invalidations;
        cache.encode(tracked, 48);
        cache.encode(tracked, 48);
        check(tracked.draws == beforeDraw + 2 && replacement.invalidations == beforeInvalidation + 2,
                "invalidation during draw reaches owner and prevents stale caching");
        gfx.getField("failBitmapCompression").setBoolean(null, true);
        check(cache.encode(tracked, 48) == null, "failed encoding is reported");
        check(tracked.getBounds().left == 2 && tracked.getBounds().top == 3
                && tracked.getBounds().right == 12 && tracked.getBounds().bottom == 14,
                "encoding failure restores bounds");
        cache.clear();
        check(tracked.getCallback() == replacement, "encoding failure permits callback restoration");
        gfx.getField("failBitmapCompression").setBoolean(null, false);

        tracked = new TrackedIcon();
        dialog = new AlertDialog.Builder(context).setTitle("Title").setIcon(tracked).create();
        dialog.getButton(android.content.DialogInterface.BUTTON_POSITIVE);
        callback = new TrackedCallback(tracked.getCallback());
        tracked.setCallback(callback);
        megler.Native.acceptUiRequest = false;
        dialog.show();
        check(dialog.isShowing() && tracked.getCallback() == callback,
                "rejected native dialog restores the drawable callback");
        dialog.dismiss();
        megler.Native.acceptUiRequest = true;

        dialog = new AlertDialog.Builder(context).setTitle("Title").setIcon(icon).create();
        dialog.show();
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.FAILED, 0);
        check(dialog.isShowing() && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "native icon load failure restores the Android dialog");
        dialog.dismiss();

        megler.Native.uiOperation = 0;
        dialog = new AlertDialog.Builder(context).setTitle("Title").setIcon(new AnimatedIcon()).create();
        dialog.show();
        check(dialog.isShowing() && megler.Native.uiOperation == 0,
                "animated icon remains in the Android dialog");
        dialog.dismiss();
        System.out.println("AlertDialogIconTest passed");
    }
}
