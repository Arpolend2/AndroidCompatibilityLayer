package org.megler.droid;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.graphics.Bitmap;
import android.graphics.Rect;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewTreeObserver;
import android.view.Window;
import android.view.WindowManager;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.widget.Toast;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CountDownLatch;

/**
 * One app of Megler's, shown: its window is a SurfaceView the core draws into (jni/droid_window.c), the touches and keys
 * on it are the app's, and what the app asks of the phone (Native.Host) is done here. It runs in a process of its own,
 * one of the slots (Slot0 .. Slot3, :app0 .. :app3 in the manifest), which ends when the app does.
 */
public class PlayerActivity extends Activity implements Native.Host, SurfaceHolder.Callback {
    static final String EXTRA_PACKAGE = "org.megler.droid.PACKAGE";
    static final String EXTRA_ACTIVITY = "org.megler.droid.ACTIVITY";
    static final String EXTRA_SELFTEST = "org.megler.droid.SELFTEST";

    /** The four processes an app can run in. */
    public static final class Slot0 extends PlayerActivity {}
    public static final class Slot1 extends PlayerActivity {}
    public static final class Slot2 extends PlayerActivity {}
    public static final class Slot3 extends PlayerActivity {}

    /** Which app this process runs: one, for its life. */
    private static String runningPackage;

    private final Handler ui = new Handler(Looper.getMainLooper());
    private Library library;
    private Library.App app;
    private Profile profile;
    private AppView view;
    private float scale = 1;
    private int dpi, bufferWidth, bufferHeight;
    private boolean started, forcedOrientation;

