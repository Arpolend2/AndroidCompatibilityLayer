// Megler: new in the overlay. What acts in this process on the phone's own settings, which android.provider.Settings keeps
// for every app (its "the phone's own settings": the shared store) -- as Android's system services act on them for every
// process:
//   accelerometer_rotation  auto-rotate: off, an activity that leaves its orientation to the user (unspecified, user,
//                           full user) is held in the phone's natural one (Android's user_rotation 0); one that asks for
//                           the sensor still turns, as on Android (orientationFor, AppRunner.updateOrientation).
//   airplane_mode_on        airplane mode, written by Android's Settings (or ConnectivityManager.setAirplaneMode, as
//                           Android's ConnectivityService sets it): the process that wrote it turns the Wi-Fi and Bluetooth
//                           radios off (and on again after, those that were on) through the shell. Windows lets no app turn the
//                           phone's cellular radio, which Android's turns off too: said to the user as the switch is set.
//   time_12_24              the 24-hour format: DateFormat.is24HourFormat reads it from the store.
//   volume_*                the streams' volumes (android.media.AudioManager): this process's mixer takes them again.
//   screen_off_timeout, stay_on_while_plugged_in  Sleep and Developer options' Stay awake, with the windows that keep the
//                           screen on (FLAG_KEEP_SCREEN_ON, View.setKeepScreenOn): whether the screen stays on while the app
//                           runs, told to the shell (Native.keepScreenAwake), as Android's power manager decides it (awakeNow).
//   always_finish_activities  Don't keep activities: an activity that was stopped is made again from its saved state as it
//                           comes back (AppRunner.ensureConfiguration), where Android destroys it as it stops.
//   show_touches, pointer_location, debug.layout  Developer options' Show taps, Pointer location and Show layout bounds
//                           (the last a system property, as Android's, kept in the store by android.os.SystemProperties):
//                           every app's windows show the fingers on the screen, or their paths and numbers (megler.ViewRoot),
//                           and draw their views' bounds (ViewGroup.dispatchDraw).
//   display_density_forced  Display size: the density every app is told (DisplayMetrics, Configuration, native code's), the
//                           screen's own until set; a running app meets a change as it meets the screen's (megler.Screen).
//   auto_time, auto_time_zone  kept; a date, a time or a zone set by hand (AlarmManager.setTime, setTimeZone) is the
//                           phone's own clock's, which Windows keeps: said to the user, nothing changed (clockRefused).
// A change made in another process comes here through the store's watcher (Settings.meglerObserving) and as the app comes
// to the front (check).
package megler;

public final class PhoneSettings {
    private PhoneSettings() {}

    /**
     * A setting of the store this process wrote (android.provider.Settings' putString and the rest, by an app of the
     * platform's own): what acts on it here, and what Android's services do once as a setting is written, not in every
     * process that sees it.
     */
    public static void written(String name) {
        changed(name);
        if ("airplane_mode_on".equals(name)) airplaneNow();
    }

    /** A setting of the store changed (in this process, or another's as the watcher saw it): what acts on it here. */
    public static void changed(String name) {
        if ("accelerometer_rotation".equals(name)) post(AppRunner::reorient);
        else if ("display_density_forced".equals(name)) post(PhoneSettings::densityNow);
        else if ("screen_off_timeout".equals(name) || "stay_on_while_plugged_in".equals(name)) post(PhoneSettings::awakeNow);
        else if ("show_touches".equals(name) || "pointer_location".equals(name) || "debug.layout".equals(name)) post(PhoneSettings::debugNow);
        // (the look and the brightness another app set: met at once, as Android tells every process of its configuration)
        else if ("night".equals(name) || "font_scale".equals(name) || "locales".equals(name) || name.endsWith("_scale")) post(Look::check);
        else if (name.startsWith("brightness")) post(() -> { Brightness.reload(); ViewRoot.scheduleFrame(); });
        else if (name.startsWith("volume_")) android.media.AudioManager.meglerApplyVolumes();
    }

