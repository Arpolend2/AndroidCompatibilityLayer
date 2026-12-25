package org.megler.droid;

import android.app.Notification;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.view.KeyEvent;

/**
 * What keeps an app that plays going while it is out of sight: a foreground service in the app's own process (one class
 * a slot, as PlayerActivity's), started while the app's media session says it plays -- its notification with what plays
 * and the buttons the session allows, a partial wake lock and a Wi-Fi lock -- and let go of when it stops.
 *
 * Why. Android ranks a process with no activity in front and no foreground service a cached one, the first it ends when
 * memory runs short, and VK in Megler holds 700 MB: its music stopped a little after the screen went off or another app
 * came in front. A player of Android's own does the same (MediaBrowserService, startForeground).
 */
public class MediaKeeper extends Service {
    public static final class Slot0 extends MediaKeeper {}
    public static final class Slot1 extends MediaKeeper {}
    public static final class Slot2 extends MediaKeeper {}
    public static final class Slot3 extends MediaKeeper {}

    private static final String EXTRA_KEY = "org.megler.droid.KEY";
    private static final int NOTIFICATION = 0x6d67;
    // PlaybackState's states and actions (android.media.session.PlaybackState; API 21, so their numbers here)
    private static final int STATE_PLAYING = 3, STATE_FAST_FORWARDING = 4, STATE_REWINDING = 5, STATE_BUFFERING = 6,
        STATE_CONNECTING = 8, STATE_SKIPPING_TO_PREVIOUS = 9, STATE_SKIPPING_TO_NEXT = 10, STATE_SKIPPING_TO_QUEUE_ITEM = 11;
    private static final long ACTION_PAUSE = 2, ACTION_PLAY = 4, ACTION_SKIP_TO_PREVIOUS = 16, ACTION_SKIP_TO_NEXT = 32, ACTION_PLAY_PAUSE = 512;

    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    /* What the session said last (any thread writes, the main thread reads). */
    private static volatile int sState;
    private static volatile long sActions;
    private static volatile String sTitle, sArtist, sAlbum;
    private static volatile Bitmap sArt;
    /* The activity of this process's slot, and the intent it was started with (the notification brings it back). */
    private static volatile Class<?> sActivity;
    private static volatile Intent sLaunch;
    private static volatile Context sContext;
    private static boolean sRunning;

    private PowerManager.WakeLock wake;
    private WifiManager.WifiLock wifi;

    /** PlayerActivity, as it starts an app: the slot's activity, its intent and a context. */
    static void attach(Context context, Class<?> activity, Intent launch) {
        sContext = context.getApplicationContext();
        sActivity = activity;
        sLaunch = launch;
    }

    static boolean playing(int state) {
        return state == STATE_PLAYING || state == STATE_FAST_FORWARDING || state == STATE_REWINDING || state == STATE_BUFFERING
            || state == STATE_CONNECTING || state == STATE_SKIPPING_TO_PREVIOUS || state == STATE_SKIPPING_TO_NEXT
            || state == STATE_SKIPPING_TO_QUEUE_ITEM;
    }

    /** The session's state (from the app's thread): the service started, updated or ended. */
    static void state(int state, long actions) {
        boolean changed = state != sState || actions != sActions;
        sState = state;
        sActions = actions;
        if (changed) update();
    }

    /** What plays (from the app's thread). */
    static void metadata(String title, String artist, String album, int[] art, int w, int h) {
        Bitmap b = null;
        if (art != null && w > 0 && h > 0 && art.length >= w * h) {
            try { b = Bitmap.createBitmap(art, w, h, Bitmap.Config.ARGB_8888); } catch (RuntimeException e) { b = null; }
        }
        sTitle = title;
        sArtist = artist;
        sAlbum = album;
        sArt = b;
        update();
    }

    private static void update() {
        MAIN.post(new Runnable() {
            @Override public void run() {
                Context c = sContext;
                Class<?> service = service();
                if (c == null || service == null) return;
                int state = sState;
                if (!playing(state) && !sRunning) return;
                try {
                    c.startService(new Intent(c, service));
                } catch (RuntimeException e) {
                    android.util.Log.w("Megler", "media: the service that keeps the app playing cannot start: " + e);
                }
            }
        });
    }

    /* This process's slot's service: the activity's class name's slot. */
    private static Class<?> service() {
        Class<?> a = sActivity;
        if (a == null) return null;
        String n = a.getName();
        if (n.endsWith("$Slot0")) return Slot0.class;
        if (n.endsWith("$Slot1")) return Slot1.class;
        if (n.endsWith("$Slot2")) return Slot2.class;
        if (n.endsWith("$Slot3")) return Slot3.class;
        return null;
    }

    @Override public IBinder onBind(Intent intent) { return null; }

