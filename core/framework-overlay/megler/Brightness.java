// Megler: new in the overlay. The screen's brightness, as Android's window manager and its own Settings make it: the
// screenBrightness of an app's window (WindowManager.LayoutParams), else the level Android's Settings set for every app
// (Display > Brightness level, Settings.System.SCREEN_BRIGHTNESS; none while Adaptive brightness is on,
// SCREEN_BRIGHTNESS_MODE_AUTOMATIC), told to the shell (Native.setBrightness, megler_display_host.brightness), which holds it
// while the app is in front (Windows' BrightnessOverride).
//
// Why. Megler took neither: a window's screenBrightness -- a video player's, a QR code's or a boarding pass's, brightest --
// changed nothing, and Android's Settings ended at Brightness level, whose tap starts SystemUI's brightness dialog
// (com.android.intent.action.SHOW_BRIGHTNESS_DIALOG), which Megler has not: an ActivityNotFoundException. And the
// level's range was 0 to 0 (PowerManager's getMinimum/getMaximumScreenBrightnessSetting), which made its summary a division
// by nothing.
//
// What. The level is kept in defaults.ini of the apps folder all of Megler's packages share (megler.Defaults), as the look
// is (megler.Look): brightness=<0..255> once set, brightness_mode=manual while it holds (none: adaptive, the phone's own).
// Only an app of the platform's own (Android's Settings) writes it through Settings.System, as Android lets only the
// system and WRITE_SETTINGS write it; the brightness dialog, which is the user's own hand on the slider wherever it is
// opened, writes it in any app, as SystemUI's dialog does for any app that opens it. megler.ViewRoot asks at every frame
// (forFrame) and tells the shell when what it gets changes.
package megler;

public final class Brightness {
    private Brightness() {}

    static final String LEVEL = "brightness", MODE = "brightness_mode";
    /** Android's range of the setting and its default (config_screenBrightnessSettingMinimum, _Maximum, _Default). */
    public static final int MIN = 10, MAX = 255, DEFAULT = 102;

    /* The level as the store has it, read again as the app comes to the front (reload); -1 while adaptive. A level the
       dialog's slider is at, while it is dragged (sLive), comes first. */
    private static volatile int sLevel = -2, sLive = -1;

    /** Settings.System.SCREEN_BRIGHTNESS: the level last set, DEFAULT if none was. */
    public static int level() {
        String v = Defaults.get(LEVEL);
        try {
            return v != null ? clamp(Integer.parseInt(v)) : DEFAULT;
        } catch (NumberFormatException e) {
            return DEFAULT;
        }
    }

    /** Settings.System.SCREEN_BRIGHTNESS_MODE: SCREEN_BRIGHTNESS_MODE_MANUAL (0) while the level holds, else _AUTOMATIC (1). */
    public static int mode() {
        return "manual".equals(Defaults.get(MODE)) ? 0 : 1;
    }

    /** Settings.System.putInt(SCREEN_BRIGHTNESS): by an app of the platform's own; the level holds from now on. */
    public static boolean setLevel(int level) {
        if (!Native.platformApp()) return refused("SCREEN_BRIGHTNESS");
        return store(clamp(level), true);
    }

    /** Settings.System.putInt(SCREEN_BRIGHTNESS_MODE): manual (0), the level holds; automatic (1), the phone's own brightness. */
    public static boolean setMode(int mode) {
        if (!Native.platformApp()) return refused("SCREEN_BRIGHTNESS_MODE");
        boolean ok = Defaults.set(MODE, mode == 0 ? "manual" : null);
        android.util.Log.i("Megler", "the screen's brightness of every app: " + (mode == 0 ? "the level, " + level() : "the phone's own (adaptive)"));
        changed();
        return ok;
    }

    private static boolean refused(String what) {
        android.util.Log.w("Megler", "Settings.System." + what + " by an app: the system's, and it stays as it is");
        return false;
    }

    private static boolean store(int level, boolean manual) {
        boolean ok = Defaults.set(LEVEL, Integer.toString(level)) & Defaults.set(MODE, manual ? "manual" : null);
        android.util.Log.i("Megler", "the screen's brightness of every app: " + level + " of " + MAX);
        changed();
        return ok;
    }

    private static int clamp(int level) {
        return Math.max(0, Math.min(MAX, level));
    }

    /* A change: this process's next frame takes it, and Settings' observers of the two settings hear it. */
    private static void changed() {
        sLevel = -2;
        try {
            android.content.ContentResolver cr = ContextImpl.app().getContentResolver();
            cr.notifyChange(android.provider.Settings.System.getUriFor(android.provider.Settings.System.SCREEN_BRIGHTNESS), null);
            cr.notifyChange(android.provider.Settings.System.getUriFor(android.provider.Settings.System.SCREEN_BRIGHTNESS_MODE), null);
        } catch (RuntimeException e) {
            android.util.Log.w("Megler", "the brightness's observers were not told: " + e);
        }
        ViewRoot.scheduleFrame();
    }