    /** As the app comes to the front: what another process changed meanwhile and no watcher told. */
    public static void check() {
        debugNow();
        densityNow();
        awakeNow();
        AppRunner.updateOrientation();
        android.media.AudioManager.meglerApplyVolumes();
    }

    // ---- the store, and auto-rotate
    private static void post(Runnable r) {
        new android.os.Handler(android.os.Looper.getMainLooper()).post(r);
    }

    private static String setting(String name) {
        return android.provider.Settings.System.getString(null, name);
    }

    /** Auto-rotate (Settings.System.ACCELEROMETER_ROTATION): on unless Android's Settings turned it off. */
    public static boolean autoRotate() {
        return !"0".equals(setting("accelerometer_rotation"));
    }

    /**
     * The orientation the shell is to hold for an activity that asks for `requested` (ActivityInfo.SCREEN_ORIENTATION_*), as
     * Android's window manager holds it: with auto-rotate off, unspecified (-1), user (2) and full user (13) the natural
     * one (nosensor, 5), user landscape (11) and user portrait (12) landscape (0) and portrait (1); the rest as asked.
     */
    public static int orientationFor(int requested) {
        if (autoRotate()) return requested;
        switch (requested) {
            case -1: case 2: case 13: return 5;
            case 11: return 0;
            case 12: return 1;
            default: return requested;
        }
    }