    @Override
    public void onCreate() {
        super.onCreate();
        sRunning = true;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        int key = intent != null ? intent.getIntExtra(EXTRA_KEY, 0) : 0;
        if (key != 0 && Native.loaded() && Native.running()) {
            Native.key(key, true, 0);
            Native.key(key, false, 0);
        }
        int state = sState;
        if (playing(state)) {
            startForeground(NOTIFICATION, notification(state));
            hold(true);
        } else if (state == 2) {
            // Paused: the notification stays, to play again from it; the process may be ended meanwhile, as Android's own.
            stopForeground(false);
            hold(false);
            ((android.app.NotificationManager) getSystemService(NOTIFICATION_SERVICE)).notify(NOTIFICATION, notification(state));
        } else {
            stopForeground(true);
            hold(false);
            stopSelf();
        }
        return START_NOT_STICKY;
    }

    @Override
    public void onDestroy() {
        hold(false);
        sRunning = false;
        super.onDestroy();
    }

    @Override
    public void onTaskRemoved(Intent rootIntent) {
        // The app's task swiped away: it ends, as Android ends an app's task and its player with it.
        stopForeground(true);
        hold(false);
        stopSelf();
        super.onTaskRemoved(rootIntent);
    }

    @SuppressWarnings("deprecation")
    private void hold(boolean on) {
        if (on) {
            if (wake == null) {
                wake = ((PowerManager) getSystemService(POWER_SERVICE)).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "Megler:media");
                wake.setReferenceCounted(false);
            }
            if (!wake.isHeld()) wake.acquire();
            try {
                if (wifi == null) {
                    WifiManager w = (WifiManager) getApplicationContext().getSystemService(WIFI_SERVICE);
                    if (w != null) {
                        wifi = w.createWifiLock(Build.VERSION.SDK_INT >= 12 ? WifiManager.WIFI_MODE_FULL_HIGH_PERF : WifiManager.WIFI_MODE_FULL, "Megler:media");
                        wifi.setReferenceCounted(false);
                    }
                }
                if (wifi != null && !wifi.isHeld()) wifi.acquire();
            } catch (RuntimeException e) {
                wifi = null;   // (no Wi-Fi on the device, or the lock refused: the app plays over what it has)
            }
        } else {
            if (wake != null && wake.isHeld()) wake.release();
            if (wifi != null && wifi.isHeld()) wifi.release();
        }
    }

    @SuppressWarnings("deprecation")
    private Notification notification(int state) {
        boolean playing = playing(state);
        long actions = sActions;
        String title = sTitle, artist = sArtist;
        if (title == null || title.isEmpty()) title = getString(R.string.app_name);
        Notification.Builder b = new Notification.Builder(this)
            .setSmallIcon(playing ? android.R.drawable.ic_media_play : android.R.drawable.ic_media_pause)
            .setContentTitle(title)
            .setContentText(artist != null ? artist : "")
            .setOngoing(playing)
            .setShowWhen(false);
        Bitmap art = sArt;
        if (art != null) b.setLargeIcon(art);
        Intent launch = sLaunch;
        Class<?> activity = sActivity;
        if (activity != null) {
            Intent open = launch != null ? new Intent(launch) : new Intent(this, activity);
            open.setClass(this, activity);
            open.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
            b.setContentIntent(PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_UPDATE_CURRENT));
        }
        int shown = 0;
        if ((actions & ACTION_SKIP_TO_PREVIOUS) != 0) {
            b.addAction(android.R.drawable.ic_media_previous, getString(R.string.media_previous), key(KeyEvent.KEYCODE_MEDIA_PREVIOUS));
            shown++;
        }
        if (playing) b.addAction(android.R.drawable.ic_media_pause, getString(R.string.media_pause), key(KeyEvent.KEYCODE_MEDIA_PAUSE));
        else b.addAction(android.R.drawable.ic_media_play, getString(R.string.media_play), key(KeyEvent.KEYCODE_MEDIA_PLAY));
        shown++;
        if ((actions & ACTION_SKIP_TO_NEXT) != 0) {
            b.addAction(android.R.drawable.ic_media_next, getString(R.string.media_next), key(KeyEvent.KEYCODE_MEDIA_NEXT));
            shown++;
        }
        if (Build.VERSION.SDK_INT >= 21) Api21.style(b, shown);
        return b.build();
    }

    private PendingIntent key(int code) {
        Intent i = new Intent(this, getClass()).putExtra(EXTRA_KEY, code);
        return PendingIntent.getService(this, code, i, PendingIntent.FLAG_UPDATE_CURRENT);
    }

    /* Android 5's media notification: the buttons shown in its small form too, seen on the lock screen. */
    private static final class Api21 {
        static void style(Notification.Builder b, int shown) {
            int[] compact = new int[Math.min(3, shown)];
            for (int i = 0; i < compact.length; i++) compact[i] = i;
            b.setStyle(new Notification.MediaStyle().setShowActionsInCompactView(compact));
            b.setVisibility(Notification.VISIBILITY_PUBLIC);
            b.setCategory(Notification.CATEGORY_TRANSPORT);
        }
    }
}
