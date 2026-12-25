package android.media;

/**
 * Volumes and focus: the app always has focus.
 * The media volume -- STREAM_MUSIC and the streams Android keeps with it on a phone (its STREAM_VOLUME_ALIAS_DEFAULT: the
 * speech's, STREAM_TTS, and accessibility's) -- is Windows' volume, the one the phone's volume keys and Windows' own slider
 * move (megler_set_media_volume, the shell's player/WindowsVolume.h): an app reads where Windows' stands, in Android's 15
 * steps, and is told when it moves as Android tells it (VOLUME_CHANGED_ACTION, its media sessions' controllers); an app
 * that sets it (a video player's swipe, Android's Settings' slider) sets Windows', where Windows lets it; and the mixer plays
 * those streams as loud as Windows has them, no quieter. Before December 2026 it was a volume of Megler's own, kept for every app
 * and applied by the mixer under Windows': one app, or Android's Settings, that left it low left every app quiet, and the
 * phone's keys, which are Windows', could not raise it -- a user's apps were quiet until he raised it in Android's Settings.
 * Where Windows' volume can be read but not set (Windows 10 Mobile: the phone's Media + apps volume is the phone's alone), an
 * app that lowers it is quieter itself, and only until Windows' volume next moves; where it cannot be followed at all, the
 * media volume is each app's own, at its highest as the app starts. Neither is kept for other apps.
 * The other streams' volumes are the phone's, every app's, as Android's are its audio service's: kept in the store all of
 * Megler's packages share (megler.Defaults) under Android's own names (Settings.System.VOLUME_RING...), the maximum until
 * set, and set by any app as on Android (Android's own Settings' sliders among them), VOLUME_CHANGED_ACTION sent. The mixer
 * plays every voice of such a stream at that stream's volume (megler.Audio.streamGain), besides the voice's own, in every
 * app's process: told as its first sound is made, and again as the store's watcher or the app's coming to the front sees
 * another app's change (megler.PhoneSettings). Windows' own volume stays over it all.
 * Where a call's sound goes is the app's: in MODE_IN_COMMUNICATION or MODE_IN_CALL, or with a communication device set, to
 * the earpiece, or the loudspeaker when setSpeakerphoneOn or setCommunicationDevice says so; otherwise where sound always
 * goes. The shell is told each change (megler.Native.audioRoute, megler_audio_host.route), and routes the phone's sound so.
 * The devices are the phone's own and the output Windows plays to now, headphones or Bluetooth among them, with Android's
 * callbacks and broadcasts when it changes (megler.AudioOutput).
 */
