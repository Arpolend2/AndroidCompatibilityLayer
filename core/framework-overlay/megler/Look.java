// Megler: new in the overlay. The look every Android app of Megler's has together, as Android's system-wide settings give it:
// the night mode (UiModeManager.setNightMode: Android's own Settings, Developer options > Night mode, and Display > Device
// theme, Settings.Secure's theme_mode, which android.provider.Settings takes as the same) and the font size
// (Settings.System.FONT_SCALE: Android's own Settings, Display > Font size; Accessibility's too).
//
// Why. UiModeManager kept a night mode for its own instance, which no configuration ever saw, and the font scale was a
// setting of the app's own process that nothing read: Android's Settings switched neither, and no app turned dark or wrote
// larger. On Android both are the system's: a change reaches every app's configuration (Configuration.uiMode's
// UI_MODE_NIGHT_YES or _NO, which picks the -night resources and DayNight themes' colours; Configuration.fontScale, by which
// sp are scaled), and each running app hears it as a configuration change -- its activities made again, unless they take
// uiMode or fontScale themselves (onConfigurationChanged).
//
// What. Both are kept in defaults.ini of the apps folder all of Megler's packages share (megler.Defaults): night=yes or
// night=no, none for MODE_NIGHT_AUTO, which here follows the phone's own dark or light theme (Native.nightMode, as the shell
// says it) as Android 9's follows the time of day; font_scale=<scale>, none for 1. Every app's configuration has them from
// its start (Configuration.meglerDevice), and an app that runs meets a change -- made in its own process, by another app
// or the phone's theme -- as it is resumed and at once where it made it itself (check), as the screen's changes are met
// (megler.Screen). Only an app of the platform's own (Android's Settings) changes the night mode, as Android 9 locks it to
// the system (config_lockDayNightMode, MODIFY_DAY_NIGHT_MODE); another app's setNightMode is said and does nothing.
//
// And the languages likewise (Android's Settings, Languages & input > Languages: IActivityManager.updatePersistentConfiguration
// with its LocaleList), kept as locales=<tags> once Android's Settings sets them, every app's from then on in place of the
// language the shell gives (Megler's own or the phone's): the process's default as the app starts (started), and a
// running app's configuration change as above.
//
// And the animation scales likewise (Developer options > Window animation scale, Transition animation scale, Animator
// duration scale: IWindowManager.setAnimationScale, Settings.Global's window_animation_scale, transition_animation_scale,
// animator_duration_scale), which Android's window manager keeps for the phone: kept under those names once set (none for
// 1x), the animator duration scale every app's ValueAnimator.setDurationScale from its start and as it comes to the front,
// as Android's window manager tells every process. Without them the window manager's interface answered 0 for each, and
// Developer options said "Animation off" while every app animated at 1x.
package megler;

import android.content.res.Configuration;

public final class Look {
    private Look() {}

    static final String NIGHT = "night", FONT_SCALE = "font_scale";
    /* UiModeManager's MODE_NIGHT_*. */
    private static final int AUTO = 0, NO = 1, YES = 2;

    /** UiModeManager's night mode: MODE_NIGHT_YES or _NO as set, else MODE_NIGHT_AUTO (the phone's theme). */
    public static int nightMode() {
        String v = Defaults.get(NIGHT);
        return "yes".equals(v) ? YES : "no".equals(v) ? NO : AUTO;
    }

    /** Whether the apps are dark now: as set, else as the phone is. */
    public static boolean night() {
        int m = nightMode();
        return m == YES || (m == AUTO && Native.nightMode());
    }

    /** UiModeManager.setNightMode: for every app, by an app of the platform's own; false for any other, which changes nothing. */
    public static boolean setNightMode(int mode) {
        if (!Native.platformApp()) {
            android.util.Log.w("Megler", "UiModeManager.setNightMode(" + mode + ") by an app: the night mode is the system's, and stays as it is");
            return false;
        }
        boolean ok = Defaults.set(NIGHT, mode == YES ? "yes" : mode == NO ? "no" : null);
        android.util.Log.i("Megler", "the night mode of every app: " + (mode == YES ? "on" : mode == NO ? "off" : "as the phone's theme"));
        later();
        return ok;
    }