    /** The store read again at the next frame (the app comes to the front: another app may have set it). */
    public static void reload() {
        sLevel = -2;
    }

    /**
     * What the shell is to hold, 0 to 1 or -1, for a frame whose topmost window that sets one has `window` as its
     * screenBrightness (-1 where none does): that, else the level set for every app, else -1 (the phone's own).
     */
    static float forFrame(float window) {
        if (window >= 0) return Math.min(1f, window);
        int live = sLive;
        if (live >= 0) return live / (float) MAX;
        int l = sLevel;
        if (l == -2) sLevel = l = mode() == 0 ? level() : -1;
        return l < 0 ? -1f : l / (float) MAX;
    }

    /**
     * SystemUI's brightness dialog (SHOW_BRIGHTNESS_DIALOG), over `over`: a slider at the screen's top, from the dimmest
     * Android allows to the brightest, at the level now; the screen follows it as it is dragged, and the level is kept when
     * it is let go, holding from then on (manual), as Android's.
     */
    public static void showDialog(android.app.Activity over) {
        if (over == null || over.isFinishing()) return;
        final android.app.Dialog d = new android.app.Dialog(over);
        d.requestWindowFeature(android.view.Window.FEATURE_NO_TITLE);
        float dp = over.getResources().getDisplayMetrics().density;
        android.widget.LinearLayout box = new android.widget.LinearLayout(over);
        box.setOrientation(android.widget.LinearLayout.HORIZONTAL);
        box.setGravity(android.view.Gravity.CENTER_VERTICAL);
        int pad = (int) (16 * dp);
        box.setPadding(pad, pad, pad, pad);
        android.widget.ImageView icon = new android.widget.ImageView(over);
        icon.setImageDrawable(sunIcon(over, (int) (24 * dp)));
        box.addView(icon, new android.widget.LinearLayout.LayoutParams((int) (24 * dp), (int) (24 * dp)));
        final android.widget.SeekBar bar = new android.widget.SeekBar(over);
        bar.setMax(MAX - MIN);
        bar.setProgress(Math.max(MIN, level()) - MIN);
        android.widget.LinearLayout.LayoutParams lp = new android.widget.LinearLayout.LayoutParams(0, android.view.ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        lp.leftMargin = pad;
        box.addView(bar, lp);
        bar.setOnSeekBarChangeListener(new android.widget.SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(android.widget.SeekBar s, int progress, boolean fromUser) {
                if (!fromUser) return;
                sLive = MIN + progress;
                ViewRoot.scheduleFrame();
            }
            @Override public void onStartTrackingTouch(android.widget.SeekBar s) {}
            @Override public void onStopTrackingTouch(android.widget.SeekBar s) {
                int at = MIN + s.getProgress();
                sLive = -1;
                store(at, true);
            }
        });
        d.setContentView(box);
        d.setCanceledOnTouchOutside(true);
        android.view.Window w = d.getWindow();
        if (w != null) {
            w.setGravity(android.view.Gravity.TOP);
            w.setLayout(android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.WRAP_CONTENT);
        }
        d.setOnDismissListener(x -> {
            if (sLive >= 0) {
                int at = sLive;
                sLive = -1;
                store(at, true);
            }
        });
        d.show();
    }

    /* SystemUI's brightness icon, drawn: a disc with eight rays, in the theme's text colour. */
    private static android.graphics.drawable.Drawable sunIcon(android.content.Context c, final int size) {
        android.content.res.TypedArray a = c.obtainStyledAttributes(new int[] { android.R.attr.textColorSecondary });
        final int color = a.getColor(0, 0xff757575);
        a.recycle();
        return new android.graphics.drawable.Drawable() {
            private final android.graphics.Paint p = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
            @Override public void draw(android.graphics.Canvas canvas) {
                android.graphics.Rect b = getBounds();
                float cx = b.exactCenterX(), cy = b.exactCenterY(), r = Math.min(b.width(), b.height()) / 2f;
                p.setColor(color);
                p.setStyle(android.graphics.Paint.Style.FILL);
                canvas.drawCircle(cx, cy, r * 0.42f, p);
                p.setStyle(android.graphics.Paint.Style.STROKE);
                p.setStrokeWidth(r * 0.14f);
                p.setStrokeCap(android.graphics.Paint.Cap.ROUND);
                for (int i = 0; i < 8; i++) {
                    double a = Math.PI * i / 4;
                    float cos = (float) Math.cos(a), sin = (float) Math.sin(a);
                    canvas.drawLine(cx + cos * r * 0.62f, cy + sin * r * 0.62f, cx + cos * r * 0.92f, cy + sin * r * 0.92f, p);
                }
            }
            @Override public int getIntrinsicWidth() { return size; }
            @Override public int getIntrinsicHeight() { return size; }
            @Override public void setAlpha(int alpha) { p.setAlpha(alpha); }
            @Override public void setColorFilter(android.graphics.ColorFilter cf) { p.setColorFilter(cf); }
            @Override public int getOpacity() { return android.graphics.PixelFormat.TRANSLUCENT; }
        };
    }
}