public class AudioManager {
    public static final int STREAM_VOICE_CALL = 0, STREAM_SYSTEM = 1, STREAM_RING = 2, STREAM_MUSIC = 3, STREAM_ALARM = 4, STREAM_NOTIFICATION = 5, STREAM_DTMF = 8, STREAM_ACCESSIBILITY = 10, USE_DEFAULT_STREAM_TYPE = Integer.MIN_VALUE;
    public static final int AUDIOFOCUS_NONE = 0, AUDIOFOCUS_GAIN = 1, AUDIOFOCUS_GAIN_TRANSIENT = 2, AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK = 3, AUDIOFOCUS_GAIN_TRANSIENT_EXCLUSIVE = 4,
        AUDIOFOCUS_LOSS = -1, AUDIOFOCUS_LOSS_TRANSIENT = -2, AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK = -3, AUDIOFOCUS_REQUEST_FAILED = 0, AUDIOFOCUS_REQUEST_GRANTED = 1, AUDIOFOCUS_REQUEST_DELAYED = 2;
    public static final int RINGER_MODE_SILENT = 0, RINGER_MODE_VIBRATE = 1, RINGER_MODE_NORMAL = 2;
    public static final int ADJUST_RAISE = 1, ADJUST_LOWER = -1, ADJUST_SAME = 0, ADJUST_MUTE = -100, ADJUST_UNMUTE = 100, ADJUST_TOGGLE_MUTE = 101;
    public static final int FLAG_SHOW_UI = 1, FLAG_ALLOW_RINGER_MODES = 2, FLAG_PLAY_SOUND = 4, FLAG_REMOVE_SOUND_AND_VIBRATE = 8, FLAG_VIBRATE = 16;
    public static final int MODE_INVALID = -2, MODE_CURRENT = -1, MODE_NORMAL = 0, MODE_RINGTONE = 1, MODE_IN_CALL = 2, MODE_IN_COMMUNICATION = 3;
    public static final int FX_KEY_CLICK = 0, FX_FOCUS_NAVIGATION_UP = 1, FX_FOCUS_NAVIGATION_DOWN = 2, FX_FOCUS_NAVIGATION_LEFT = 3, FX_FOCUS_NAVIGATION_RIGHT = 4, FX_KEYPRESS_STANDARD = 5, FX_KEYPRESS_SPACEBAR = 6, FX_KEYPRESS_DELETE = 7, FX_KEYPRESS_RETURN = 8, FX_KEYPRESS_INVALID = 9;
    public static final int GET_DEVICES_INPUTS = 1, GET_DEVICES_OUTPUTS = 2, GET_DEVICES_ALL = 3, ERROR = -1, SUCCESS = 0, AUDIO_SESSION_ID_GENERATE = 0;
    public static final String ACTION_AUDIO_BECOMING_NOISY = "android.media.AUDIO_BECOMING_NOISY", ACTION_HEADSET_PLUG = "android.intent.action.HEADSET_PLUG";
    public static final String PROPERTY_OUTPUT_SAMPLE_RATE = "android.media.property.OUTPUT_SAMPLE_RATE", PROPERTY_OUTPUT_FRAMES_PER_BUFFER = "android.media.property.OUTPUT_FRAMES_PER_BUFFER", PROPERTY_SUPPORT_AUDIO_SOURCE_UNPROCESSED = "android.media.property.SUPPORT_AUDIO_SOURCE_UNPROCESSED";
    public interface OnAudioFocusChangeListener { void onAudioFocusChange(int focusChange); }
    public static abstract class AudioPlaybackCallback { public void onPlaybackConfigChanged(java.util.List<?> configs) {} }
    /* Settings.System's names of the streams' volumes, by stream (VOLUME_SETTINGS_INT); the steps of each, 0 to MAX_VOLUME. */
    private static final String[] VOLUME_KEYS = { "volume_voice", "volume_system", "volume_ring", "volume_music", "volume_alarm",
        "volume_notification", "volume_bluetooth_sco", "volume_system_enforced", "volume_dtmf", "volume_tts", "volume_accessibility" };
    private static final int MAX_VOLUME = 15;
    /*
     * A volume of 0 kept in the store is the app's deliberate silence only when a mark beside it says so (ZERO_MARK, written
     * with it by setStreamVolume since 0.1.0.886). One without the mark was written before, where ADJUST_MUTE set the stream
     * to 0 for every app and ADJUST_UNMUTE never gave it back: users' music stayed silent in every app (Spotify, MTS Music),
     * and on Windows 10 Mobile nothing raises an Android stream's volume again -- the phone's keys are Windows'. That 0 is
     * taken out once, as it is first read, and the stream is at its highest again.
     */
    private static final String ZERO_MARK = "megler.zero.";
    /** The streams whose volume is the media volume, Windows' (the header): music, speech (STREAM_TTS) and accessibility. */
    private static boolean media(int s) { return s == STREAM_MUSIC || s == STREAM_TTS || s == STREAM_ACCESSIBILITY; }
    private static final int[] MEDIA_STREAMS = { STREAM_MUSIC, AudioManager.STREAM_TTS, STREAM_ACCESSIBILITY };
    /*
     * Windows' volume as this process last read it (Native.mediaVolume, megler_set_media_volume): whether it is followed at
     * all, where it stands (0 to 1), muted, and whether Windows lets an app set it -- not after Windows refused once
     * (sSetRefused). Read as the app first asks, then at each change the core tells of (meglerWindowsVolume).
     */
    private static boolean sWindowsRead, sFollowed, sWindowsMuted, sSettable, sSetRefused;
    private static float sLevel;
    /*
     * The media volume this app set itself where Windows' cannot be set (or followed at all): its own, in its own mixer, and
     * no other app's; -1 for none. Where Windows' is followed, it is never above Windows' and goes as Windows' next moves.
     */
    private static int sOwnMedia = -1;
    private static boolean sOwnSaid;
    private static int windowsStep() { return Math.max(0, Math.min(MAX_VOLUME, Math.round(sLevel * MAX_VOLUME))); }
    /** Windows' volume read again from the core; the first time, the media volume an older Megler kept for every app is taken out. */
    private static synchronized void readWindows() {
        float[] v = megler.Native.mediaVolume();
        boolean first = !sWindowsRead;
        sWindowsRead = true;
        sFollowed = v != null && v.length >= 4 && v[0] != 0;
        sLevel = sFollowed ? Math.max(0f, Math.min(1f, v[1])) : 1f;
        sWindowsMuted = sFollowed && v[2] != 0;
        sSettable = sFollowed && v[3] != 0 && !sSetRefused;
        if (!first) return;
        android.util.Log.i("Megler", !sFollowed ? "the media volume is this app's own (Windows' volume is not followed here), " + MAX_VOLUME + " of " + MAX_VOLUME
                : "the media volume is Windows': " + windowsStep() + " of " + MAX_VOLUME + (sWindowsMuted ? ", muted" : "")
                        + (sSettable ? ", which an app sets" : ", which Windows doesn't let an app set: one that lowers it is quieter itself until Windows' volume moves"));
        // (A volume kept for every app by an older Megler -- volume_music 5 left by an app or by Android's Settings, which kept
        // every app quiet -- is used no more; taken out of the store once, so that nothing reads it again.)
        for (int s : MEDIA_STREAMS) {
            String kept = megler.Defaults.get(VOLUME_KEYS[s]);
            if (kept == null && megler.Defaults.get(ZERO_MARK + VOLUME_KEYS[s]) == null) continue;
            megler.Defaults.set(VOLUME_KEYS[s], null);
            megler.Defaults.set(ZERO_MARK + VOLUME_KEYS[s], null);
            if (kept != null)
                android.util.Log.i("Megler", "stream " + s + " (" + VOLUME_KEYS[s] + ") was kept at " + kept + " of " + MAX_VOLUME
                        + " for every app by an older Megler: not used any more, the media volume is Windows'");
        }
    }
    /** The media volume, its mute aside: Windows' where it is followed (or the app's own below it), else the app's own. */
    private static synchronized int mediaVolume() {
        if (!sWindowsRead) readWindows();
        if (!sFollowed) return sOwnMedia >= 0 ? sOwnMedia : MAX_VOLUME;
        int w = windowsStep();
        return sOwnMedia >= 0 && sOwnMedia < w ? sOwnMedia : w;
    }
    /** The gain of a media stream in this app's mixer: none taken off where Windows' is the volume (it applies it itself), only the app's own lowering. */
    private static synchronized float mediaGain() {
        if (!sWindowsRead) readWindows();
        if (sOwnMedia < 0) return 1f;
        if (!sFollowed) return gain(sOwnMedia);
        int w = windowsStep();
        return sOwnMedia < w ? gain(sOwnMedia) / gain(w) : 1f;
    }
    private static int volume(int s) {
        if (s < 0 || s >= VOLUME_KEYS.length) return MAX_VOLUME;
        if (media(s)) return mediaVolume();
        String v = megler.Defaults.get(VOLUME_KEYS[s]);
        int step;
        try {
            step = v != null ? Math.max(0, Math.min(MAX_VOLUME, Integer.parseInt(v.trim()))) : MAX_VOLUME;
        } catch (NumberFormatException e) {
            return MAX_VOLUME;
        }
        if (step == 0 && megler.Defaults.get(ZERO_MARK + VOLUME_KEYS[s]) == null) {
            megler.Defaults.set(VOLUME_KEYS[s], null);
            android.util.Log.i("Megler", "stream " + s + " (" + VOLUME_KEYS[s] + ") was left at 0 by an older Megler (a mute never undone): at its highest again for every app");
            return MAX_VOLUME;
        }
        return step;
    }
    /* A step as a gain: 48 dB from the lowest step to the highest, as a phone's volume curve goes; silence at 0. */
    private static float gain(int step) {
        return step <= 0 ? 0f : (float) Math.pow(10, -48 * (1 - step / (double) MAX_VOLUME) / 20);
    }
    /*
     * Streams muted by this process (adjustStreamVolume's ADJUST_MUTE, ADJUST_TOGGLE_MUTE): silent, their volumes kept, as
     * Android's audio service keeps a stream's index under its mute. ADJUST_MUTE set the volume to 0 for every app and for
     * good, and ADJUST_UNMUTE, a +0, gave nothing back: an app that muted its video and unmuted it left every app's music
     * silent. (This process's own, not the phone's: Android's volume keys, which unmute there, are Windows' here.)
     */
    private static final boolean[] sMuted = new boolean[VOLUME_KEYS.length];
    private static float streamGain(int s) { return sMuted[s] ? 0f : media(s) ? mediaGain() : gain(volume(s)); }
    /** Whether a stream is muted: by this app, or -- a media stream -- by Windows. */
    private static synchronized boolean muted(int s) {
        if (s < 0 || s >= VOLUME_KEYS.length) return false;
        if (sMuted[s]) return true;
        if (!media(s)) return false;
        if (!sWindowsRead) readWindows();
        return sFollowed && sWindowsMuted;
    }
    /** Every stream's volume given to this process's mixer again (megler.PhoneSettings: another app changed one). */
    public static void meglerApplyVolumes() {
        for (int s = 0; s < VOLUME_KEYS.length; s++) megler.Audio.streamGain(s, streamGain(s));
        // (Said the first time, when one is below its highest: a stream another app or Android's Settings left low is every
        // app's, and the phone's volume keys, which are Windows', do not raise it. Not the media streams, which are Windows'.)
        synchronized (AudioManager.class) {
            if (sVolumesSaid) return;
            sVolumesSaid = true;
        }
        StringBuilder low = new StringBuilder();
        for (int s = 0; s < VOLUME_KEYS.length; s++) {
            if (media(s)) continue;
            int v = volume(s);
            if (v < MAX_VOLUME) low.append(low.length() > 0 ? ", " : "").append(VOLUME_KEYS[s]).append(' ').append(v).append(" of ").append(MAX_VOLUME);
        }
        if (low.length() > 0) android.util.Log.i("Megler", "streams' volumes below their highest, for every app: " + low);
    }
    private static boolean sVolumesSaid;
    // (A media stream is muted with the others it is one volume with: STREAM_MUSIC muted is the speech's muted too.)
    private static void mute(int s, boolean on) {
        if (s < 0 || s >= VOLUME_KEYS.length || sMuted[s] == on) return;
        for (int m : media(s) ? MEDIA_STREAMS : new int[] { s }) {
            sMuted[m] = on;
            megler.Audio.streamGain(m, streamGain(m));
        }
        android.util.Log.i("Megler", "stream " + s + " (" + VOLUME_KEYS[s] + ") " + (on ? "muted" : "unmuted") + " by this app, its volume " + volume(s) + " of " + MAX_VOLUME);
    }
    private static boolean sSounding;
    /** The app makes a sound (an AudioTrack, a MediaPlayer, a SoundPool): its mixer takes the volumes, and the store is watched. */
    public static void meglerSounding() {
        synchronized (AudioManager.class) {
            if (sSounding) return;
            sSounding = true;
        }
        meglerApplyVolumes();
        android.provider.Settings.meglerWatch();
    }
    /** Android's stream of what plays with these attributes (AudioAttributes' usage), as Android maps it. */
    public static int meglerStreamOf(AudioAttributes a) {
        if (a == null) return STREAM_MUSIC;
        switch (a.getUsage()) {
            case 2: return STREAM_VOICE_CALL;                                   /* USAGE_VOICE_COMMUNICATION */
            case 4: return STREAM_ALARM;                                        /* USAGE_ALARM */
            case 6: return STREAM_RING;                                         /* USAGE_NOTIFICATION_RINGTONE */
            case 5: case 7: case 8: case 9: case 10: return STREAM_NOTIFICATION; /* USAGE_NOTIFICATION and its kinds */
            case 13: return STREAM_SYSTEM;                                      /* USAGE_ASSISTANCE_SONIFICATION */
            default: return STREAM_MUSIC;
        }
    }
    private static int sMode = MODE_NORMAL, sSession = 1;
    private static boolean sSpeakerphone, sCommunicationSet;
    private static int sRoute;