    /** Settings.System.FONT_SCALE: the scale of every app's text, 1 unless set. */
    public static float fontScale() {
        String v = Defaults.get(FONT_SCALE);
        try {
            float f = v != null ? Float.parseFloat(v) : 1f;
            return f > 0.1f && f < 10f ? f : 1f;
        } catch (NumberFormatException e) {
            return 1f;
        }
    }

    /** Settings.System.putFloat(FONT_SCALE): for every app. */
    public static boolean setFontScale(float scale) {
        if (!(scale > 0.1f && scale < 10f)) return false;
        boolean ok = Defaults.set(FONT_SCALE, scale == 1f ? null : Float.toString(scale));
        android.util.Log.i("Megler", "the font scale of every app: " + scale);
        later();
        return ok;
    }

    static final String LOCALES = "locales";

    /** The languages every app has, as Android's Settings set them (Languages & input > Languages); null where they are the shell's. */
    public static android.os.LocaleList locales() {
        String v = Defaults.get(LOCALES);
        android.os.LocaleList l = v != null ? android.os.LocaleList.forLanguageTags(v) : null;
        return l != null && !l.isEmpty() ? l : null;
    }

    /** The languages of every app (IActivityManager.updatePersistentConfiguration), by an app of the platform's own; false for any other. */
    public static boolean setLocales(android.os.LocaleList l) {
        if (!Native.platformApp() || l == null || l.isEmpty()) {
            android.util.Log.w("Megler", "the languages of every app are the system's: " + l + " not taken");
            return false;
        }
        /* The shell's own languages given back (Settings writes the configuration's as they are, as Developer options'
           Force RTL does when they are off): no languages of Android's Settings' -- the shell's stay every app's, and follow
           the phone's when it changes them. */
        boolean shells = l.equals(sShell);
        boolean ok = Defaults.set(LOCALES, shells ? null : l.toLanguageTags());
        android.util.Log.i("Megler", "the languages of every app: " + l.toLanguageTags() + (shells ? " (the shell's own)" : ""));
        later();
        return ok;
    }

    /* Settings.Global's names of the animation scales, by IWindowManager's `which`: window, transition, animator. */
    private static final String[] SCALES = { "window_animation_scale", "transition_animation_scale", "animator_duration_scale" };

    /** IWindowManager's `which` for a Settings.Global name of an animation scale, else -1. */
    public static int animationScaleOf(String name) {
        for (int i = 0; i < SCALES.length; i++) if (SCALES[i].equals(name)) return i;
        return -1;
    }

    /** IWindowManager.getAnimationScale: as set, 1 unless set. */
    public static float animationScale(int which) {
        String v = which >= 0 && which < SCALES.length ? Defaults.get(SCALES[which]) : null;
        try {
            float f = v != null ? Float.parseFloat(v) : 1f;
            return f >= 0f && f <= 20f ? f : 1f;
        } catch (NumberFormatException e) {
            return 1f;
        }
    }

    /** IWindowManager.setAnimationScale: for every app, by an app of the platform's own (as Android's needs SET_ANIMATION_SCALE). */
    public static boolean setAnimationScale(int which, float scale) {
        if (!Native.platformApp() || which < 0 || which >= SCALES.length || !(scale >= 0f && scale <= 20f)) {
            android.util.Log.w("Megler", "the animation scale " + which + " = " + scale + " not taken: the system's, set by Android's Settings");
            return false;
        }
        boolean ok = Defaults.set(SCALES[which], scale == 1f ? null : Float.toString(scale));
        android.util.Log.i("Megler", "the " + SCALES[which] + " of every app: " + scale);
        later();
        return ok;
    }

    /** The animator duration scale as set, this process's ValueAnimator's (as Android's window manager tells each process). */
    public static void animatorScaleNow() {
        float s = animationScale(2);
        if (android.animation.ValueAnimator.getDurationScale() != s) android.animation.ValueAnimator.setDurationScale(s);
    }

