package megler;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.os.Handler;
import android.os.Looper;
import java.util.ArrayList;

/** Process-local cover API. The host must foreground this same app before requesting a launch. */
public final class Shortcuts {
    private static boolean polling;
    private static long pending;
    private static String pendingId;
    private Shortcuts() {}

    private static ShortcutManager manager(String packageName) {
        Context context = AppRunner.application();
        if (context == null || packageName == null || !packageName.equals(context.getPackageName())
                || !packageName.equals(Native.packageName())) return null;
        Object service = context.getSystemService(Context.SHORTCUT_SERVICE);
        return service instanceof ShortcutManager ? (ShortcutManager) service : null;
    }

    private static boolean usable(Context context, ShortcutInfo shortcut) {
        if (shortcut == null || !shortcut.isEnabled() || shortcut.isExcludedFromSurfaces(ShortcutInfo.SURFACE_LAUNCHER)
                || !context.getPackageName().equals(shortcut.getPackage())
                || shortcut.getId() == null || shortcut.getId().isEmpty()
                || shortcut.getShortLabel() == null || shortcut.getShortLabel().length() == 0) return false;
        Intent[] intents = shortcut.getIntents();
        if (intents == null || intents.length != 1) return false;
        Intent intent = intents[0];
        ComponentName target = intent.getComponent();
        String action = intent.getAction();
        if (target == null || !context.getPackageName().equals(target.getPackageName())
                || intent.getPackage() != null && !context.getPackageName().equals(intent.getPackage())
                || intent.getSelector() != null || intent.getClipData() != null
                || action == null || action.isEmpty()
                || action.startsWith("android.") && !Intent.ACTION_MAIN.equals(action)) return false;
        Manifest.Component component = Manifest.activity(target.getClassName());
        if (component == null || !target.getClassName().equals(component.name)
                || !context.getPackageName().equals(Manifest.processOf(component))) return false;
        if ("activity-alias".equals(component.kind)) {
            Manifest.Component actual = Manifest.activity(component.parentActivity);
            if (actual == null || !context.getPackageName().equals(Manifest.processOf(actual))
                    || !enabled(context, actual)) return false;
        }
        return enabled(context, component);
    }

    private static boolean enabled(Context context, Manifest.Component component) {
        int state = context.getPackageManager().getComponentEnabledSetting(
                new ComponentName(context.getPackageName(), component.name));
        return state == PackageManager.COMPONENT_ENABLED_STATE_ENABLED
                || state == PackageManager.COMPONENT_ENABLED_STATE_DEFAULT && component.enabled;
    }

    /** Alternating id and label; an empty array means no currently usable shortcuts. */
    public static String[] list(String packageName) {
        return entries(packageName);
    }

    private static String[] entries(String packageName) {
        ShortcutManager manager = manager(packageName);
        if (manager == null) return new String[0];
        Context context = AppRunner.application();
        ArrayList<String> result = new ArrayList<>();
        for (Object value : manager.getDynamicShortcuts()) {
            ShortcutInfo shortcut = (ShortcutInfo) value;
            if (usable(context, shortcut) && shortcut.getId().indexOf('\0') < 0
                    && shortcut.getShortLabel().toString().indexOf('\0') < 0) {
                result.add(shortcut.getId());
                result.add(shortcut.getShortLabel().toString());
            }
        }
        return result.toArray(new String[0]);
    }

    /** Invalidate host snapshots synchronously, then refresh and process requests on the Android main looper. */
    public static void changed() {
        ShortcutsNative.invalidate();
        synchronized (Shortcuts.class) {
            if (polling) return;
            Looper main = Looper.getMainLooper();
            if (main == null) {
                android.util.Log.w("Megler", "SHORTCUTS main looper unavailable");
                return;
            }
            Handler handler = new Handler(main);
            polling = true;
            if (!handler.post(new Runnable() {
                public void run() {
                    Context context = AppRunner.application();
                    if (context == null) { synchronized (Shortcuts.class) { polling = false; } return; }
                    long revision = ShortcutsNative.revision();
                    ShortcutsNative.publish(revision, entries(context.getPackageName()));
                    processPending(context);
                    if (!handler.postDelayed(this, 250)) {
                        synchronized (Shortcuts.class) { polling = false; }
                        android.util.Log.w("Megler", "SHORTCUTS polling stopped");
                    }
                }
            })) {
                polling = false;
                android.util.Log.w("Megler", "SHORTCUTS polling could not start");
            }
        }
    }

    private static void processPending(Context context) {
        if (pending == 0) {
            String[] request = ShortcutsNative.take();
            if (request == null) return;
            if (request.length != 2 || request[0] == null || request[1] == null) {
                android.util.Log.e("Megler", "SHORTCUTS invalid native request");
                return;
            }
            pending = Long.parseLong(request[0]);
            pendingId = request[1];
        }
        if (!ShortcutsNative.valid(pending)) { pending = 0; pendingId = null; return; }
        if (AppRunner.top() == null || AppRunner.pausedByHost()) return;
        int result = 3;
        ShortcutManager manager = manager(context.getPackageName());
        if (manager != null) {
            synchronized (manager) {
                for (Object value : manager.getDynamicShortcuts()) {
                    ShortcutInfo shortcut = (ShortcutInfo) value;
                    if (pendingId.equals(shortcut.getId()) && usable(context, shortcut)
                            && ShortcutsNative.claim(pending)) {
                        try {
                            context.startActivity(shortcut.getIntent().addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
                            result = 2;
                            android.util.Log.i("Megler", "SHORTCUTS launch dispatched");
                        } catch (RuntimeException error) {
                            android.util.Log.e("Megler", "SHORTCUTS launch failed", error);
                        }
                        break;
                    }
                }
            }
        }
        if (result != 2) android.util.Log.w("Megler", "SHORTCUTS launch rejected");
        ShortcutsNative.finish(pending, result);
        pending = 0;
        pendingId = null;
    }

}