    // ---- airplane mode and the clock
    /**
     * ConnectivityManager.setAirplaneMode, by an app of the platform's own (holding NETWORK_SETTINGS): the switch kept for
     * every app (the radios follow it: airplaneNow) and ACTION_AIRPLANE_MODE_CHANGED sent, as Android's ConnectivityService
     * does. (Android 9's own Settings writes the setting and sends the broadcast itself.)
     */
    public static void setAirplaneMode(boolean on) {
        if (!Native.platformApp()) throw new SecurityException("ConnectivityManager.setAirplaneMode: neither user nor current process has android.permission.NETWORK_SETTINGS");
        android.content.Context c = ContextImpl.app();
        android.provider.Settings.Global.putInt(c.getContentResolver(), "airplane_mode_on", on ? 1 : 0);
        android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_AIRPLANE_MODE_CHANGED);
        i.putExtra("state", on);
        Broadcasts.send(c, i);
    }

    /**
     * Settings.Global airplane_mode_on written in this process: as Android's radios each follow it, the ones Windows lets an
     * app turn -- Wi-Fi and Bluetooth -- turned off, or on again where they were on before (kept in the store as
     * "airplane_radios", so that writing the same value again does nothing); the user told that the cellular radio stays
     * Windows'.
     */
    private static void airplaneNow() {
        boolean on = "1".equals(Defaults.get("airplane_mode_on"));
        String radios = Defaults.get("airplane_radios");
        android.content.Context c = ContextImpl.app();
        if (on && radios == null) {
            android.net.wifi.WifiManager wifi = (android.net.wifi.WifiManager) c.getSystemService(android.content.Context.WIFI_SERVICE);
            android.bluetooth.BluetoothAdapter bt = android.bluetooth.BluetoothAdapter.getDefaultAdapter();
            boolean wifiOn = wifi != null && wifi.isWifiEnabled(), btOn = bt != null && bt.isEnabled();
            Defaults.set("airplane_radios", (wifiOn ? "wifi" : "") + "," + (btOn ? "bluetooth" : ""));
            new Thread(() -> {
                // (each radio's answer is waited for: off the main thread)
                boolean wifiOff = !wifiOn || WifiNative.power(false), btOff = !btOn || Bluetooth.power(false);
                android.util.Log.i("Megler", "airplane mode on: the Wi-Fi radio " + (wifiOn ? wifiOff ? "turned off" : "NOT turned off" : "was off")
                        + ", Bluetooth's " + (btOn ? btOff ? "turned off" : "NOT turned off" : "was off") + "; the cellular radio is Windows' alone");
            }, "Megler airplane mode").start();
            say(c, "Airplane mode: Wi-Fi and Bluetooth are off. Windows doesn't let an app turn off the phone's mobile network.");
        } else if (!on && radios != null) {
            Defaults.set("airplane_radios", null);
            new Thread(() -> {
                boolean wifi = radios.contains("wifi") && WifiNative.power(true), bt = radios.contains("bluetooth") && Bluetooth.power(true);
                android.util.Log.i("Megler", "airplane mode off: the radios on again as they were (Wi-Fi " + wifi + ", Bluetooth " + bt + ")");
            }, "Megler airplane mode").start();
        }
    }

    /**
     * Android's Settings moved the media volume where Windows lets no app set it (a phone: android.media.AudioManager): the
     * user told once that the phone's volume keys set it -- the slider lowers Settings' own sound alone.
     */
    public static void mediaVolumeRefused() {
        synchronized (PhoneSettings.class) {
            if (sMediaVolumeSaid) return;
            sMediaVolumeSaid = true;
        }
        say(ContextImpl.app(), "Windows keeps the phone's media volume: set it with the phone's volume keys.");
    }
    private static boolean sMediaVolumeSaid;

    /** AlarmManager.setTime or setTimeZone, which Windows keeps to itself: the user told, nothing changed. */
    public static void clockRefused(String what) {
        android.util.Log.w("Megler", "the phone's " + what + " is Windows' own, which an app may not set: not changed");
        say(ContextImpl.app(), "Windows keeps the phone's " + what + "; an app can't change it.");
    }

    private static void say(android.content.Context c, String text) {
        post(() -> {
            try {
                android.widget.Toast.makeText(c, text, android.widget.Toast.LENGTH_LONG).show();
            } catch (RuntimeException e) {
                android.util.Log.w("Megler", "not shown: " + text + " (" + e + ")");
            }
        });
    }

    // ---- Display size
    /** Display size's density (Settings.Secure display_density_forced), or 0 for the screen's own. */
    public static int forcedDensity() {
        try {
            String v = setting("display_density_forced");
            int dpi = v != null && !v.isEmpty() ? Integer.parseInt(v) : 0;
            return dpi >= 72 && dpi <= 1280 ? dpi : 0;
        } catch (NumberFormatException e) {
            return 0;
        }
    }

    private static int sDensity = -1;
    /**
     * As the app starts (AppRunner.run, before its first resources are given the screen): Display size's density, the one
     * the app is told from then on (Native.setDensityDpi: DisplayMetrics, Configuration.densityDpi and the sizes in dp, and
     * native code's AConfiguration), as Android's window manager gives every app the forced density.
     */
    public static void started() {
        // (the screen's timeout counted from the start, as from a touch)
        windowsChanged();
        sDensity = forcedDensity();
        if (sDensity > 0) {
            Native.setDensityDpi(sDensity);
            android.util.Log.i("Megler", "Display size: the apps' density " + sDensity + " dpi (the screen's own " + Native.screenDpi() + ")");
            // (the resources made so far take it, as the screen's own changes are given to them)
            android.util.DisplayMetrics m = new android.util.DisplayMetrics();
            m.setToDefaults();
            android.content.res.Resources.meglerScreenChanged(Screen.screenNow(), m);
        }
    }
    /* Display size changed since this process was last told (main thread): told now, met as the screen's own changes are (megler.Screen). */
    private static void densityNow() {
        int f = forcedDensity();
        if (f == sDensity) return;
        sDensity = f;
        Native.setDensityDpi(f);
        android.util.Log.i("Megler", "Display size: the apps' density " + (f > 0 ? f + " dpi" : "the screen's own, " + Native.screenDpi() + " dpi"));
        Screen.changed();
    }

    // ---- the screen kept on: a window that asks it, Stay awake while charging, or a touch within Sleep's timeout
    private static long sLastInput = android.os.SystemClock.uptimeMillis();
    private static boolean sAwake = true;      /* what the shell was told last: it keeps the screen on until told otherwise */
    private static boolean sAwakePosted;
    private static boolean sWindowAwake;       /* what the shell was told last of the windows alone (false until said) */
    private static final Runnable AWAKE = () -> { sAwakePosted = false; awakeNow(); };

    /** A touch or a key (AppRunner.deliver): the timeout starts again, and the screen is wanted on again if it was let go. */
    public static void input() {
        sLastInput = android.os.SystemClock.uptimeMillis();
        if (!sAwake) awakeNow();
    }

    /** A window's keep-screen-on changed (megler.ViewRoot): looked at again on the main thread's next turn. */
    public static void windowsChanged() {
        if (sAwakePosted) return;
        sAwakePosted = true;
        post(AWAKE);
    }

    /**
     * Whether the screen is to stay on now (main thread), as Android's power manager decides it -- a window that keeps it on,
     * Stay awake (stay_on_while_plugged_in: any of its bits) while the phone charges, or the last touch within Sleep's timeout
     * (screen_off_timeout) -- told to the shell when it changes; looked at again when the timeout runs out, and every minute
     * while only the charger keeps it on.
     */
    static void awakeNow() {
        android.os.Handler h = new android.os.Handler(android.os.Looper.getMainLooper());
        h.removeCallbacks(AWAKE);
        sAwakePosted = false;
        long now = android.os.SystemClock.uptimeMillis(), timeout;
        try {
            timeout = Long.parseLong(setting("screen_off_timeout"));
        } catch (RuntimeException e) {
            timeout = 1800000;
        }
        int stay;
        try {
            stay = Integer.parseInt(android.provider.Settings.Global.getString(null, "stay_on_while_plugged_in"));
        } catch (RuntimeException e) {
            stay = 0;
        }
        boolean window = ViewRoot.keepsScreenOn(), charging = stay != 0 && Native.battery()[3] != 0, touched = now - sLastInput < timeout;
        boolean awake = window || charging || touched;
        if (awake != sAwake) {
            sAwake = awake;
            Native.keepScreenAwake(awake);
        }
        // The window's own word apart: the shell's screen saver comes over the app unless a window keeps the screen on.
        if (window != sWindowAwake) {
            sWindowAwake = window;
            Native.windowKeepsScreenOn(window);
        }
        if (touched && !window && !charging) h.postDelayed(AWAKE, sLastInput + timeout - now + 50);
        else if (charging && !window) h.postDelayed(AWAKE, 60000);
    }

    // ---- Developer options: Don't keep activities, Show taps, Pointer location, Show layout bounds
    /** Developer options' Don't keep activities (Settings.Global always_finish_activities): a stopped activity made again as it comes back (AppRunner.ensureConfiguration). */
    public static boolean dontKeepActivities() {
        return "1".equals(android.provider.Settings.Global.getString(null, "always_finish_activities"));
    }

    private static volatile int sShowTouches = -1, sPointerLocation = -1, sDebugLayout = -1;
    /** Developer options' Show taps (Settings.System show_touches): the fingers drawn over every app's windows. */
    public static boolean showTouches() {
        int v = sShowTouches;
        if (v < 0) sShowTouches = v = "1".equals(setting("show_touches")) ? 1 : 0;
        return v > 0;
    }
    /** Developer options' Pointer location (Settings.System pointer_location): the fingers' paths and numbers drawn over every app's windows. */
    public static boolean pointerLocation() {
        int v = sPointerLocation;
        if (v < 0) sPointerLocation = v = "1".equals(setting("pointer_location")) ? 1 : 0;
        return v > 0;
    }
    /** Developer options' Show layout bounds (the system property debug.layout): every view's bounds drawn. */
    public static boolean debugLayout() {
        int v = sDebugLayout;
        if (v < 0) sDebugLayout = v = "true".equals(Defaults.get("debug.layout")) ? 1 : 0;
        return v > 0;
    }
    /* One of them changed (main thread): read again, and the windows drawn again whole, their views recorded again. */
    private static void debugNow() {
        int touches = sShowTouches, pointer = sPointerLocation, layout = sDebugLayout;
        sShowTouches = sPointerLocation = sDebugLayout = -1;
        boolean t = showTouches(), p = pointerLocation(), l = debugLayout();
        if ((touches >= 0 && t != (touches > 0)) || (pointer >= 0 && p != (pointer > 0)) || (layout >= 0 && l != (layout > 0)))
            ViewRoot.redrawEverything("Developer options' Show taps, Pointer location or Show layout bounds");
    }
}