    /* The languages the shell gave this process (Megler's own or the phone's), before any of Android's Settings'. */
    private static android.os.LocaleList sShell;
    /* The look this process was given last -- at its start (the device's configuration has it: Configuration.meglerDevice)
       and at each change met since -- with which the store is compared (check): the night bit, the font scale, the
       languages. Not the app's own configuration, which an app may override itself (an in-app language, a font scale held
       at 1): that stays until the system's own changes, as on Android. */
    private static int sNight = -1;
    private static float sScale;
    private static android.os.LocaleList sLangs;

    /**
     * As the app starts (AppRunner.run, before its code): the animator duration scale as set, and the languages Android's
     * Settings set, if it set any, the process's (LocaleList.setDefault, Locale.getDefault), every resource made so far
     * taking them.
     */
    public static void started() {
        sShell = android.os.LocaleList.getDefault();
        said();
        animatorScaleNow();
        sNight = uiMode() & Configuration.UI_MODE_NIGHT_MASK;
        sScale = fontScale();
        android.os.LocaleList l = locales();
        sLangs = l != null ? l : sShell;
        if (l == null || l.equals(sShell)) return;
        android.os.LocaleList.setDefault(l);
        Configuration delta = new Configuration();
        delta.unset();
        delta.setLocales(l);
        android.content.res.Resources.meglerScreenChanged(delta, null);
    }

    /* What of the look Android's Settings set, said as the app starts (a phone's log says what every app was given). */
    private static void said() {
        StringBuilder s = new StringBuilder();
        int m = nightMode();
        if (m != AUTO) s.append(", the night mode ").append(m == YES ? "on" : "off");
        if (fontScale() != 1f) s.append(", the font scale ").append(fontScale());
        android.os.LocaleList l = locales();
        if (l != null) s.append(", the languages ").append(l.toLanguageTags());
        for (int i = 0; i < SCALES.length; i++) if (animationScale(i) != 1f) s.append(", the ").append(SCALES[i]).append(' ').append(animationScale(i));
        if (s.length() > 0) android.util.Log.i("Megler", "the look Android's Settings set for every app:" + s.toString().substring(1));
    }

    /** The uiMode the apps' configuration has: a normal one, night or not. */
    public static int uiMode() {
        return Configuration.UI_MODE_TYPE_NORMAL | (night() ? Configuration.UI_MODE_NIGHT_YES : Configuration.UI_MODE_NIGHT_NO);
    }

    private static boolean sPosted;
    /* A change made in this process: met on the main thread's next turn, after the call that made it returns. */
    private static void later() {
        synchronized (Look.class) {
            if (sPosted) return;
            sPosted = true;
        }
        new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> {
            synchronized (Look.class) { sPosted = false; }
            check();
        });
    }

    /**
     * The look as it is now met by the app (main thread): where the night, the font scale or the languages are not those
     * this process was last given, every resource takes them and the app hears the configuration change
     * (Screen.lookChanged). Nothing when they are.
     */
    public static void check() {
        animatorScaleNow();
        int night = uiMode() & Configuration.UI_MODE_NIGHT_MASK;
        float scale = fontScale();
        android.os.LocaleList langs = locales();
        if (langs == null) langs = sShell;
        if (sNight == -1) {
            /* (a process this did not start: what it has now is what it was given) */
            sNight = night;
            sScale = scale;
            sLangs = langs;
            return;
        }
        boolean langsChanged = langs != null && !langs.equals(sLangs);
        if (night == sNight && scale == sScale && !langsChanged) return;
        Configuration now = Screen.configuration();
        Configuration look = new Configuration();
        look.unset();
        look.uiMode = (now.uiMode & ~Configuration.UI_MODE_NIGHT_MASK) | night;
        look.fontScale = scale;
        if (langsChanged) {
            android.os.LocaleList.setDefault(langs);
            look.setLocales(langs);
        }
        sNight = night;
        sScale = scale;
        sLangs = langs;
        Screen.lookChanged(look);
    }
}