    // keyboard
    private boolean keyboardWanted;
    private int keyboardKind, keyboardFlags, keyboardEnter;
    private int keyboardShownHeight;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        library = new Library(this);
        String pkg = getIntent().getStringExtra(EXTRA_PACKAGE);
        if (getIntent().getBooleanExtra(EXTRA_SELFTEST, false)) {
            selfTest();
            return;
        }
        app = pkg != null ? library.app(pkg) : null;
        if (app == null) {
            finish();
            return;
        }
        // The core loaded before anything here can call it -- a touch, a key, Back, the check below -- each a native
        // method that is no method until JNI_OnLoad has registered it (a fresh slot's process ended at Native.running()).
        if (!Native.load(this)) {
            fail(getString(R.string.error_core) + "\n" + Native.loadError());
            return;
        }
        if (runningPackage != null && !runningPackage.equals(pkg) && Native.loaded()) {
            // This slot's process runs another app: it is ended, and the app started again in a fresh one.
            Native.stop();
            library.launch(getApplicationContext(), pkg, getIntent().getStringExtra(EXTRA_ACTIVITY));
            finish();
            android.os.Process.killProcess(android.os.Process.myPid());
            return;
        }
        MediaKeeper.attach(this, getClass(), getIntent());
        profile = Profile.forApp(getFilesDir(), pkg);
        try {
            app.data().mkdirs();
            profile.apply(app.data());
        } catch (IOException e) {
            Toast.makeText(this, e.toString(), Toast.LENGTH_LONG).show();
        }
        scale = Math.max(0.25f, Math.min(1f, profile.integer("scale") / 100f));
        if (scale <= 0) scale = 1;
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        if (profile.bool("fullscreen")) getWindow().addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
        getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING | WindowManager.LayoutParams.SOFT_INPUT_STATE_HIDDEN);
        applyOrientation();
        setTitle(app.label);
        if (Build.VERSION.SDK_INT >= 21) Api21.task(this, app.label, library.icon(app));
        view = new AppView(this);
        setContentView(view);
        view.getHolder().addCallback(this);
        view.getViewTreeObserver().addOnGlobalLayoutListener(new ViewTreeObserver.OnGlobalLayoutListener() {
            @Override public void onGlobalLayout() { keyboardMeasure(); }
        });
        Native.host = this;
        if (Native.running() && getIntent().getStringExtra(EXTRA_ACTIVITY) != null) Native.startActivity(getIntent().getStringExtra(EXTRA_ACTIVITY));
    }

    private void applyOrientation() {
        String o = profile.str("orientation");
        forcedOrientation = !"app".equals(o);
        if ("portrait".equals(o)) setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT);
        else if ("landscape".equals(o)) setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        else if ("sensor".equals(o)) setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_FULL_SENSOR);
        else {
            // As the app's launcher activity asks in its manifest, until the app asks otherwise.
            String m = Library.json(Files.readText(new File(app.dir, "report.json"))).optString("orientation");
            if ("landscape".equals(m)) setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
            else if ("portrait".equals(m)) setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT);
        }
    }

    /** (Android 5.0's task description: the app's own name and icon in the recent apps.) */
    private static final class Api21 {
        @SuppressWarnings("deprecation")
        static void task(Activity a, String label, Bitmap icon) {
            a.setTaskDescription(new ActivityManager.TaskDescription(label, icon));
        }
    }

    // ------------------------------------------------------------ start

    private void start() {
        if (started) return;
        started = true;
        if (app.pkg.equals(runningPackage) && Native.loaded() && Native.running()) {
            // A new activity over the app this process runs already (the system made it again): it is shown, not started.
            Native.setSurface(bufferWidth, bufferHeight, dpi, rotation());
            Native.paused(false);
            return;
        }
        if (!Native.load(this)) {
            fail(getString(R.string.error_core) + "\n" + Native.loadError());
            return;
        }
        if (!"native-activity".equals(app.engine) && !"unity".equals(app.engine) && !library.hasRoot()) {
            fail(getString(R.string.error_no_root));
            return;
        }
        boolean ok = Native.init(app.data().getPath(), getApplicationInfo().nativeLibraryDir, library.storageDir().getPath(), app.log().getPath(),
                                 Build.VERSION.SDK_INT);
        if (!ok) {
            fail(getString(R.string.error_no_code));
            return;
        }
        runningPackage = app.pkg;
        String locale = profile.str("locale").trim();
        Native.setLocale(locale.length() > 0 ? locale : java.util.Locale.getDefault().toString().replace('_', '-'));
        Native.setTimezone(java.util.TimeZone.getDefault().getID());
        library.writeLauncher();
        /*
         * Google Play services, as the Windows player chooses them (player/Session.cpp): Google's own -- the app of the
         * library Megler's APK brings (Library.installBundled), with its splits -- else microG's published ones, where the
         * profile asks for microG or Google's own are not in the library; none where it asks for none. Google Play Store
         * always Google's own: with microG's its front page has no Android ID ("Server error"). And Google Services
         * Framework for every app.
         */
        String gms = null, gmsSplits = null;
        boolean playStore = "com.android.vending".equals(app.pkg);
        String want = playStore ? "google" : profile.str("gms");
        Library.App google = library.app("com.google.android.gms");
        File microg = library.microgApk(), gsf = library.gsfApk();
        if ("google".equals(want) && google != null && google.apk().isFile()) {
            gms = google.apk().getPath();
            if (google.hasSplits()) gmsSplits = google.splits().getPath();
        } else if (!"none".equals(want) && microg != null) {
            gms = microg.getPath();
        }
        android.util.Log.i("Megler", "player: Google Play services for " + app.pkg + ": " + (gms == null ? "none" : gms) +
                                         (gsf == null ? "; no Google Services Framework" : ""));
        if (!Native.run(app.apk().getPath(), app.hasSplits() ? app.splits().getPath() : null, library.rootDir().getPath(),
                        library.launcherDir().getPath(), gms, gmsSplits, gsf != null ? gsf.getPath() : null, bufferWidth, bufferHeight,
                        dpi, rotation(), Fonts.host(), !"none".equals(profile.str("gles")))) {
            fail(getString(R.string.error_start) + "\n" + Native.lastError());
        }
    }

    private void fail(String why) {
        new AlertDialog.Builder(this).setTitle(app != null ? app.label : getString(R.string.app_name)).setMessage(why)
            .setPositiveButton(android.R.string.ok, new DialogInterface.OnClickListener() {
                @Override public void onClick(DialogInterface d, int w) { end(); }
            })
            .setCancelable(false).show();
    }

    private void end() {
        finish();
        // (The process is the app's alone: it goes with it, so that the slot starts the next one clean.)
        ui.postDelayed(new Runnable() {
            @Override public void run() { android.os.Process.killProcess(android.os.Process.myPid()); }
        }, 400);
    }

    private int rotation() {
        int r = getWindowManager().getDefaultDisplay().getRotation();
        return r;
    }

    // --------------------------------------------------- the surface

    @Override public void surfaceCreated(SurfaceHolder holder) {}

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        bufferWidth = Math.max(1, Math.round(width * scale));
        bufferHeight = Math.max(1, Math.round(height * scale));
        int own = profile.integer("dpi");
        dpi = own > 0 ? Math.round(own * scale) : Math.max(80, Math.round(getResources().getDisplayMetrics().densityDpi * scale));
        if (!started) {
            // (The window's buffers have the app's size before the first picture comes.)
            if (Native.load(this)) Native.surfaceCreated(holder.getSurface());
            start();
        } else {
            Native.setSurface(bufferWidth, bufferHeight, dpi, rotation());
            Native.surfaceCreated(holder.getSurface());
        }
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        if (Native.loaded()) Native.surfaceDestroyed();
    }

    @Override
    protected void onResume() {
        super.onResume();
        Native.host = this;
        if (started) Native.paused(false);
    }

    @Override
    protected void onPause() {
        super.onPause();
        if (started) Native.paused(true);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (started) Native.focused(hasFocus);
    }

    @Override
    protected void onDestroy() {
        if (Native.host == this) Native.host = null;
        super.onDestroy();
    }

    // ------------------------------------------------------------ input

    @Override
    public void onBackPressed() {
        if (!started) {
            end();
            return;
        }
        // (The app's answer is waited for off the UI thread: an old phone's UI thread must not wait two seconds.)
        new Thread(new Runnable() {
            @Override public void run() {
                int r = Native.back();
                if (r == 1) {
                    ui.post(new Runnable() {
                        @Override public void run() { moveTaskToBack(true); }
                    });
                }
            }
        }, "megler-back").start();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int code = e.getKeyCode();
        if (!started || code == KeyEvent.KEYCODE_BACK || code == KeyEvent.KEYCODE_VOLUME_UP || code == KeyEvent.KEYCODE_VOLUME_DOWN
            || code == KeyEvent.KEYCODE_VOLUME_MUTE || code == KeyEvent.KEYCODE_HOME || code == KeyEvent.KEYCODE_POWER) {
            return super.dispatchKeyEvent(e);
        }
        if (e.getAction() == KeyEvent.ACTION_DOWN) Native.key(code, true, e.getMetaState());
        else if (e.getAction() == KeyEvent.ACTION_UP) Native.key(code, false, e.getMetaState());
        return true;
    }

    /** The app's window: its touches, its mouse, and the keyboard's text. */
    private final class AppView extends SurfaceView {
        AppView(Context c) {
            super(c);
            setFocusable(true);
            setFocusableInTouchMode(true);
        }

        @Override
        public boolean onTouchEvent(MotionEvent e) {
            if (!started) return true;
            int action = e.getActionMasked();
            switch (action) {
                case MotionEvent.ACTION_DOWN:
                case MotionEvent.ACTION_POINTER_DOWN: {
                    int i = e.getActionIndex();
                    Native.touch(0, e.getPointerId(i), e.getX(i) * scale, e.getY(i) * scale);
                    break;
                }
                case MotionEvent.ACTION_MOVE:
                    for (int i = 0; i < e.getPointerCount(); i++) Native.touch(1, e.getPointerId(i), e.getX(i) * scale, e.getY(i) * scale);
                    break;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_POINTER_UP: {
                    int i = e.getActionIndex();
                    Native.touch(2, e.getPointerId(i), e.getX(i) * scale, e.getY(i) * scale);
                    break;
                }
                case MotionEvent.ACTION_CANCEL:
                    for (int i = 0; i < e.getPointerCount(); i++) Native.touch(3, e.getPointerId(i), e.getX(i) * scale, e.getY(i) * scale);
                    break;
                default:
                    break;
            }
            return true;
        }

        @Override
        public boolean onGenericMotionEvent(MotionEvent e) {
            if (started && e.getActionMasked() == MotionEvent.ACTION_SCROLL) {
                Native.mouse(2, e.getX() * scale, e.getY() * scale, e.getAxisValue(MotionEvent.AXIS_VSCROLL));
                return true;
            }
            if (started && e.getActionMasked() == MotionEvent.ACTION_HOVER_MOVE) {
                Native.mouse(0, e.getX() * scale, e.getY() * scale, 0);
                return true;
            }
            return super.onGenericMotionEvent(e);
        }

        @Override public boolean onCheckIsTextEditor() { return keyboardWanted; }

        @Override
        public InputConnection onCreateInputConnection(EditorInfo info) {
            if (!keyboardWanted) return null;
            info.inputType = inputType(keyboardKind, keyboardFlags, keyboardEnter);
            info.imeOptions = imeOptions(keyboardEnter) | EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN;
            return new AppInput(this);
        }
    }

    private static int inputType(int kind, int flags, int enter) {
        int t;
        switch (kind) {
            case 1: t = InputType.TYPE_CLASS_NUMBER; break;
            case 2: t = InputType.TYPE_CLASS_PHONE; break;
            case 3: t = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_EMAIL_ADDRESS; break;
            case 4: t = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI; break;
            case 5: t = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD; break;
            case 6: t = InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_VARIATION_PASSWORD; break;
            case 7: t = InputType.TYPE_CLASS_DATETIME; break;
            default: t = InputType.TYPE_CLASS_TEXT; break;
        }
        if ((t & InputType.TYPE_MASK_CLASS) == InputType.TYPE_CLASS_TEXT) {
            if ((flags & 1) != 0 || enter == 1) t |= InputType.TYPE_TEXT_FLAG_MULTI_LINE;
            if ((flags & 2) != 0) t |= InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
            if ((flags & 4) != 0) t |= InputType.TYPE_TEXT_FLAG_CAP_SENTENCES;
            if ((flags & 8) != 0) t |= InputType.TYPE_TEXT_FLAG_CAP_WORDS;
            if ((flags & 16) != 0) t |= InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS;
        } else if ((t & InputType.TYPE_MASK_CLASS) == InputType.TYPE_CLASS_NUMBER) {
            if ((flags & 32) != 0) t |= InputType.TYPE_NUMBER_FLAG_SIGNED;
            if ((flags & 64) != 0) t |= InputType.TYPE_NUMBER_FLAG_DECIMAL;
        }
        return t;
    }

    private static int imeOptions(int enter) {
        switch (enter) {
            case 1: return EditorInfo.IME_ACTION_NONE;
            case 2: return EditorInfo.IME_ACTION_GO;
            case 3: return EditorInfo.IME_ACTION_SEARCH;
            case 4: return EditorInfo.IME_ACTION_SEND;
            case 5: return EditorInfo.IME_ACTION_NEXT;
            case 6: return EditorInfo.IME_ACTION_PREVIOUS;
            default: return EditorInfo.IME_ACTION_DONE;
        }
    }

    /**
     * The keyboard's text to the app's field (megler_text_commit, megler_text_key). What the keyboard is still composing
     * is typed as it goes and taken back as it changes, so that the field shows it as on Android.
     */
    private final class AppInput extends BaseInputConnection {
        private int composing; // code points typed of the text being composed

        AppInput(View v) { super(v, false); }

        private void unCompose() {
            for (; composing > 0; composing--) Native.textKey(1);
        }

        @Override
        public boolean commitText(CharSequence text, int newCursorPosition) {
            unCompose();
            if (text.length() > 0) Native.textCommit(text.toString());
            return true;
        }

        @Override
        public boolean setComposingText(CharSequence text, int newCursorPosition) {
            unCompose();
            String s = text.toString();
            if (s.length() > 0) Native.textCommit(s);
            composing = s.codePointCount(0, s.length());
            return true;
        }

        @Override
        public boolean finishComposingText() {
            composing = 0;
            return true;
        }

        @Override
        public boolean deleteSurroundingText(int before, int after) {
            unCompose();
            for (int i = 0; i < before; i++) Native.textKey(1);
            for (int i = 0; i < after; i++) Native.textKey(3);
            return true;
        }

        @Override
        public boolean performEditorAction(int action) {
            composing = 0;
            Native.textKey(2);
            return true;
        }

        @Override
        public boolean sendKeyEvent(KeyEvent e) {
            if (e.getAction() != KeyEvent.ACTION_DOWN) return true;
            composing = 0;
            switch (e.getKeyCode()) {
                case KeyEvent.KEYCODE_DEL: Native.textKey(1); return true;
                case KeyEvent.KEYCODE_ENTER: Native.textKey(2); return true;
                case KeyEvent.KEYCODE_FORWARD_DEL: Native.textKey(3); return true;
                case KeyEvent.KEYCODE_DPAD_LEFT: Native.textKey(4); return true;
                case KeyEvent.KEYCODE_DPAD_RIGHT: Native.textKey(5); return true;
                case KeyEvent.KEYCODE_DPAD_UP: Native.textKey(6); return true;
                case KeyEvent.KEYCODE_DPAD_DOWN: Native.textKey(7); return true;
                case KeyEvent.KEYCODE_MOVE_HOME: Native.textKey(8); return true;
                case KeyEvent.KEYCODE_MOVE_END: Native.textKey(9); return true;
                default:
                    int c = e.getUnicodeChar();
                    if (c > 0) Native.textCommit(new String(Character.toChars(c)));
                    return true;
            }
        }
    }

    private void keyboardMeasure() {
        Rect r = new Rect();
        view.getWindowVisibleDisplayFrame(r);
        int[] at = new int[2];
        view.getLocationOnScreen(at);
        int covered = Math.max(0, at[1] + view.getHeight() - r.bottom);
        // (Less than a tenth of the view is a bar, not a keyboard.)
        if (covered < view.getHeight() / 10) covered = 0;
        if (covered != keyboardShownHeight) {
            boolean closed = keyboardShownHeight > 0 && covered == 0;
            keyboardShownHeight = covered;
            if (started) {
                Native.keyboardHeight(Math.round(covered * scale));
                if (closed && keyboardWanted) {
                    keyboardWanted = false;
                    Native.keyboardClosed();
                }
            }
        }
    }

    // ------------------------------------- what the app asks (Native.Host)

    @Override
    public void keyboard(final boolean show, final int kind, final int flags, final int enter) {
        ui.post(new Runnable() {
            @Override public void run() {
                InputMethodManager imm = (InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
                if (show) {
                    boolean again = (flags & 128) != 0 && keyboardWanted;
                    keyboardWanted = true;
                    if (!again) {
                        keyboardKind = kind;
                        keyboardFlags = flags;
                        keyboardEnter = enter;
                        view.requestFocus();
                        imm.restartInput(view);
                    }
                    imm.showSoftInput(view, 0);
                } else {
                    keyboardWanted = false;
                    imm.hideSoftInputFromWindow(view.getWindowToken(), 0);
                    imm.restartInput(view);
                }
            }
        });
    }

    @Override
    public void orientation(final int requested) {
        if (forcedOrientation) return;
        ui.post(new Runnable() {
            // (Megler's MEGLER_ORIENTATION_* are Android's SCREEN_ORIENTATION_* numbers; LOCKED needs Android 4.3.)
            @Override public void run() { setRequestedOrientation(requested); }
        });
    }

    @Override
    public void keepAwake(final boolean on) {
        ui.post(new Runnable() {
            @Override public void run() {
                if (on) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            }
        });
    }

    @Override
    public void bars(final int bars) {
        ui.post(new Runnable() {
            @Override public void run() {
                boolean status = (bars & 1) != 0 || profile.bool("fullscreen");
                if (status) getWindow().addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
                else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
                int ui = 0;
                if ((bars & 2) != 0) {
                    ui = View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION;
                    if (Build.VERSION.SDK_INT >= 19) ui |= View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY;
                }
                view.setSystemUiVisibility(ui);
            }
        });
    }

    @Override
    public void openUrl(final String uri) {
        ui.post(new Runnable() {
            @Override public void run() {
                String u = uri.startsWith("market://") ? "https://play.google.com/store/apps/" + uri.substring("market://".length()) : uri;
                try {
                    startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(u)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
                } catch (ActivityNotFoundException e) {
                    Toast.makeText(PlayerActivity.this, u, Toast.LENGTH_LONG).show();
                }
            }
        });
    }

    @Override
    public void shareText(final String text, final String subject) {
        ui.post(new Runnable() {
            @Override public void run() {
                Intent i = new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, text);
                if (subject != null) i.putExtra(Intent.EXTRA_SUBJECT, subject);
                startActivity(Intent.createChooser(i, null).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            }
        });
    }

    @Override
    public boolean launchApp(final String pkg, final String activity) {
        // Another app of Megler's starts in its own slot; one of the phone's own, as the phone starts it.
        if (library.app(pkg) != null) {
            ui.post(new Runnable() {
                @Override public void run() { library.launch(PlayerActivity.this, pkg, activity); }
            });
            return true;
        }
        Intent i = getPackageManager().getLaunchIntentForPackage(pkg);
        if (i == null) return false;
        startActivity(i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        return true;
    }

    @Override
    public boolean installApk(final String path, final String name) {
        new Thread(new Runnable() {
            @Override public void run() {
                String msg;
                try {
                    File f = new File(path);
                    if (f.isDirectory()) {
                        // A session's APKs: the base and its splits, as a bundle the core unpacks.
                        throw new IOException(getString(R.string.error_install_session));
                    }
                    msg = getString(R.string.installed, library.installFile(f, name));
                } catch (IOException e) {
                    msg = e.getMessage();
                }
                final String m = msg;
                ui.post(new Runnable() {
                    @Override public void run() { Toast.makeText(PlayerActivity.this, m, Toast.LENGTH_LONG).show(); }
                });
            }
        }, "megler-install").start();
        return true;
    }

    /** MEGLER_PERMISSION_*: what the profile says, or the user when it says ask. */
    @Override
    public int permission(final String group, boolean ask) {
        String policy = profile.str("permissions");
        if ("grant".equals(policy)) return 1;
        if ("deny".equals(policy)) return 3;
        File answers = new File(app.dir, "permissions.txt");
        for (String line : Files.readText(answers).split("\n")) {
            if (line.startsWith(group + "=")) {
                try { return Integer.parseInt(line.substring(group.length() + 1).trim()); } catch (NumberFormatException ignored) {}
            }
        }
        if (!ask) return 0;
        final int[] answer = { 2 };
        final CountDownLatch done = new CountDownLatch(1);
        ui.post(new Runnable() {
            @Override public void run() {
                new AlertDialog.Builder(PlayerActivity.this).setTitle(app.label).setMessage(getString(R.string.permission_ask, group))
                    .setPositiveButton(R.string.allow, new DialogInterface.OnClickListener() {
                        @Override public void onClick(DialogInterface d, int w) { answer[0] = 1; }
                    })
                    .setNegativeButton(R.string.deny, null)
                    .setOnDismissListener(new DialogInterface.OnDismissListener() {
                        @Override public void onDismiss(DialogInterface d) { done.countDown(); }
                    })
                    .show();
            }
        });
        try {
            done.await();
        } catch (InterruptedException e) {
            return 0;
        }
        try {
            Files.writeText(answers, Files.readText(answers) + group + "=" + answer[0] + "\n");
        } catch (IOException ignored) {
        }
        return answer[0];
    }

    @Override
    public void exited(final int status, final String reason) {
        ui.post(new Runnable() {
            @Override public void run() {
                if (reason != null) Toast.makeText(PlayerActivity.this, reason, Toast.LENGTH_LONG).show();
                end();
            }
        });
    }

    // -------------------------------------------------------- self-test

    /** An assets folder, and the folders in it, copied into `to`. */
    private void unpackAssets(String from, File to) {
        try {
            String[] names = getAssets().list(from);
            if (names == null) return;
            to.mkdirs();
            for (String n : names) {
                String path = from + "/" + n;
                String[] kids = getAssets().list(path);
                if (kids != null && kids.length > 0) {
                    unpackAssets(path, new File(to, n));
                    continue;
                }
                java.io.InputStream in = getAssets().open(path);
                try { Files.copyTo(in, new File(to, n)); } finally { in.close(); }
            }
        } catch (IOException ignored) {
        }
    }

    /** The core's own checks on this phone (megler_selftest), in this slot's process: its lines on the screen and in the log. */
    private void selfTest() {
        final android.widget.TextView text = new android.widget.TextView(this);
        text.setTextIsSelectable(true);
        text.setPadding(16, 16, 16, 16);
        android.widget.ScrollView scroll = new android.widget.ScrollView(this);
        scroll.addView(text);
        setContentView(scroll);
        text.setText(R.string.selftest_running);
        new Thread(new Runnable() {
            @Override public void run() {
                File data = new File(getFilesDir(), "selftest");
                Files.deleteTree(data);
                data.mkdirs();
                // (Its log where the phone's owner and adb can take it, Android/data/org.megler.droid/files, even when
                // the self-test ends the process: else in its own folder.)
                File ext = getExternalFilesDir(null);
                final File log = ext != null && (ext.isDirectory() || ext.mkdirs()) ? new File(ext, "selftest.log") : new File(data, "megler.log");
                log.delete();
                String result;
                if (!Native.load(PlayerActivity.this)) {
                    result = Native.loadError();
                } else {
                    // The core's tests read their guest libraries and DEX files from <package>/selftest: the APK's, of
                    // this library's ABI (tools/build-android-apk.sh), unpacked here.
                    File pkg = new File(data, "package");
                    File libs = new File(pkg, "selftest");
                    unpackAssets("selftest/" + Native.abi(), libs);
                    unpackAssets("selftest/dvm", new File(libs, "dvm"));
                    Native.init(data.getPath(), pkg.getPath(), library.storageDir().getPath(), log.getPath(), Build.VERSION.SDK_INT);
                    int failed = Native.selfTest();
                    result = getString(R.string.selftest_done, failed) + "\n\n" + Files.readText(log);
                }
                final String r = result;
                ui.post(new Runnable() {
                    @Override public void run() { text.setText(r); }
                });
            }
        }, "megler-selftest").start();
    }
}