    /* The route for what the app has said: 0 as ever, 1 the earpiece, 2 the loudspeaker; told when it changes. */
    private static synchronized void meglerRoute() {
        boolean call = sMode == MODE_IN_CALL || sMode == MODE_IN_COMMUNICATION || sCommunicationSet;
        int route = !call ? 0 : sSpeakerphone ? 2 : 1;
        if (route == sRoute) return;
        sRoute = route;
        megler.Native.audioRoute(route);
    }
    public AudioManager() {}
    public AudioManager(android.content.Context c) {}
    /* A stream's volume, 0 while it is muted -- "by convention", as Android's audio service answers it. */
    public int getStreamVolume(int s) { return muted(s) ? 0 : volume(s); }
    public int getStreamMaxVolume(int s) { return MAX_VOLUME; }
    public int getStreamMinVolume(int s) { return 0; }
    /* The volume a stream had before it was muted (Android's Settings' sliders start there): its volume, the mute aside. */
    public int getLastAudibleStreamVolume(int s) {
        return volume(s);
    }
    public float getStreamVolumeDb(int s, int i, int d) { return 0; }
    public void setStreamVolume(int s, int v, int f) {
        if (s < 0 || s >= VOLUME_KEYS.length) return;
        if (media(s)) { setMediaVolume(v); return; }
        int was = volume(s), now = Math.max(0, Math.min(MAX_VOLUME, v));
        if (now > 0) mute(s, false);           /* (a volume set above silence unmutes, as on Android) */
        if (now == was) return;
        // (the mark first: a 0 without it is taken for an older Megler's, volume() above)
        megler.Defaults.set(ZERO_MARK + VOLUME_KEYS[s], now == 0 ? "1" : null);
        megler.Defaults.set(VOLUME_KEYS[s], now == MAX_VOLUME ? null : Integer.toString(now));
        megler.Audio.streamGain(s, streamGain(s));
        android.util.Log.i("Megler", "the volume of stream " + s + " (" + VOLUME_KEYS[s] + ") for every app: " + now + " of " + MAX_VOLUME);
        tell(new int[] { s }, new int[] { was }, null, s);
    }
    /*
     * The media volume set by the app (setStreamVolume, adjustStreamVolume, a local media session's controller): Windows'
     * volume, where Windows lets an app set it -- above silence it is unmuted too, as Android unmutes a stream set so;
     * otherwise this app's own, below Windows' where Windows' is followed (megler_set_media_volume).
     */
    private static void setMediaVolume(int v) {
        int now = Math.max(0, Math.min(MAX_VOLUME, v));
        int[] was = new int[MEDIA_STREAMS.length];
        boolean[] mutedBefore = new boolean[MEDIA_STREAMS.length];
        for (int k = 0; k < MEDIA_STREAMS.length; k++) {
            was[k] = volume(MEDIA_STREAMS[k]);
            mutedBefore[k] = muted(MEDIA_STREAMS[k]);
        }
        if (now > 0) mute(STREAM_MUSIC, false);           /* (a volume set above silence unmutes, as on Android) */
        boolean windows, unmute, took = false;
        synchronized (AudioManager.class) {
            if (!sWindowsRead) readWindows();
            windows = sFollowed && sSettable;
            unmute = windows && now > 0 && sWindowsMuted;
        }
        if (now == was[0] && !unmute) return;
        if (windows) {
            took = megler.Native.setMediaVolume(now / (float) MAX_VOLUME, unmute ? 0 : -1);
            synchronized (AudioManager.class) {
                if (took) {
                    // (As Windows has it now; its own word of the change comes after, and is then no news.)
                    sLevel = now / (float) MAX_VOLUME;
                    if (unmute) sWindowsMuted = false;
                    sOwnMedia = -1;
                } else {
                    // Windows refused (it said it could be set): this app's own from now on.
                    sSetRefused = true;
                    sSettable = false;
                }
            }
            if (!took) android.util.Log.w("Megler", "Windows didn't take the media volume " + now + " of " + MAX_VOLUME + ": it is this app's own from now on");
        }
        if (!took) {
            boolean refused;
            synchronized (AudioManager.class) {
                sOwnMedia = sFollowed && now >= windowsStep() ? -1 : now;
                refused = sFollowed;
                if (!sOwnSaid && sFollowed) {
                    sOwnSaid = true;
                    android.util.Log.i("Megler", "Windows doesn't let an app set its volume here: the app's media volume is lowered in the app alone, until Windows' volume moves");
                }
            }
            // (Android's Settings' slider is meant for every app: its user is told where the phone's media volume is set.)
            if (refused && megler.Native.platformApp()) megler.PhoneSettings.mediaVolumeRefused();
        }
        for (int m : MEDIA_STREAMS) megler.Audio.streamGain(m, streamGain(m));
        android.util.Log.i("Megler", "the media volume set by the app: " + now + " of " + MAX_VOLUME + (took ? ", Windows'" : ", the app's own")
                + " (" + mediaVolume() + " now" + (unmute ? ", Windows unmuted" : "") + ")");
        tell(MEDIA_STREAMS, was, mutedBefore, STREAM_MUSIC);
    }
    public void adjustStreamVolume(int s, int d, int f) {
        if (s < 0 || s >= VOLUME_KEYS.length) return;
        if (d == ADJUST_MUTE || d == ADJUST_UNMUTE || d == ADJUST_TOGGLE_MUTE) { mute(s, d == ADJUST_MUTE || (d == ADJUST_TOGGLE_MUTE && !sMuted[s])); return; }
        if (d == ADJUST_RAISE) mute(s, false);
        if (d != ADJUST_RAISE && d != ADJUST_LOWER) return;
        setStreamVolume(s, volume(s) + (d == ADJUST_RAISE ? 1 : -1), f);
    }
    public void adjustVolume(int d, int f) { adjustStreamVolume(STREAM_MUSIC, d, f); }
    public void adjustSuggestedStreamVolume(int d, int s, int f) { adjustStreamVolume(s, d, f); }
    public boolean isStreamMute(int s) { return muted(s); }
    /*
     * Windows' volume changed (the core's word, on the main thread: core/src/drivers/mg_java.c, media_volume_news): read
     * again, the mixer's media gains made again, and the app told of each media stream whose volume moved. A move of
     * Windows' own ends an app's own lowering where Windows' cannot be set: the phone's keys always have the last word.
     */
    public static void meglerWindowsVolume() {
        int[] was = new int[MEDIA_STREAMS.length];
        boolean[] mutedBefore = new boolean[MEDIA_STREAMS.length];
        boolean followedBefore;
        int stepBefore;
        synchronized (AudioManager.class) {
            if (!sWindowsRead) readWindows();
            for (int k = 0; k < MEDIA_STREAMS.length; k++) {
                was[k] = volume(MEDIA_STREAMS[k]);
                mutedBefore[k] = muted(MEDIA_STREAMS[k]);
            }
            followedBefore = sFollowed;
            stepBefore = windowsStep();
            readWindows();
            if (sFollowed && (!followedBefore || windowsStep() != stepBefore)) sOwnMedia = -1;
        }
        for (int m : MEDIA_STREAMS) megler.Audio.streamGain(m, streamGain(m));
        boolean moved = false;
        for (int k = 0; k < MEDIA_STREAMS.length; k++) moved |= volume(MEDIA_STREAMS[k]) != was[k] || muted(MEDIA_STREAMS[k]) != mutedBefore[k];
        if (!moved) return;
        synchronized (AudioManager.class) {
            if (sWindowsSaid < 40) {
                sWindowsSaid++;
                android.util.Log.i("Megler", "Windows' volume moved: the media volume " + mediaVolume() + " of " + MAX_VOLUME + (sWindowsMuted ? ", muted" : ""));
            }
        }
        tell(MEDIA_STREAMS, was, mutedBefore, STREAM_MUSIC);
    }
    private static int sWindowsSaid;
    /*
     * The app told that streams' volumes moved, as Android's audio service tells it: VOLUME_CHANGED_ACTION for each that did,
     * with its volume before and after and the stream whose volume it is (EXTRA_VOLUME_STREAM_TYPE_ALIAS); the setting of
     * each changed (Android's Settings' sliders watch it, too); STREAM_MUTE_CHANGED_ACTION for each muted or unmuted
     * (`mutedBefore`: null, none was); and the controllers of its local media sessions on them.
     */
    private static void tell(int[] streams, int[] was, boolean[] mutedBefore, int alias) {
        android.content.Context c = megler.ContextImpl.app();
        boolean any = false;
        for (int k = 0; k < streams.length; k++) {
            int s = streams[k];
            boolean mutedNow = muted(s);
            if (mutedBefore != null && mutedNow != mutedBefore[k]) {
                any = true;
                android.content.Intent i = new android.content.Intent(STREAM_MUTE_CHANGED_ACTION);
                i.putExtra(EXTRA_VOLUME_STREAM_TYPE, s);
                i.putExtra(EXTRA_STREAM_VOLUME_MUTED, mutedNow);
                megler.Broadcasts.send(c, i);
            }
            int now = volume(s);
            if (now == was[k]) continue;
            any = true;
            try {
                c.getContentResolver().notifyChange(android.provider.Settings.System.getUriFor(VOLUME_KEYS[s]), null);
            } catch (RuntimeException e) {}
            android.content.Intent i = new android.content.Intent(VOLUME_CHANGED_ACTION);
            i.putExtra(EXTRA_VOLUME_STREAM_TYPE, s);
            i.putExtra(EXTRA_VOLUME_STREAM_VALUE, now);
            i.putExtra(EXTRA_PREV_VOLUME_STREAM_VALUE, was[k]);
            i.putExtra(EXTRA_VOLUME_STREAM_TYPE_ALIAS, alias);
            megler.Broadcasts.send(c, i);
        }
        if (any) android.media.session.MediaSession.meglerVolumeChanged(alias);
    }
    @Deprecated public void setStreamMute(int s, boolean m) {}
    @Deprecated public void setStreamSolo(int s, boolean m) {}
    public boolean isVolumeFixed() { return false; }
    public int requestAudioFocus(OnAudioFocusChangeListener l, int s, int d) { return AUDIOFOCUS_REQUEST_GRANTED; }
    public int requestAudioFocus(AudioFocusRequest r) { return AUDIOFOCUS_REQUEST_GRANTED; }
    public int abandonAudioFocus(OnAudioFocusChangeListener l) { return AUDIOFOCUS_REQUEST_GRANTED; }
    public int abandonAudioFocusRequest(AudioFocusRequest r) { return AUDIOFOCUS_REQUEST_GRANTED; }
    public int getRingerMode() { return RINGER_MODE_NORMAL; }
    public void setRingerMode(int m) {}
    /* Android's hidden ringer mode as the system's own screens read it: the phone's, normal, as getRingerMode says. It said
       silent (0), and Android's own Settings (AOSP 9) showed "Phone muted" on its main screen (RingerMutedCondition). */
    public int getRingerModeInternal() { return getRingerMode(); }
    public void setRingerModeInternal(int m) { setRingerMode(m); }
    public int getMode() { return sMode; }
    public void setMode(int m) { sMode = m; meglerRoute(); }
    public boolean isMusicActive() { return false; }
    public boolean isSpeakerphoneOn() { return sSpeakerphone; }
    public void setSpeakerphoneOn(boolean on) { sSpeakerphone = on; meglerRoute(); }
    public boolean isMicrophoneMute() { return false; }
    public void setMicrophoneMute(boolean on) {}
    public boolean isBluetoothScoOn() { return false; }
    public boolean isBluetoothA2dpOn() { return megler.AudioOutput.type() == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP; }
    public boolean isWiredHeadsetOn() { return megler.AudioOutput.wired(megler.AudioOutput.type()); }
    public void startBluetoothSco() {} public void stopBluetoothSco() {} public void setBluetoothScoOn(boolean o) {}
    public int generateAudioSessionId() { return ++sSession; }
    public void playSoundEffect(int effect) {}
    public void playSoundEffect(int effect, float volume) {}
    public void loadSoundEffects() {} public void unloadSoundEffects() {}
    public AudioDeviceInfo[] getDevices(int flags) { return megler.AudioOutput.devices(flags); }
    public void registerAudioDeviceCallback(AudioDeviceCallback cb, android.os.Handler h) { megler.AudioOutput.register(cb, h); }
    public void unregisterAudioDeviceCallback(AudioDeviceCallback cb) { megler.AudioOutput.unregister(cb); }
    public void registerAudioPlaybackCallback(AudioPlaybackCallback cb, android.os.Handler h) {}
    public void unregisterAudioPlaybackCallback(AudioPlaybackCallback cb) {}
    public void dispatchMediaKeyEvent(android.view.KeyEvent e) {}
    public String getParameters(String keys) { return ""; }
    public void setParameters(String kv) {}
    public String getProperty(String k) { return PROPERTY_OUTPUT_SAMPLE_RATE.equals(k) ? "44100" : PROPERTY_OUTPUT_FRAMES_PER_BUFFER.equals(k) ? "512" : null; }
    public boolean isStreamMuteMegler() { return false; }
    public static boolean isOffloadedPlaybackSupported(AudioFormat f, AudioAttributes a) { return false; }
    // ---- generated by tools/compat/genstubs.py: signatures only
    public static abstract class AudioRecordingCallback {
        protected AudioRecordingCallback() {}
        // ---- generated by tools/compat/fillmembers.py (AudioRecordingCallback): the platform's members this class does not write (signatures only)
        public void onRecordingConfigChanged(java.util.List p0) {}
        // ---- end of generated members (AudioRecordingCallback)
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public static final java.lang.String ACTION_HDMI_AUDIO_PLUG = "android.media.action.HDMI_AUDIO_PLUG";
    public static final java.lang.String ACTION_MICROPHONE_MUTE_CHANGED = "android.media.action.MICROPHONE_MUTE_CHANGED";
    public static final java.lang.String ACTION_SCO_AUDIO_STATE_CHANGED = "android.media.SCO_AUDIO_STATE_CHANGED";
    public static final java.lang.String ACTION_SCO_AUDIO_STATE_UPDATED = "android.media.ACTION_SCO_AUDIO_STATE_UPDATED";
    public static final java.lang.String ACTION_SPEAKERPHONE_STATE_CHANGED = "android.media.action.SPEAKERPHONE_STATE_CHANGED";
    public static final java.lang.String ACTION_VOLUME_CHANGED = "android.media.VOLUME_CHANGED_ACTION";
    public static final int AUDIOFOCUS_FLAGS_APPS = 3;
    public static final int AUDIOFOCUS_FLAGS_SYSTEM = 7;
    public static final int AUDIOFOCUS_FLAG_DELAY_OK = 1;
    public static final int AUDIOFOCUS_FLAG_LOCK = 4;
    public static final int AUDIOFOCUS_FLAG_PAUSES_ON_DUCKABLE_LOSS = 2;
    public static final int AUDIOFOCUS_FLAG_TEST = 8;
    public static final int AUDIOFOCUS_REQUEST_WAITING_FOR_EXT_POLICY = 100;
    public static final int AUDIO_DEVICE_CATEGORY_CARKIT = 4;
    public static final int AUDIO_DEVICE_CATEGORY_HEADPHONES = 3;
    public static final int AUDIO_DEVICE_CATEGORY_HEARING_AID = 6;
    public static final int AUDIO_DEVICE_CATEGORY_OTHER = 1;
    public static final int AUDIO_DEVICE_CATEGORY_RECEIVER = 7;
    public static final int AUDIO_DEVICE_CATEGORY_SPEAKER = 2;
    public static final int AUDIO_DEVICE_CATEGORY_UNKNOWN = 0;
    public static final int AUDIO_DEVICE_CATEGORY_WATCH = 5;
    public static final long CALL_REDIRECTION_AUDIO_MODES = 189472651L;
    public static final int CALL_REDIRECT_NONE = 0;
    public static final int CALL_REDIRECT_PSTN = 1;
    public static final int CALL_REDIRECT_VOIP = 2;
    public static final int CSD_WARNING_ACCUMULATION_START = 4;
    public static final int CSD_WARNING_DOSE_REACHED_1X = 1;
    public static final int CSD_WARNING_DOSE_REPEATED_5X = 2;
    public static final int CSD_WARNING_MOMENTARY_EXPOSURE = 3;
    public static final int DEVICE_CONNECTION_STATE_CONNECTED = 1;
    public static final int DEVICE_CONNECTION_STATE_DISCONNECTED = 0;
    public static final int DEVICE_IN_ANLG_DOCK_HEADSET = -2147483136;
    public static final int DEVICE_IN_BACK_MIC = -2147483520;
    public static final int DEVICE_IN_BLE_HEADSET = -1610612736;
    public static final int DEVICE_IN_BLUETOOTH_SCO_HEADSET = -2147483640;
    public static final int DEVICE_IN_BUILTIN_MIC = -2147483644;
    public static final int DEVICE_IN_DGTL_DOCK_HEADSET = -2147482624;
    public static final int DEVICE_IN_ECHO_REFERENCE = -1879048192;
    public static final int DEVICE_IN_FM_TUNER = -2147475456;
    public static final int DEVICE_IN_HDMI = -2147483616;
    public static final int DEVICE_IN_HDMI_ARC = -2013265920;
    public static final int DEVICE_IN_HDMI_EARC = -2013265919;
    public static final int DEVICE_IN_LINE = -2147450880;
    public static final int DEVICE_IN_LOOPBACK = -2147221504;
    public static final int DEVICE_IN_SPDIF = -2147418112;
    public static final int DEVICE_IN_TELEPHONY_RX = -2147483584;
    public static final int DEVICE_IN_TV_TUNER = -2147467264;
    public static final int DEVICE_IN_USB_ACCESSORY = -2147481600;
    public static final int DEVICE_IN_USB_DEVICE = -2147479552;
    public static final int DEVICE_IN_WIRED_HEADSET = -2147483632;
    public static final int DEVICE_NONE = 0;
    public static final int DEVICE_OUT_ANLG_DOCK_HEADSET = 2048;
    public static final int DEVICE_OUT_AUX_DIGITAL = 1024;
    public static final int DEVICE_OUT_BLE_BROADCAST = 536870914;
    public static final int DEVICE_OUT_BLE_HEADSET = 536870912;
    public static final int DEVICE_OUT_BLE_SPEAKER = 536870913;
    public static final int DEVICE_OUT_BLUETOOTH_A2DP = 128;
    public static final int DEVICE_OUT_BLUETOOTH_A2DP_HEADPHONES = 256;
    public static final int DEVICE_OUT_BLUETOOTH_A2DP_SPEAKER = 512;
    public static final int DEVICE_OUT_BLUETOOTH_SCO = 16;
    public static final int DEVICE_OUT_BLUETOOTH_SCO_CARKIT = 64;
    public static final int DEVICE_OUT_BLUETOOTH_SCO_HEADSET = 32;
    public static final int DEVICE_OUT_DEFAULT = 1073741824;
    public static final int DEVICE_OUT_DGTL_DOCK_HEADSET = 4096;
    public static final int DEVICE_OUT_EARPIECE = 1;
    public static final int DEVICE_OUT_ECHO_CANCELLER = 268435456;
    public static final int DEVICE_OUT_FM = 1048576;
    public static final int DEVICE_OUT_HDMI = 1024;
    public static final int DEVICE_OUT_HDMI_ARC = 262144;
    public static final int DEVICE_OUT_HDMI_EARC = 262145;
    public static final int DEVICE_OUT_LINE = 131072;
    public static final int DEVICE_OUT_MULTICHANNEL_GROUP = 8388609;
    public static final int DEVICE_OUT_REMOTE_SUBMIX = 32768;
    public static final int DEVICE_OUT_SPDIF = 524288;
    public static final int DEVICE_OUT_SPEAKER = 2;
    public static final int DEVICE_OUT_TELEPHONY_TX = 65536;
    public static final int DEVICE_OUT_USB_ACCESSORY = 8192;
    public static final int DEVICE_OUT_USB_DEVICE = 16384;
    public static final int DEVICE_OUT_USB_HEADSET = 67108864;
    public static final int DEVICE_OUT_WIRED_HEADPHONE = 8;
    public static final int DEVICE_OUT_WIRED_HEADSET = 4;
    public static final int DEVICE_VOLUME_BEHAVIOR_ABSOLUTE = 3;
    public static final int DEVICE_VOLUME_BEHAVIOR_ABSOLUTE_ADJUST_ONLY = 5;
    public static final int DEVICE_VOLUME_BEHAVIOR_ABSOLUTE_MULTI_MODE = 4;
    public static final int DEVICE_VOLUME_BEHAVIOR_FIXED = 2;
    public static final int DEVICE_VOLUME_BEHAVIOR_FULL = 1;
    public static final int DEVICE_VOLUME_BEHAVIOR_UNSET = -1;
    public static final int DEVICE_VOLUME_BEHAVIOR_VARIABLE = 0;
    public static final int DIRECT_PLAYBACK_BITSTREAM_SUPPORTED = 4;
    public static final int DIRECT_PLAYBACK_NOT_SUPPORTED = 0;
    public static final int DIRECT_PLAYBACK_OFFLOAD_GAPLESS_SUPPORTED = 3;
    public static final int DIRECT_PLAYBACK_OFFLOAD_SUPPORTED = 1;
    public static final int ENCODED_SURROUND_OUTPUT_ALWAYS = 2;
    public static final int ENCODED_SURROUND_OUTPUT_AUTO = 0;
    public static final int ENCODED_SURROUND_OUTPUT_MANUAL = 3;
    public static final int ENCODED_SURROUND_OUTPUT_NEVER = 1;
    public static final int ENCODED_SURROUND_OUTPUT_UNKNOWN = -1;
    public static final int ERROR_BAD_VALUE = -2;
    public static final int ERROR_DEAD_OBJECT = -6;
    public static final int ERROR_INVALID_OPERATION = -3;
    public static final int ERROR_NO_INIT = -5;
    public static final int ERROR_PERMISSION_DENIED = -4;
    public static final java.lang.String EXTRA_AUDIO_PLUG_STATE = "android.media.extra.AUDIO_PLUG_STATE";
    public static final java.lang.String EXTRA_ENCODINGS = "android.media.extra.ENCODINGS";
    public static final java.lang.String EXTRA_MASTER_VOLUME_MUTED = "android.media.EXTRA_MASTER_VOLUME_MUTED";
    public static final java.lang.String EXTRA_MAX_CHANNEL_COUNT = "android.media.extra.MAX_CHANNEL_COUNT";
    public static final java.lang.String EXTRA_PREV_VOLUME_STREAM_DEVICES = "android.media.EXTRA_PREV_VOLUME_STREAM_DEVICES";
    public static final java.lang.String EXTRA_PREV_VOLUME_STREAM_VALUE = "android.media.EXTRA_PREV_VOLUME_STREAM_VALUE";
    public static final java.lang.String EXTRA_RINGER_MODE = "android.media.EXTRA_RINGER_MODE";
    public static final java.lang.String EXTRA_SCO_AUDIO_PREVIOUS_STATE = "android.media.extra.SCO_AUDIO_PREVIOUS_STATE";
    public static final java.lang.String EXTRA_SCO_AUDIO_STATE = "android.media.extra.SCO_AUDIO_STATE";
    public static final java.lang.String EXTRA_STREAM_VOLUME_MUTED = "android.media.EXTRA_STREAM_VOLUME_MUTED";
    public static final java.lang.String EXTRA_VIBRATE_SETTING = "android.media.EXTRA_VIBRATE_SETTING";
    public static final java.lang.String EXTRA_VIBRATE_TYPE = "android.media.EXTRA_VIBRATE_TYPE";
    public static final java.lang.String EXTRA_VOLUME_STREAM_DEVICES = "android.media.EXTRA_VOLUME_STREAM_DEVICES";
    public static final java.lang.String EXTRA_VOLUME_STREAM_TYPE = "android.media.EXTRA_VOLUME_STREAM_TYPE";
    public static final java.lang.String EXTRA_VOLUME_STREAM_TYPE_ALIAS = "android.media.EXTRA_VOLUME_STREAM_TYPE_ALIAS";
    public static final java.lang.String EXTRA_VOLUME_STREAM_VALUE = "android.media.EXTRA_VOLUME_STREAM_VALUE";
    public static final int FLAG_ABSOLUTE_VOLUME = 8192;
    public static final int FLAG_ACTIVE_MEDIA_ONLY = 512;
    public static final int FLAG_BLUETOOTH_ABS_VOLUME = 64;
    public static final int FLAG_FIXED_VOLUME = 32;
    public static final int FLAG_FROM_KEY = 4096;
    public static final int FLAG_HDMI_SYSTEM_AUDIO_VOLUME = 256;
    public static final int FLAG_SHOW_SILENT_HINT = 128;
    public static final int FLAG_SHOW_UI_WARNINGS = 1024;
    public static final int FLAG_SHOW_VIBRATE_HINT = 2048;
    public static final int FX_BACK = 10;
    public static final int FX_FOCUS_NAVIGATION_REPEAT_1 = 12;
    public static final int FX_FOCUS_NAVIGATION_REPEAT_2 = 13;
    public static final int FX_FOCUS_NAVIGATION_REPEAT_3 = 14;
    public static final int FX_FOCUS_NAVIGATION_REPEAT_4 = 15;
    public static final int FX_HOME = 11;
    public static final java.lang.String INTERNAL_RINGER_MODE_CHANGED_ACTION = "android.media.INTERNAL_RINGER_MODE_CHANGED_ACTION";
    public static final java.lang.String MASTER_MUTE_CHANGED_ACTION = "android.media.MASTER_MUTE_CHANGED_ACTION";
    public static final int MODE_ASSISTANT_CONVERSATION = 7;
    public static final int MODE_CALL_REDIRECT = 5;
    public static final int MODE_CALL_SCREENING = 4;
    public static final int MODE_COMMUNICATION_REDIRECT = 6;
    public static final int NUM_NAVIGATION_REPEAT_SOUND_EFFECTS = 4;
    public static final int NUM_SOUND_EFFECTS = 16;
    public static final int NUM_STREAMS = 5;
    public static final int PLAYBACK_OFFLOAD_GAPLESS_SUPPORTED = 2;
    public static final int PLAYBACK_OFFLOAD_NOT_SUPPORTED = 0;
    public static final int PLAYBACK_OFFLOAD_SUPPORTED = 1;
    public static final java.lang.String PROPERTY_SUPPORT_MIC_NEAR_ULTRASOUND = "android.media.property.SUPPORT_MIC_NEAR_ULTRASOUND";
    public static final java.lang.String PROPERTY_SUPPORT_SPEAKER_NEAR_ULTRASOUND = "android.media.property.SUPPORT_SPEAKER_NEAR_ULTRASOUND";
    public static final int RECORDER_STATE_STARTED = 0;
    public static final int RECORDER_STATE_STOPPED = 1;
    public static final int RECORD_CONFIG_EVENT_NONE = -1;
    public static final int RECORD_CONFIG_EVENT_RELEASE = 3;
    public static final int RECORD_CONFIG_EVENT_START = 0;
    public static final int RECORD_CONFIG_EVENT_STOP = 1;
    public static final int RECORD_CONFIG_EVENT_UPDATE = 2;
    public static final int RECORD_RIID_INVALID = -1;
    public static final long RETURN_DEVICE_VOLUME_BEHAVIOR_ABSOLUTE_ADJUST_ONLY = 240663182L;
    public static final java.lang.String RINGER_MODE_CHANGED_ACTION = "android.media.RINGER_MODE_CHANGED";
    public static final int RINGER_MODE_MAX = 2;
    public static final int ROUTE_ALL = -1;
    public static final int ROUTE_BLUETOOTH = 4;
    public static final int ROUTE_BLUETOOTH_A2DP = 16;
    public static final int ROUTE_BLUETOOTH_SCO = 4;
    public static final int ROUTE_EARPIECE = 1;
    public static final int ROUTE_HEADSET = 8;
    public static final int ROUTE_SPEAKER = 2;
    public static final int SCO_AUDIO_STATE_CONNECTED = 1;
    public static final int SCO_AUDIO_STATE_CONNECTING = 2;
    public static final int SCO_AUDIO_STATE_DISCONNECTED = 0;
    public static final int SCO_AUDIO_STATE_ERROR = -1;
    public static final int STREAM_ASSISTANT = 11;
    public static final int STREAM_BLUETOOTH_SCO = 6;
    public static final java.lang.String STREAM_DEVICES_CHANGED_ACTION = "android.media.STREAM_DEVICES_CHANGED_ACTION";
    public static final java.lang.String STREAM_MUTE_CHANGED_ACTION = "android.media.STREAM_MUTE_CHANGED_ACTION";
    public static final int STREAM_SYSTEM_ENFORCED = 7;
    public static final int STREAM_TTS = 9;
    public static final java.lang.String VIBRATE_SETTING_CHANGED_ACTION = "android.media.VIBRATE_SETTING_CHANGED";
    public static final int VIBRATE_SETTING_OFF = 0;
    public static final int VIBRATE_SETTING_ON = 1;
    public static final int VIBRATE_SETTING_ONLY_SILENT = 2;
    public static final int VIBRATE_TYPE_NOTIFICATION = 1;
    public static final int VIBRATE_TYPE_RINGER = 0;
    public static final java.lang.String VOLUME_CACHING_API = "getStreamVolume";
    public static final java.lang.String VOLUME_CHANGED_ACTION = "android.media.VOLUME_CHANGED_ACTION";
    public static final java.lang.String VOLUME_MAX_CACHING_API = "getStreamMaxVolume";
    public static final java.lang.String VOLUME_MIN_CACHING_API = "getStreamMinVolume";
    public static java.lang.String adjustToString(int p0) { return null; }
    public static java.lang.String audioDeviceCategoryToString(int p0) { return null; }
    public static java.lang.String audioFocusToString(int p0) { return null; }
    public static void clearVolumeCache(java.lang.String p0) {}
    public static java.lang.String flagsToString(int p0) { return null; }
    public static java.util.List getAudioProductStrategies() { return new java.util.ArrayList(); }
    public static java.util.List getAudioVolumeGroups() { return new java.util.ArrayList(); }
    public static android.media.AudioDeviceInfo getDeviceForPortId(int p0, int p1) { return null; }
    public static android.media.AudioDeviceInfo getDeviceInfoFromType(int p0) { return null; }
    public static android.media.AudioDeviceInfo getDeviceInfoFromTypeAndAddress(int p0, java.lang.String p1) { return null; }
    public static android.media.AudioDeviceInfo[] getDevicesStatic(int p0) { return null; }
    public static int getDirectPlaybackSupport(android.media.AudioFormat p0, android.media.AudioAttributes p1) { return 0; }
    public static int getNthNavigationRepeatSoundEffect(int p0) { return 0; }
    public static int getPlaybackOffloadSupport(android.media.AudioFormat p0, android.media.AudioAttributes p1) { return 0; }
    public static int[] getPublicStreamTypes() { return null; }
    public static boolean hasHapticChannels(android.content.Context p0, android.net.Uri p1) { return false; }
    public static boolean hasHapticChannelsImpl(android.content.Context p0, android.net.Uri p1) { return false; }
    public static boolean isHapticPlaybackSupported() { return false; }
    public static boolean isInputDevice(int p0) { return false; }
    public static boolean isOutputDevice(int p0) { return false; }
    public static boolean isPublicStreamType(int p0) { return false; }
    public static boolean isValidRingerMode(int p0) { return false; }
    public static boolean isVolumeControlStreamType(int p0) { return false; }
    public static int listAudioDevicePorts(java.util.ArrayList p0) { return 0; }
    public static int listAudioPatches(java.util.ArrayList p0) { return 0; }
    public static int listAudioPorts(java.util.ArrayList p0) { return 0; }
    public static int listPreviousAudioDevicePorts(java.util.ArrayList p0) { return 0; }
    public static int listPreviousAudioPorts(java.util.ArrayList p0) { return 0; }
    public static android.media.MicrophoneInfo microphoneInfoFromAudioDeviceInfo(android.media.AudioDeviceInfo p0) { return null; }
    public static int releaseAudioPatch(android.media.AudioPatch p0) { return 0; }
    public static void setPortIdForMicrophones(java.util.ArrayList p0) {}
    public static void setRttEnabled(boolean p0) {}
    public int abandonAudioFocus(android.media.AudioManager.OnAudioFocusChangeListener p0, android.media.AudioAttributes p1) { return 0; }
    public void abandonAudioFocusForCall() {}
    public int abandonAudioFocusForTest(android.media.AudioFocusRequest p0, java.lang.String p1) { return 0; }
    public void addAssistantServicesUids(int[] p0) {}
    public void addOnCommunicationDeviceChangedListener(java.util.concurrent.Executor p0, android.media.AudioManager.OnCommunicationDeviceChangedListener p1) {}
    public void addOnDevicesForAttributesChangedListener(android.media.AudioAttributes p0, java.util.concurrent.Executor p1, android.media.AudioManager.OnDevicesForAttributesChangedListener p2) {}
    public void addOnModeChangedListener(java.util.concurrent.Executor p0, android.media.AudioManager.OnModeChangedListener p1) {}
    public void addOnNonDefaultDevicesForStrategyChangedListener(java.util.concurrent.Executor p0, android.media.AudioManager.OnNonDefaultDevicesForStrategyChangedListener p1) {}
    public void addOnPreferredDeviceForStrategyChangedListener(java.util.concurrent.Executor p0, android.media.AudioManager.OnPreferredDeviceForStrategyChangedListener p1) {}
    public void addOnPreferredDevicesForCapturePresetChangedListener(java.util.concurrent.Executor p0, android.media.AudioManager.OnPreferredDevicesForCapturePresetChangedListener p1) {}
    public void addOnPreferredDevicesForStrategyChangedListener(java.util.concurrent.Executor p0, android.media.AudioManager.OnPreferredDevicesForStrategyChangedListener p1) {}
    public void addOnPreferredMixerAttributesChangedListener(java.util.concurrent.Executor p0, android.media.AudioManager.OnPreferredMixerAttributesChangedListener p1) {}
    public void addOnStreamAliasingChangedListener(java.util.concurrent.Executor p0, java.lang.Runnable p1) {}
    public void adjustStreamVolumeForUid(int p0, int p1, int p2, java.lang.String p3, int p4, int p5, int p6) {}
    public void adjustSuggestedStreamVolumeForUid(int p0, int p1, int p2, java.lang.String p3, int p4, int p5, int p6) {}
    public void adjustVolumeGroupVolume(int p0, int p1, int p2) {}
    public boolean areNavigationRepeatSoundEffectsEnabled() { return false; }
    public void cancelMuteAwaitConnection(android.media.AudioDeviceAttributes p0) {}
    public void clearAudioServerStateCallback() {}
    public void clearCommunicationDevice() { sCommunicationSet = false; sSpeakerphone = false; meglerRoute(); }
    public boolean clearPreferredDevicesForCapturePreset(int p0) { return false; }
    public boolean clearPreferredMixerAttributes(android.media.AudioAttributes p0, android.media.AudioDeviceInfo p1) { return false; }
    public void disableSafeMediaVolume() {}
    public boolean enterAudioFocusFreezeForTest(java.util.List p0) { return false; }
    public boolean exitAudioFocusFreezeForTest() { return false; }
    public void forceComputeCsdOnAllDevices(boolean p0) {}
    public void forceUseFrameworkMel(boolean p0) {}
    public void forceVolumeControlStream(int p0) {}
    public int[] getActiveAssistantServicesUids() { return new int[0]; }
    public java.util.List getActivePlaybackConfigurations() { return new java.util.ArrayList(); }
    public java.util.List getActiveRecordingConfigurations() { return new java.util.ArrayList(); }
    public long getAdditionalOutputDeviceDelay(android.media.AudioDeviceInfo p0) { return 0L; }
    public int getAllowedCapturePolicy() { return (megler.Fill.get(meglerFill, "AllowedCapturePolicy") instanceof Integer ? (Integer) megler.Fill.get(meglerFill, "AllowedCapturePolicy") : 0); }
    public int[] getAssistantServicesUids() { return new int[0]; }
    /*
     * The devices sound of these attributes goes to, as Android's routing answers: the output there is now (the loudspeaker,
     * headphones, Bluetooth: megler.AudioOutput), or for a call's sound (USAGE_VOICE_COMMUNICATION) the communication device.
     * It was an empty list, as if the phone had no output: Spotify 9.2 and media3's audio capabilities ask it as their player
     * starts.
     */
    public java.util.List<AudioDeviceInfo> getAudioDevicesForAttributes(android.media.AudioAttributes a) {
        java.util.ArrayList<AudioDeviceInfo> devices = new java.util.ArrayList<>();
        boolean call = a != null && a.getUsage() == AudioAttributes.USAGE_VOICE_COMMUNICATION;
        devices.add(call ? getCommunicationDevice() : megler.AudioOutput.current());
        return devices;
    }
    public int getAudioHwSyncForSession(int p0) { return 0; }
    public java.util.List<AudioDeviceInfo> getAvailableCommunicationDevices() {
        java.util.ArrayList<AudioDeviceInfo> devices = new java.util.ArrayList<>();
        devices.add(AudioDeviceInfo.meglerEarpiece());
        devices.add(AudioDeviceInfo.meglerSpeaker());
        return devices;
    }
    public int getBluetoothAudioDeviceCategory(java.lang.String p0) { return 0; }
    public android.media.AudioRecord getCallDownlinkExtractionAudioRecord(android.media.AudioFormat p0) { return null; }
    public android.media.AudioTrack getCallUplinkInjectionAudioTrack(android.media.AudioFormat p0) { return null; }
    public android.media.AudioDeviceInfo getCommunicationDevice() { return sSpeakerphone ? AudioDeviceInfo.meglerSpeaker() : AudioDeviceInfo.meglerEarpiece(); }
    public float getCsd() { return (megler.Fill.get(meglerFill, "Csd") instanceof Float ? (Float) megler.Fill.get(meglerFill, "Csd") : 0f); }
    public int getDeviceVolumeBehavior(android.media.AudioDeviceAttributes p0) { return 0; }
    public java.util.List getDevicesForAttributes(android.media.AudioAttributes p0) { return new java.util.ArrayList(); }
    public int getDevicesForStream(int p0) { return 0; }
    public java.util.List getDirectProfilesForAttributes(android.media.AudioAttributes p0) { return new java.util.ArrayList(); }
    public int getEncodedSurroundMode() { return (megler.Fill.get(meglerFill, "EncodedSurroundMode") instanceof Integer ? (Integer) megler.Fill.get(meglerFill, "EncodedSurroundMode") : 0); }
    public long getFadeOutDurationOnFocusLossMillis(android.media.AudioAttributes p0) { return 0L; }
    public java.util.List getFocusDuckedUidsForTest() { return new java.util.ArrayList(); }
    public long getFocusFadeOutDurationForTest() { return 0L; }
    public int getFocusRampTimeMs(int p0, android.media.AudioAttributes p1) { return 0; }
    public long getFocusUnmuteDelayAfterFadeOutForTest() { return 0L; }
    public java.util.List getHwOffloadFormatsSupportedForA2dp() { return new java.util.ArrayList(); }
    public java.util.List getHwOffloadFormatsSupportedForLeAudio() { return new java.util.ArrayList(); }
    public java.util.List getHwOffloadFormatsSupportedForLeBroadcast() { return new java.util.ArrayList(); }
    public java.util.List getIndependentStreamTypes() { return new java.util.ArrayList(); }
    public int getLastAudibleVolumeForVolumeGroup(int p0) { return 0; }
    public long getMaxAdditionalOutputDeviceDelay(android.media.AudioDeviceInfo p0) { return 0L; }
    public int getMaxVolumeIndexForAttributes(android.media.AudioAttributes p0) { return 0; }
    public java.util.List getMicrophones() { return new java.util.ArrayList(); }
    public int getMinVolumeIndexForAttributes(android.media.AudioAttributes p0) { return 0; }
    public android.media.AudioDeviceAttributes getMutingExpectedDevice() { return null; }
    public java.util.List getNonDefaultDevicesForStrategy(android.media.audiopolicy.AudioProductStrategy p0) { return new java.util.ArrayList(); }
    public int getOutputLatency(int p0) { return 0; }
    public android.media.AudioDeviceAttributes getPreferredDeviceForStrategy(android.media.audiopolicy.AudioProductStrategy p0) { return null; }
    public java.util.List getPreferredDevicesForCapturePreset(int p0) { return new java.util.ArrayList(); }
    public java.util.List getPreferredDevicesForStrategy(android.media.audiopolicy.AudioProductStrategy p0) { return new java.util.ArrayList(); }
    public android.media.AudioMixerAttributes getPreferredMixerAttributes(android.media.AudioAttributes p0, android.media.AudioDeviceInfo p1) { return null; }
    public java.util.List getRegisteredPolicyMixes() { return new java.util.ArrayList(); }
    public java.util.List getReportedSurroundFormats() { return new java.util.ArrayList(); }
    public int getRouting(int p0) { return 0; }
    public float getRs2Value() { return (megler.Fill.get(meglerFill, "Rs2Value") instanceof Float ? (Float) megler.Fill.get(meglerFill, "Rs2Value") : 0f); }
    private android.media.Spatializer mSpatializer;
    /** Android 12+ always has one; here it is never available or enabled */
    public android.media.Spatializer getSpatializer() { if (mSpatializer == null) mSpatializer = new android.media.Spatializer(this); return mSpatializer; }
    public int getStreamMinVolumeInt(int p0) { return 0; }
    public int getStreamTypeAlias(int p0) { return 0; }
    public java.util.Set getSupportedDeviceTypes(int p0) { return new java.util.HashSet(); }
    public java.util.List getSupportedMixerAttributes(android.media.AudioDeviceInfo p0) { return new java.util.ArrayList(); }
    public int[] getSupportedSystemUsages() { return (int[]) megler.Fill.get(meglerFill, "SupportedSystemUsages"); }
    public java.util.Map getSurroundFormats() { return new java.util.HashMap(); }
    public int getUiSoundsStreamType() { return 0; }
    public int getVibrateSetting(int p0) { return 0; }
    public int getVolumeGroupIdForAttributes(android.media.AudioAttributes p0) { return 0; }
    public int getVolumeGroupIdForAttributes(android.media.AudioAttributes p0, int p1) { return 0; }
    public int getVolumeGroupMaxVolumeIndex(int p0) { return 0; }
    public int getVolumeGroupMinVolumeIndex(int p0) { return 0; }
    public int getVolumeGroupVolumeIndex(int p0) { return 0; }
    public int getVolumeIndexForAttributes(android.media.AudioAttributes p0) { return 0; }
    public boolean hasAudioFocus(java.lang.String p0) { return false; }
    public boolean hasRegisteredDynamicPolicy() { return false; }
    public boolean isAudioFocusExclusive() { return false; }
    public boolean isAudioServerRunning() { return false; }
    public boolean isBluetoothAudioDeviceCategoryFixed(java.lang.String p0) { return false; }
    public boolean isBluetoothScoAvailableOffCall() { return false; }
    public boolean isBluetoothVariableLatencyEnabled() { return (megler.Fill.get(meglerFill, "BluetoothVariableLatencyEnabled") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "BluetoothVariableLatencyEnabled") : false); }
    public boolean isCallScreeningModeSupported() { return false; }
    public boolean isCsdAsAFeatureAvailable() { return false; }
    public boolean isCsdAsAFeatureEnabled() { return (megler.Fill.get(meglerFill, "CsdAsAFeatureEnabled") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "CsdAsAFeatureEnabled") : false); }
    public boolean isCsdEnabled() { return false; }
    public boolean isHdmiSystemAudioSupported() { return (megler.Fill.get(meglerFill, "HdmiSystemAudioSupported") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "HdmiSystemAudioSupported") : false); }
    public boolean isHomeSoundEffectEnabled() { return (megler.Fill.get(meglerFill, "HomeSoundEffectEnabled") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "HomeSoundEffectEnabled") : false); }
    public boolean isHotwordStreamSupported(boolean p0) { return false; }
    public boolean isMasterMute() { return (megler.Fill.get(meglerFill, "MasterMute") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "MasterMute") : false); }
    public boolean isMultiAudioFocusEnabled() { return (megler.Fill.get(meglerFill, "MultiAudioFocusEnabled") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "MultiAudioFocusEnabled") : false); }
    public boolean isMusicActiveRemotely() { return false; }
    public boolean isPstnCallAudioInterceptable() { return false; }
    public boolean isRampingRingerEnabled() { return (megler.Fill.get(meglerFill, "RampingRingerEnabled") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "RampingRingerEnabled") : false); }
    public boolean isScoManagedByAudio() { return false; }
    public boolean isSilentMode() { return false; }
    public boolean isStreamAffectedByMute(int p0) { return false; }
    public boolean isStreamAffectedByRingerMode(int p0) { return false; }
    public boolean isStreamMutableByUi(int p0) { return false; }
    public boolean isSurroundFormatEnabled(int p0) { return false; }
    public boolean isUltrasoundSupported() { return false; }
    public boolean isVolumeControlUsingVolumeGroups() { return false; }
    public boolean isVolumeGroupMuted(int p0) { return false; }
    public void lowerVolumeToRs1() {}
    public void muteAwaitConnection(int[] p0, android.media.AudioDeviceAttributes p1, long p2, java.util.concurrent.TimeUnit p3) {}
    public void permissionUpdateBarrier() {}
    public void playSoundEffect(int p0, int p1) {}
    public void preDispatchKeyEvent(android.view.KeyEvent p0, int p1) {}
    public void registerAudioFocusRequest(android.media.AudioFocusRequest p0) {}
    public int registerAudioPolicy(android.media.audiopolicy.AudioPolicy p0) { return 0; }
    public void registerAudioPortUpdateListener(android.media.AudioManager.OnAudioPortUpdateListener p0) {}
    public void registerAudioRecordingCallback(android.media.AudioManager.AudioRecordingCallback p0, android.os.Handler p1) {}
    public void registerMediaButtonEventReceiver(android.app.PendingIntent p0) {}
    public void registerMediaButtonEventReceiver(android.content.ComponentName p0) {}
    public void registerMediaButtonIntent(android.app.PendingIntent p0, android.content.ComponentName p1) {}
    public void registerMuteAwaitConnectionCallback(java.util.concurrent.Executor p0, android.media.AudioManager.MuteAwaitConnectionCallback p1) {}
    public void registerRemoteControlClient(android.media.RemoteControlClient p0) {}
    public boolean registerRemoteController(android.media.RemoteController p0) { return false; }
    public void registerVolumeGroupCallback(java.util.concurrent.Executor p0, android.media.AudioManager.VolumeGroupCallback p1) {}
    public void reloadAudioSettings() {}
    public void removeAssistantServicesUids(int[] p0) {}
    public boolean removeDeviceAsNonDefaultForStrategy(android.media.audiopolicy.AudioProductStrategy p0, android.media.AudioDeviceAttributes p1) { return false; }
    public void removeOnCommunicationDeviceChangedListener(android.media.AudioManager.OnCommunicationDeviceChangedListener p0) {}
    public void removeOnDevicesForAttributesChangedListener(android.media.AudioManager.OnDevicesForAttributesChangedListener p0) {}
    public void removeOnModeChangedListener(android.media.AudioManager.OnModeChangedListener p0) {}
    public void removeOnNonDefaultDevicesForStrategyChangedListener(android.media.AudioManager.OnNonDefaultDevicesForStrategyChangedListener p0) {}
    public void removeOnPreferredDeviceForStrategyChangedListener(android.media.AudioManager.OnPreferredDeviceForStrategyChangedListener p0) {}
    public void removeOnPreferredDevicesForCapturePresetChangedListener(android.media.AudioManager.OnPreferredDevicesForCapturePresetChangedListener p0) {}
    public void removeOnPreferredDevicesForStrategyChangedListener(android.media.AudioManager.OnPreferredDevicesForStrategyChangedListener p0) {}
    public void removeOnPreferredMixerAttributesChangedListener(android.media.AudioManager.OnPreferredMixerAttributesChangedListener p0) {}
    public void removeOnStreamAliasingChangedListener(java.lang.Runnable p0) {}
    public boolean removePreferredDeviceForStrategy(android.media.audiopolicy.AudioProductStrategy p0) { return false; }
    public int requestAudioFocus(android.media.AudioFocusRequest p0, android.media.audiopolicy.AudioPolicy p1) { return 0; }
    public int requestAudioFocus(android.media.AudioManager.OnAudioFocusChangeListener p0, android.media.AudioAttributes p1, int p2, int p3) { return 0; }
    public int requestAudioFocus(android.media.AudioManager.OnAudioFocusChangeListener p0, android.media.AudioAttributes p1, int p2, int p3, android.media.audiopolicy.AudioPolicy p4) { return 0; }
    public void requestAudioFocusForCall(int p0, int p1) {}
    public int requestAudioFocusForTest(android.media.AudioFocusRequest p0, java.lang.String p1, int p2, int p3) { return 0; }
    public void setA2dpSuspended(boolean p0) {}
    public void setActiveAssistantServiceUids(int[] p0) {}
    public boolean setAdditionalOutputDeviceDelay(android.media.AudioDeviceInfo p0, long p1) { return false; }
    public void setAllowedCapturePolicy(int p0) { meglerFill = megler.Fill.put(meglerFill, "AllowedCapturePolicy", Integer.valueOf(p0)); }
    public void setAudioServerStateCallback(java.util.concurrent.Executor p0, android.media.AudioManager.AudioServerStateCallback p1) {}
    public void setBluetoothA2dpOn(boolean p0) {}
    public boolean setBluetoothAudioDeviceCategory(java.lang.String p0, int p1) { return false; }
    public void setBluetoothHeadsetProperties(java.lang.String p0, boolean p1, boolean p2) {}
    public void setBluetoothVariableLatencyEnabled(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "BluetoothVariableLatencyEnabled", Boolean.valueOf(p0)); }
    public boolean setCommunicationDevice(android.media.AudioDeviceInfo d) {
        if (d == null || (d.getType() != AudioDeviceInfo.TYPE_BUILTIN_SPEAKER && d.getType() != AudioDeviceInfo.TYPE_BUILTIN_EARPIECE)) return false;
        sCommunicationSet = true;
        sSpeakerphone = d.getType() == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER;
        meglerRoute();
        return true;
    }
    public void setCsd(float p0) { meglerFill = megler.Fill.put(meglerFill, "Csd", Float.valueOf(p0)); }
    public void setCsdAsAFeatureEnabled(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "CsdAsAFeatureEnabled", Boolean.valueOf(p0)); }
    public boolean setDeviceAsNonDefaultForStrategy(android.media.audiopolicy.AudioProductStrategy p0, android.media.AudioDeviceAttributes p1) { return false; }
    public void setDeviceVolumeBehavior(android.media.AudioDeviceAttributes p0, int p1) {}
    public void setEnableHardening(boolean p0) {}
    public boolean setEncodedSurroundMode(int p0) { return false; }
    public int setHdmiSystemAudioSupported(boolean p0) { return 0; }
    public void setHfpEnabled(boolean p0) {}
    public void setHfpSamplingRate(int p0) {}
    public void setHfpVolume(int p0) {}
    public void setHomeSoundEffectEnabled(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "HomeSoundEffectEnabled", Boolean.valueOf(p0)); }
    public void setLeAudioSuspended(boolean p0) {}
    public void setMasterMute(boolean p0, int p1) {}
    public void setMicrophoneMuteFromSwitch(boolean p0) {}
    public void setMultiAudioFocusEnabled(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "MultiAudioFocusEnabled", Boolean.valueOf(p0)); }
    public void setNavigationRepeatSoundEffectsEnabled(boolean p0) {}
    public void setNotifAliasRingForTest(boolean p0) {}
    public void setParameter(java.lang.String p0, java.lang.String p1) {}
    public boolean setPreferredDeviceForCapturePreset(int p0, android.media.AudioDeviceAttributes p1) { return false; }
    public boolean setPreferredDeviceForStrategy(android.media.audiopolicy.AudioProductStrategy p0, android.media.AudioDeviceAttributes p1) { return false; }
    public boolean setPreferredDevicesForStrategy(android.media.audiopolicy.AudioProductStrategy p0, java.util.List p1) { return false; }
    public boolean setPreferredMixerAttributes(android.media.AudioAttributes p0, android.media.AudioDeviceInfo p1, android.media.AudioMixerAttributes p2) { return false; }
    public void setRampingRingerEnabled(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "RampingRingerEnabled", Boolean.valueOf(p0)); }
    public void setRouting(int p0, int p1, int p2) {}
    public void setRs2Value(float p0) { meglerFill = megler.Fill.put(meglerFill, "Rs2Value", Float.valueOf(p0)); }
    public void setStreamVolumeForUid(int p0, int p1, int p2, java.lang.String p3, int p4, int p5, int p6) {}
    public void setSupportedSystemUsages(int[] p0) { meglerFill = megler.Fill.put(meglerFill, "SupportedSystemUsages", p0); }
    public boolean setSurroundFormatEnabled(int p0, boolean p1) { return false; }
    public void setTestDeviceConnectionState(android.media.AudioDeviceAttributes p0, boolean p1) {}
    public void setVibrateSetting(int p0, int p1) {}
    public void setVolumeControllerLongPressTimeoutEnabled(boolean p0) {}
    public void setVolumeGroupVolumeIndex(int p0, int p1, int p2) {}
    public void setVolumeIndexForAttributes(android.media.AudioAttributes p0, int p1, int p2) {}
    public void setWiredDeviceConnectionState(int p0, int p1, java.lang.String p2, java.lang.String p3) {}
    public void setWiredDeviceConnectionState(android.media.AudioDeviceAttributes p0, int p1) {}
    public void setWiredHeadsetOn(boolean p0) {}
    public boolean shouldNotificationSoundPlay(android.media.AudioAttributes p0) { return false; }
    public boolean shouldVibrate(int p0) { return false; }
    public void startBluetoothScoVirtualCall() {}
    public boolean supportsBluetoothVariableLatency() { return false; }
    public void unregisterAudioFocusRequest(android.media.AudioManager.OnAudioFocusChangeListener p0) {}
    public void unregisterAudioPolicy(android.media.audiopolicy.AudioPolicy p0) {}
    public void unregisterAudioPolicyAsync(android.media.audiopolicy.AudioPolicy p0) {}
    public void unregisterAudioPortUpdateListener(android.media.AudioManager.OnAudioPortUpdateListener p0) {}
    public void unregisterAudioRecordingCallback(android.media.AudioManager.AudioRecordingCallback p0) {}
    public void unregisterMediaButtonEventReceiver(android.app.PendingIntent p0) {}
    public void unregisterMediaButtonEventReceiver(android.content.ComponentName p0) {}
    public void unregisterMediaButtonIntent(android.app.PendingIntent p0) {}
    public void unregisterMuteAwaitConnectionCallback(android.media.AudioManager.MuteAwaitConnectionCallback p0) {}
    public void unregisterRemoteControlClient(android.media.RemoteControlClient p0) {}
    public void unregisterRemoteController(android.media.RemoteController p0) {}
    public void unregisterVolumeGroupCallback(android.media.AudioManager.VolumeGroupCallback p0) {}
    public void waitForAudioHandlerBarrier() {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static abstract class AudioServerStateCallback {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public AudioServerStateCallback() {}
        public void onAudioServerDown() {}
        public void onAudioServerUp() {}
    }
    public static abstract class MuteAwaitConnectionCallback {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public static final int EVENT_CANCEL = 3;
        public static final int EVENT_CONNECTION = 1;
        public static final int EVENT_TIMEOUT = 2;
        public MuteAwaitConnectionCallback() {}
        public void onMutedUntilConnection(android.media.AudioDeviceAttributes p0, int[] p1) {}
        public void onUnmutedEvent(int p0, android.media.AudioDeviceAttributes p1, int[] p2) {}
    }
    public interface OnAudioPortUpdateListener {
        void onAudioPatchListUpdate(android.media.AudioPatch[] p0);
        void onAudioPortListUpdate(android.media.AudioPort[] p0);
        void onServiceDied();
    }
    public interface OnCommunicationDeviceChangedListener {
        void onCommunicationDeviceChanged(android.media.AudioDeviceInfo p0);
    }
    public interface OnDevicesForAttributesChangedListener {
        void onDevicesForAttributesChanged(android.media.AudioAttributes p0, java.util.List p1);
    }
    public interface OnModeChangedListener {
        void onModeChanged(int p0);
    }
    public interface OnNonDefaultDevicesForStrategyChangedListener {
        void onNonDefaultDevicesForStrategyChanged(android.media.audiopolicy.AudioProductStrategy p0, java.util.List p1);
    }
    public interface OnPreferredDeviceForStrategyChangedListener {
        void onPreferredDeviceForStrategyChanged(android.media.audiopolicy.AudioProductStrategy p0, android.media.AudioDeviceAttributes p1);
    }
    public interface OnPreferredDevicesForCapturePresetChangedListener {
        void onPreferredDevicesForCapturePresetChanged(int p0, java.util.List p1);
    }
    public interface OnPreferredDevicesForStrategyChangedListener {
        void onPreferredDevicesForStrategyChanged(android.media.audiopolicy.AudioProductStrategy p0, java.util.List p1);
    }
    public interface OnPreferredMixerAttributesChangedListener {
        void onPreferredMixerAttributesChanged(android.media.AudioAttributes p0, android.media.AudioDeviceInfo p1, android.media.AudioMixerAttributes p2);
    }
    public static abstract class VolumeGroupCallback {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public VolumeGroupCallback() {}
        public void onAudioVolumeGroupChanged(int p0, int p1) {}
    }
    // ---- end of generated nested classes
}
