// Megler: new in the overlay. The text-to-speech engine every app has, as a phone has one installed: Windows' speech
// synthesis (Windows.Media.SpeechSynthesis), with the voices Windows has -- a phone those of its speech languages, a PC
// those of its own -- asked of the shell (megler_speech_host, core/src/drivers/mg_java.c; app/Megler/player/SpeechHost.cpp).
// Megler had no engine: TextToSpeech was a stub that never said it was ready, and a reader app said "the speech module is
// not ready" at every word (Top Reader, a Lumia 550); the user could not install Google's engine from the Play Store either.
//
// The engine is a package of the system's, PACKAGE, as Android's engines are: the package manager lists its service for
// the action TTS_SERVICE (queryIntentServices, getServiceInfo, getApplicationInfo, getPackageInfo), so TextToSpeech's
// getEngines and getDefaultEngine find it and Android's Settings shows it, and binding it (megler.Services.bind) makes the
// service in the app's own process, once, on the main thread: Engine, a TextToSpeechService as an engine app writes one.
// Its languages are those of the voices; a language Windows has no voice of is LANG_MISSING_DATA where Windows has a
// speech language for it that the user can add in its speech settings (WINDOWS_LANGUAGES), LANG_NOT_SUPPORTED otherwise, as
// Android's engines tell a voice not downloaded from a language they have not. Its voices are Windows' by their names.
//
// An utterance is made as SSML (ssml: the request's text, its rate and pitch in a <prosody>, a <mark> before each word),
// a sentence or so at a time (pieces), the next made while the one before is handed over, so that a long text begins to be
// heard after its first sentence is made, not all of it. The engine hands the sound to the SynthesisCallback in 16-bit PCM,
// and each word's mark (rangeStart) at the frame it falls at: TextToSpeechService plays it through an AudioTrack of the
// app's own and says onStart, onRangeStart and onDone as it is heard, as on Android. A request in a language there is no
// voice of is spoken by Windows' default voice; with no voice at all, it ends with ERROR_NOT_INSTALLED_YET.
//
// And the activities Android's engines have, answered here (request, AppRunner.startActivity), which apps start to check
// for voices and Android's Settings to show the engine: CHECK_TTS_DATA (the voices there are, as availableVoices, and the
// speech languages Windows could add, as unavailableVoices), GET_SAMPLE_TEXT (whether the language has a voice: Settings
// then uses its own sample sentence), INSTALL_TTS_DATA (Windows' speech settings, where voices are added), which are the
// engine's settings too (TtsEngines.getSettingsIntent: the gear by the engine in Android's Settings).
package megler;

import android.app.Activity;
import android.content.ComponentName;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import android.content.ServiceConnection;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.content.pm.ServiceInfo;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.speech.tts.SynthesisCallback;
import android.speech.tts.SynthesisRequest;
import android.speech.tts.TextToSpeech;
import android.speech.tts.TextToSpeechService;
import android.speech.tts.TtsEngines;
import android.speech.tts.Voice;
import android.util.Log;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.atomic.AtomicInteger;

public final class Speech {
    private Speech() {}

    private static final String TAG = "MeglerSpeech";
    /** The engine's package, as TextToSpeech and the package manager name it. */
    public static final String PACKAGE = "megler.speech";
    static final String LABEL = "System speech";
    static final String SERVICE = Engine.class.getName();
    /* Its activities, as the package manager tells of them (request answers them). */
    private static final String CHECK = "megler.speech.CheckVoiceData", INSTALL = "megler.speech.InstallVoiceData", SAMPLE = "megler.speech.GetSampleText";

    /* The speech languages Windows has voices of, which a user may add in its speech settings (Windows 10's, a phone's
       among them): a language of these with no voice is LANG_MISSING_DATA, any other LANG_NOT_SUPPORTED. */
    private static final String[] WINDOWS_LANGUAGES = { "ar-EG", "ar-SA", "bg-BG", "ca-ES", "cs-CZ", "da-DK", "de-AT", "de-CH", "de-DE", "el-GR",
        "en-AU", "en-CA", "en-GB", "en-IE", "en-IN", "en-US", "es-ES", "es-MX", "fi-FI", "fr-CA", "fr-CH", "fr-FR", "he-IL", "hi-IN", "hr-HR",
        "hu-HU", "id-ID", "it-IT", "ja-JP", "ko-KR", "ms-MY", "nb-NO", "nl-BE", "nl-NL", "pl-PL", "pt-BR", "pt-PT", "ro-RO", "ru-RU", "sk-SK",
        "sl-SI", "sv-SE", "ta-IN", "th-TH", "tr-TR", "vi-VN", "zh-CN", "zh-HK", "zh-TW" };

    // ---- the voices

    /** One of Windows' voices: its id (the shell's), its name, its locale, its gender, and whether it is Windows' default. */
    static final class WinVoice {
        final String id, name;
        final Locale locale;
        final int gender;
        final boolean isDefault;
        WinVoice(String id, String name, Locale locale, int gender, boolean isDefault) {
            this.id = id; this.name = name; this.locale = locale; this.gender = gender; this.isDefault = isDefault;
        }
    }

    private static List<WinVoice> sVoices;
    private static long sVoicesAt;
    private static boolean sSaidVoices;
    private static volatile boolean sSaidBound, sHostSpeech;

    /** The voices Windows has, asked again after half a minute: the user may add one meanwhile. Not on the main thread, ideally. */
    static synchronized List<WinVoice> voices() {
        long now = android.os.SystemClock.elapsedRealtime();
        if (sVoices != null && now - sVoicesAt < 30000) return sVoices;
        String lines = Native.speechVoices();
        sHostSpeech = lines != null;
        ArrayList<WinVoice> l = new ArrayList<>();
        HashSet<String> names = new HashSet<>();
        if (lines != null) {
            for (String line : lines.split("\n")) {
                String[] f = line.split("\t", -1);
                if (f.length < 5 || f[0].isEmpty()) continue;
                Locale locale = Locale.forLanguageTag(f[2]);
                // (a name given twice is told apart by its language: Android's voices are known by their names)
                String name = f[1].isEmpty() ? f[0] : f[1];
                if (!names.add(name)) name = name + " (" + f[2] + ")";
                l.add(new WinVoice(f[0], name, locale, parse(f[3]), "1".equals(f[4])));
            }
        }
        if (!sSaidVoices || sVoices == null || sVoices.size() != l.size()) {
            StringBuilder s = new StringBuilder();
            for (WinVoice v : l) s.append(s.length() > 0 ? ", " : "").append(v.name).append(" (").append(v.locale.toLanguageTag()).append(v.isDefault ? ", default" : "").append(')');
            Log.i(TAG, lines == null ? "ACL speech: the host has no speech synthesis, so the engine has no voices" : l.isEmpty() ? "speech: the host has no voice installed"
                : "speech: the host's voices: " + s);
            sSaidVoices = true;
        }
        sVoices = Collections.unmodifiableList(l);
        sVoicesAt = now;
        return sVoices;
    }

    private static int parse(String s) {
        try { return Integer.parseInt(s); } catch (NumberFormatException e) { return 0; }
    }

    /* The locale of a request's codes, of three letters or two ("rus", "RUS"), with codes of two. */
    private static Locale localeOf(String lang, String country, String variant) {
        return TtsEngines.normalizeTTSLocale(new Locale(lang == null ? "" : lang, country == null ? "" : country, variant == null ? "" : variant));
    }

    /* Whether two locales are of one language (Norwegian's two codes as one, Bokmål being the one Windows has). */
    private static boolean sameLanguage(Locale a, Locale b) {
        String x = a.getLanguage(), y = b.getLanguage();
        if ("no".equals(x)) x = "nb";
        if ("no".equals(y)) y = "nb";
        return !x.isEmpty() && x.equals(y);
    }

    /** As TextToSpeech.isLanguageAvailable answers for the locale: a voice of its language and country, of its language, or none. */
    static int availability(Locale wanted) {
        boolean language = false;
        for (WinVoice v : voices()) {
            if (!sameLanguage(v.locale, wanted)) continue;
            if (!wanted.getCountry().isEmpty() && wanted.getCountry().equals(v.locale.getCountry())) return TextToSpeech.LANG_COUNTRY_AVAILABLE;
            language = true;
        }
        if (language) return TextToSpeech.LANG_AVAILABLE;
        // (a language voices could be added for, only where the host has speech at all: Aurora has no installable voices)
        if (sHostSpeech) for (String tag : WINDOWS_LANGUAGES) if (sameLanguage(Locale.forLanguageTag(tag), wanted)) return TextToSpeech.LANG_MISSING_DATA;
        return TextToSpeech.LANG_NOT_SUPPORTED;
    }

    /**
     * The voice that speaks the locale: of its language and country, Windows' default one of them first; else of its language,
     * Windows' default first; null where none is of its language.
     */
    static WinVoice voiceFor(Locale wanted) {
        WinVoice country = null, language = null;
        for (WinVoice v : voices()) {
            if (!sameLanguage(v.locale, wanted)) continue;
            boolean sameCountry = !wanted.getCountry().isEmpty() && wanted.getCountry().equals(v.locale.getCountry());
            if (sameCountry && (country == null || v.isDefault)) country = v;
            if (language == null || v.isDefault) language = v;
        }
        return country != null ? country : language;
    }

    static WinVoice voiceNamed(String name) {
        if (name == null || name.isEmpty()) return null;
        for (WinVoice v : voices()) if (v.name.equals(name)) return v;
        return null;
    }

    /* The voice of a request: the one it names, else one of its language, else Windows' default (or the first). */
    private static WinVoice voiceOf(SynthesisRequest r, List<WinVoice> all) {
        WinVoice v = voiceNamed(r.getVoiceName());
        if (v != null) return v;
        Locale wanted = localeOf(r.getLanguage(), r.getCountry(), r.getVariant());
        v = voiceFor(wanted);
        if (v != null) return v;
        for (WinVoice d : all) if (d.isDefault) v = d;
        if (v == null) v = all.get(0);
        Log.w(TAG, "speech: no voice of " + wanted.toLanguageTag() + " in Windows: " + v.name + " speaks it");
        return v;
    }

    // ---- the text as SSML

    /**
     * The pieces the text is made in, as {start, end}: its sentences (to a full stop, a question or exclamation mark, an
     * ellipsis, a semicolon or a line's end, and the spaces after it), one of less than 40 characters joined to the next, one of
     * more than 400 cut at its last space before that. None for a text of spaces alone.
     */
    static List<int[]> pieces(String text) {
        ArrayList<int[]> l = new ArrayList<>();
        int n = text.length(), start = 0;
        while (start < n && Character.isWhitespace(text.charAt(start))) start++;
        int i = start;
        while (start < n) {
            boolean end = false;
            if (i >= n) end = true;
            else {
                char c = text.charAt(i);
                if ((c == '.' || c == '!' || c == '?' || c == '…' || c == ';' || c == '\n') && (i + 1 >= n || Character.isWhitespace(text.charAt(i + 1)))) {
                    while (i + 1 < n && Character.isWhitespace(text.charAt(i + 1))) i++;
                    end = i + 1 - start >= 40;
                }
                if (!end && i + 1 - start >= 400) {
                    int space = i;
                    while (space > start && !Character.isWhitespace(text.charAt(space))) space--;
                    if (space > start) i = space;
                    end = true;
                }
            }
            if (end) {
                int stop = Math.min(i + 1, n);
                if (stop > start) l.add(new int[] { start, stop });
                start = stop;
                while (start < n && Character.isWhitespace(text.charAt(start))) start++;
                i = start;
            } else {
                i++;
            }
        }
        return l;
    }

    /**
     * The piece text[from, to) as SSML for Windows' synthesizer, in the voice's language: a <prosody> with the rate (a
     * multiplier: 100 is 1) and the pitch (in semitones: 200, twice the frequency, is an octave up) where they are not the
     * usual, and before each word -- a run of letters and digits within what spaces part -- a <mark> named by its number in
     * `words`, where {start, end} of it in the text is added. What XML cannot carry (controls, lone surrogates) is a space.
     */
    static String ssml(String text, int from, int to, Locale language, int rate, int pitch, List<int[]> words) {
        StringBuilder s = new StringBuilder((to - from) * 2 + 200);
        s.append("<speak version=\"1.0\" xmlns=\"http://www.w3.org/2001/10/synthesis\" xml:lang=\"").append(language.toLanguageTag()).append("\">");
        boolean prosody = rate != 100 || pitch != 100;
        if (prosody) s.append("<prosody rate=\"").append(rateOf(rate)).append("\" pitch=\"").append(pitchOf(pitch)).append("\">");
        int i = from;
        while (i < to) {
            if (Character.isWhitespace(text.charAt(i))) {
                escape(text, i, i + 1, s);
                i++;
                continue;
            }
            int end = i;
            while (end < to && !Character.isWhitespace(text.charAt(end))) end++;
            int first = i, last = end;
            while (first < end && !Character.isLetterOrDigit(text.codePointAt(first))) first++;
            while (last > first && !Character.isLetterOrDigit(text.codePointBefore(last))) last--;
            escape(text, i, first, s);
            if (first < last) {
                s.append("<mark name=\"").append(words.size()).append("\"/>");
                words.add(new int[] { first, last });
                escape(text, first, end, s);
            }
            i = end;
        }
        if (prosody) s.append("</prosody>");
        return s.append("</speak>").toString();
    }

    static String rateOf(int rate) { return String.format(Locale.ROOT, "%.2f", Math.max(10, rate) / 100.0); }

    static String pitchOf(int pitch) {
        double semitones = 12 * Math.log(Math.max(10, pitch) / 100.0) / Math.log(2);
        return String.format(Locale.ROOT, "%+.1fst", semitones);
    }

    private static void escape(String text, int from, int to, StringBuilder s) {
        for (int i = from; i < to; i++) {
            char c = text.charAt(i);
            if (c == '&') s.append("&amp;");
            else if (c == '<') s.append("&lt;");
            else if (c == '>') s.append("&gt;");
            else if (c == '"') s.append("&quot;");
            else if (c == '\'') s.append("&apos;");
            else if (c < 0x20 && c != '\t' && c != '\n' && c != '\r') s.append(' ');
            else if (c == 0xFFFE || c == 0xFFFF) s.append(' ');
            else if (Character.isHighSurrogate(c)) {
                if (i + 1 < to && Character.isLowSurrogate(text.charAt(i + 1))) s.append(c).append(text.charAt(++i));
                else s.append(' ');
            } else if (Character.isLowSurrogate(c)) s.append(' ');
            else s.append(c);
        }
    }

    // ---- the engine

    /** What the shell made of a piece: its samples, its format, and its marks' numbers and frames, or how it ended. */
    static final class Made {
        final short[] pcm;
        final int status, rate, channels;
        final int[] marks;
        Made(short[] pcm, int[] info) {
            this.pcm = pcm;
            status = info[0];
            rate = info[1];
            channels = info[2];
            int n = Math.max(0, Math.min(info[3], (info.length - 4) / 2));
            marks = java.util.Arrays.copyOfRange(info, 4, 4 + 2 * n);
        }
    }

    static Made make(WinVoice voice, String ssml, int marks) {
        int[] info = new int[4 + 2 * marks];
        info[0] = -1;
        return new Made(Native.speechSynthesize(voice.id, ssml, info), info);
    }

    /** Megler's engine, a TextToSpeechService of the system's in the app's process (bind). */
    public static final class Engine extends TextToSpeechService {
        private volatile String[] mLanguage = { "", "", "" };
        /* How many times it has been stopped: a synthesis begun before a stop goes no further. */
        private final AtomicInteger mStops = new AtomicInteger();
        private ExecutorService mMaker;
        private int mLastRate = 16000;
        private String mSaid;

        @Override
        public void onCreate() {
            mMaker = Executors.newSingleThreadExecutor(r -> {
                Thread t = new Thread(r, "megler-speech");
                t.setDaemon(true);
                return t;
            });
            super.onCreate();
        }

        @Override
        public void onDestroy() {
            super.onDestroy();
            mMaker.shutdownNow();
        }

        @Override
        protected int onIsLanguageAvailable(String lang, String country, String variant) { return availability(localeOf(lang, country, variant)); }

        @Override
        protected String[] onGetLanguage() { return mLanguage; }

        @Override
        protected int onLoadLanguage(String lang, String country, String variant) {
            int r = availability(localeOf(lang, country, variant));
            if (r >= TextToSpeech.LANG_AVAILABLE) mLanguage = new String[] { lang, country == null ? "" : country, variant == null ? "" : variant };
            return r;
        }

        @Override
        protected Set<String> onGetFeaturesForLanguage(String lang, String country, String variant) {
            HashSet<String> f = new HashSet<>();
            if (availability(localeOf(lang, country, variant)) >= TextToSpeech.LANG_AVAILABLE) f.add(TextToSpeech.Engine.KEY_FEATURE_EMBEDDED_SYNTHESIS);
            return f;
        }

        @Override
        public List<Voice> onGetVoices() {
            ArrayList<Voice> l = new ArrayList<>();
            for (WinVoice v : voices()) l.add(new Voice(v.name, v.locale, Voice.QUALITY_NORMAL, Voice.LATENCY_NORMAL, false, new HashSet<String>()));
            return l;
        }

        @Override
        public String onGetDefaultVoiceNameFor(String lang, String country, String variant) {
            WinVoice v = voiceFor(localeOf(lang, country, variant));
            return v == null ? null : v.name;
        }

        @Override
        public int onIsValidVoiceName(String voiceName) { return voiceNamed(voiceName) != null ? TextToSpeech.SUCCESS : TextToSpeech.ERROR; }

        @Override
        public int onLoadVoice(String voiceName) {
            WinVoice v = voiceNamed(voiceName);
            if (v == null) return TextToSpeech.ERROR;
            mLanguage = TtsEngines.toOldLocaleStringFormat(v.locale);
            return TextToSpeech.SUCCESS;
        }

        @Override
        protected void onStop() {
            mStops.incrementAndGet();
            Native.speechStop();
        }

        @Override
        protected void onSynthesizeText(SynthesisRequest request, SynthesisCallback callback) {
            final int stops = mStops.get();
            List<WinVoice> all = voices();
            if (all.isEmpty()) {
                Log.w(TAG, "speech: no voice to speak with: Windows has none installed (its speech settings add them)");
                callback.error(TextToSpeech.ERROR_NOT_INSTALLED_YET);
                callback.done();
                return;
            }
            final WinVoice voice = voiceOf(request, all);
            final String text = request.getCharSequenceText() == null ? "" : request.getCharSequenceText().toString();
            final int rate = request.getSpeechRate() > 0 ? request.getSpeechRate() : 100, pitch = request.getPitch() > 0 ? request.getPitch() : 100;
            String said = voice.name + " " + rate + " " + pitch;
            if (!said.equals(mSaid)) {
                mSaid = said;
                Log.i(TAG, "speech: " + voice.name + " (" + voice.locale.toLanguageTag() + ") speaks, at " + rate + "% of its rate and " + pitch + "% of its pitch");
            }
            final List<int[]> pieces = pieces(text);
            if (pieces.isEmpty()) {
                // (nothing to say: the utterance begins and ends with no sound, as an engine's does)
                if (callback.start(mLastRate, android.media.AudioFormat.ENCODING_PCM_16BIT, 1) == TextToSpeech.SUCCESS) callback.done();
                return;
            }
            final List<List<int[]>> words = new ArrayList<>();
            Future<Made> next = submit(voice, text, pieces.get(0), rate, pitch, words, stops);
            boolean started = false;
            long base = 0;
            for (int k = 0; k < pieces.size(); k++) {
                Made made;
                try {
                    made = next.get();
                } catch (Exception e) {
                    made = null;
                }
                List<int[]> pieceWords = words.get(k);
                next = k + 1 < pieces.size() && stops == mStops.get() ? submit(voice, text, pieces.get(k + 1), rate, pitch, words, stops) : null;
                // (stopped: the callback has told the caller, and says STOPPED to what is handed it)
                if (stops != mStops.get()) {
                    if (next != null) next.cancel(true);
                    return;
                }
                if (made == null || made.pcm == null) {
                    Log.w(TAG, "speech: " + voice.name + " could not say a piece of " + (pieces.get(k)[1] - pieces.get(k)[0]) + " characters ("
                        + (made == null ? "no answer" : made.status == 1 ? "stopped" : "Windows failed") + ")");
                    if (next != null) next.cancel(true);
                    callback.error(TextToSpeech.ERROR_SYNTHESIS);
                    callback.done();
                    return;
                }
                if (!started) {
                    if (callback.start(made.rate, android.media.AudioFormat.ENCODING_PCM_16BIT, made.channels) != TextToSpeech.SUCCESS) {
                        if (next != null) next.cancel(true);
                        return;
                    }
                    started = true;
                    mLastRate = made.rate;
                }
                for (int m = 0; m + 1 < made.marks.length; m += 2) {
                    int number = made.marks[m];
                    if (number < 0 || number >= pieceWords.size()) continue;
                    int[] w = pieceWords.get(number);
                    callback.rangeStart((int) Math.min(Integer.MAX_VALUE, base + made.marks[m + 1]), w[0], w[1]);
                }
                if (!hand(callback, made.pcm)) {
                    if (next != null) next.cancel(true);
                    return;
                }
                base += made.pcm.length / Math.max(1, made.channels);
            }
            callback.done();
        }

        /* A piece made on the maker's thread; its words go into `words` in the pieces' order, before it is asked for. */
        private Future<Made> submit(final WinVoice voice, String text, int[] piece, int rate, int pitch, List<List<int[]>> words, final int stops) {
            final List<int[]> pieceWords = new ArrayList<>();
            final String ssml = ssml(text, piece[0], piece[1], voice.locale, rate, pitch, pieceWords);
            words.add(pieceWords);
            return mMaker.submit(() -> stops == mStops.get() ? make(voice, ssml, pieceWords.size()) : null);
        }

        /* The samples handed to the callback in 4 KB at a time, little-endian; false where it took no more (stopped). */
        private static boolean hand(SynthesisCallback callback, short[] pcm) {
            final int chunk = Math.min(4096, callback.getMaxBufferSize()) / 2;
            byte[] bytes = new byte[chunk * 2];
            for (int at = 0; at < pcm.length; at += chunk) {
                int n = Math.min(chunk, pcm.length - at);
                for (int j = 0; j < n; j++) {
                    short v = pcm[at + j];
                    bytes[2 * j] = (byte) v;
                    bytes[2 * j + 1] = (byte) (v >> 8);
                }
                if (callback.audioAvailable(bytes, 0, n * 2) != TextToSpeech.SUCCESS) return false;
            }
            return true;
        }
    }

    // ---- binding: the engine made once in the app's process, on the main thread

    private static Engine sEngine;
    private static final ArrayList<ServiceConnection> sConnections = new ArrayList<>();

    static ComponentName component() { return new ComponentName(PACKAGE, SERVICE); }

    private static boolean ours(Intent i) {
        String pkg = i.getComponent() != null ? i.getComponent().getPackageName() : i.getPackage();
        return PACKAGE.equals(pkg);
    }

    private static void onMain(Runnable r) {
        if (Looper.myLooper() == Looper.getMainLooper()) r.run();
        else new Handler(Looper.getMainLooper()).post(r);
    }

    /* The engine's context: the app's, but its package and application the engine's (TextToSpeechService finds its language by them). */
    private static Context engineContext() {
        return new ContextWrapper(ContextImpl.app()) {
            @Override public String getPackageName() { return PACKAGE; }
            @Override public ApplicationInfo getApplicationInfo() { return applicationInfo(); }
        };
    }

    /** Context.bindService of the engine (megler.Services.bind): made if it is not yet, bound, the connection told on the main thread. */
    static boolean bind(Context from, final Intent i, final ServiceConnection conn) {
        if (!ours(i)) return false;
        if (i.getComponent() != null && !SERVICE.equals(i.getComponent().getClassName())) return false;
        new Handler(Looper.getMainLooper()).post(() -> {
            try {
                if (sEngine == null) {
                    Engine e = new Engine();
                    e.meglerAttach(engineContext());
                    e.onCreate();
                    sEngine = e;
                }
                IBinder b = sEngine.onBind(i);
                synchronized (sConnections) { sConnections.add(conn); }
                if (!sSaidBound) {
                    sSaidBound = true;
                    Log.i(TAG, "ACL speech: TextToSpeech bound the system engine");
                }
                if (b != null) conn.onServiceConnected(component(), b);
                else conn.onNullBinding(component());
            } catch (Throwable t) {
                Log.e(TAG, "speech: binding the engine failed", t);
            }
        });
        return true;
    }

    /** Context.unbindService of one of the engine's connections: false where it is none of them. The engine goes with its last. */
    static boolean unbind(ServiceConnection conn) {
        synchronized (sConnections) {
            if (!sConnections.remove(conn)) return false;
            if (!sConnections.isEmpty()) return true;
        }
        onMain(() -> {
            synchronized (sConnections) { if (!sConnections.isEmpty() || sEngine == null) return; }
            Engine e = sEngine;
            sEngine = null;
            try { e.onDestroy(); } catch (Throwable t) { Log.e(TAG, "speech: the engine's onDestroy failed", t); }
        });
        return true;
    }

    // ---- the package manager's answers

    static ApplicationInfo applicationInfo() {
        ApplicationInfo a = new ApplicationInfo();
        a.packageName = a.processName = PACKAGE;
        a.nonLocalizedLabel = LABEL;
        a.flags = ApplicationInfo.FLAG_SYSTEM | ApplicationInfo.FLAG_INSTALLED | ApplicationInfo.FLAG_HAS_CODE;
        a.enabled = true;
        a.uid = 1000;
        a.targetSdkVersion = a.minSdkVersion = 28;
        return a;
    }

    static ServiceInfo serviceInfo() {
        ServiceInfo s = new ServiceInfo();
        s.packageName = PACKAGE;
        s.name = SERVICE;
        s.processName = PACKAGE;
        s.exported = true;
        s.enabled = true;
        s.nonLocalizedLabel = LABEL;
        s.applicationInfo = applicationInfo();
        return s;
    }

    private static ActivityInfo activityInfo(String name) {
        ActivityInfo a = new ActivityInfo();
        a.packageName = PACKAGE;
        a.name = name;
        a.processName = PACKAGE;
        a.exported = true;
        a.enabled = true;
        a.nonLocalizedLabel = LABEL;
        a.applicationInfo = applicationInfo();
        return a;
    }

    public static PackageInfo packageInfo(int flags) {
        PackageInfo p = new PackageInfo();
        p.packageName = PACKAGE;
        p.versionName = "1.0";
        p.versionCode = 1;
        p.applicationInfo = applicationInfo();
        if ((flags & PackageManager.GET_SERVICES) != 0) p.services = new ServiceInfo[] { serviceInfo() };
        if ((flags & PackageManager.GET_ACTIVITIES) != 0) p.activities = new ActivityInfo[] { activityInfo(CHECK), activityInfo(INSTALL), activityInfo(SAMPLE) };
        return p;
    }

    /** The engine's service where the intent reaches it: the action TTS_SERVICE, of no package or of the engine's; or it by name. */
    public static List<ResolveInfo> queryServices(Intent i) {
        String pkg = i.getComponent() != null ? i.getComponent().getPackageName() : i.getPackage();
        boolean reaches = i.getComponent() != null ? PACKAGE.equals(pkg) && SERVICE.equals(i.getComponent().getClassName())
            : TextToSpeech.Engine.INTENT_ACTION_TTS_SERVICE.equals(i.getAction()) && (pkg == null || PACKAGE.equals(pkg));
        if (!reaches) return Collections.emptyList();
        ResolveInfo r = new ResolveInfo();
        r.serviceInfo = serviceInfo();
        r.nonLocalizedLabel = LABEL;
        r.system = true;
        r.isDefault = true;
        return Collections.singletonList(r);
    }

    /** ServiceInfo of the engine's service by its name, or null. */
    public static ServiceInfo serviceInfo(ComponentName c) {
        return c != null && PACKAGE.equals(c.getPackageName()) && SERVICE.equals(c.getClassName()) ? serviceInfo() : null;
    }

    /* Which of the engine's activities the intent asks for: CHECK, INSTALL, SAMPLE, or null. One of no package goes to the app's
       own activity of the action where it has one (an engine app's), as Android would offer that one too. */
    private static String activityFor(Intent i) {
        String action = i.getAction(), pkg = i.getComponent() != null ? i.getComponent().getPackageName() : i.getPackage();
        if (pkg != null && !PACKAGE.equals(pkg)) return null;
        if (i.getComponent() != null) {
            String cls = i.getComponent().getClassName();
            return CHECK.equals(cls) || INSTALL.equals(cls) || SAMPLE.equals(cls) ? cls : null;
        }
        String which = TextToSpeech.Engine.ACTION_CHECK_TTS_DATA.equals(action) ? CHECK : TextToSpeech.Engine.ACTION_INSTALL_TTS_DATA.equals(action) ? INSTALL
            : TextToSpeech.Engine.ACTION_GET_SAMPLE_TEXT.equals(action) ? SAMPLE : null;
        if (which != null && pkg == null && Manifest.resolve(i) != null) return null;
        return which;
    }

    /** The engine's settings (TtsEngines.getSettingsIntent, the gear of Android's Settings' engine): Windows' speech settings. */
    public static Intent settingsIntent() { return new Intent().setClassName(PACKAGE, INSTALL); }

    /** What queryIntentActivities and resolveActivity answer for one of the engine's activities, or null. */
    public static ResolveInfo activityResolveInfo(Intent i) {
        String which = activityFor(i);
        if (which == null) return null;
        ResolveInfo r = new ResolveInfo();
        r.activityInfo = activityInfo(which);
        r.nonLocalizedLabel = LABEL;
        r.system = true;
        r.isDefault = true;
        return r;
    }

    // ---- the engine's activities (AppRunner.startActivity)

    /** One of the engine's activities started, answered here; false where the intent is for none of them. */
    static boolean request(final Activity caller, Intent i, final int request) {
        String which = activityFor(i);
        if (which == null) return false;
        if (INSTALL.equals(which)) {
            Log.i(TAG, "speech: the app asks for voices to be installed: the host has no speech settings page; RESULT_CANCELED follows");
            AppRunner.awaitWindowsPage(caller, request);
            return true;
        }
        final Intent data = new Intent();
        final int result;
        if (SAMPLE.equals(which)) {
            // (Android's Settings uses its own sample sentence of the language where the engine gives none)
            Locale l = localeOf(i.getStringExtra("language"), i.getStringExtra("country"), i.getStringExtra("variant"));
            result = availability(l) >= TextToSpeech.LANG_AVAILABLE ? TextToSpeech.LANG_AVAILABLE : TextToSpeech.LANG_NOT_SUPPORTED;
        } else {
            ArrayList<String> available = new ArrayList<>(), unavailable = new ArrayList<>(), wanted = i.getStringArrayListExtra(TextToSpeech.Engine.EXTRA_CHECK_VOICE_DATA_FOR);
            boolean all = true;
            for (WinVoice v : voices()) {
                String name = iso3(v.locale);
                if (!available.contains(name) && (wanted == null || wanted.isEmpty() || isWanted(wanted, v.locale))) available.add(name);
            }
            if (sHostSpeech) for (String tag : WINDOWS_LANGUAGES) {
                Locale l = Locale.forLanguageTag(tag);
                if (availability(l) >= TextToSpeech.LANG_AVAILABLE || (wanted != null && !wanted.isEmpty() && !isWanted(wanted, l))) continue;
                String name = iso3(l);
                if (!unavailable.contains(name)) unavailable.add(name);
            }
            if (wanted != null) for (String w : wanted) if (availability(checkLocale(w)) < TextToSpeech.LANG_AVAILABLE) all = false;
            data.putStringArrayListExtra(TextToSpeech.Engine.EXTRA_AVAILABLE_VOICES, available);
            data.putStringArrayListExtra(TextToSpeech.Engine.EXTRA_UNAVAILABLE_VOICES, unavailable);
            result = !available.isEmpty() && all ? TextToSpeech.Engine.CHECK_VOICE_DATA_PASS : TextToSpeech.Engine.CHECK_VOICE_DATA_FAIL;
            Log.i(TAG, "speech: the app checks for voices" + (wanted != null && !wanted.isEmpty() ? " of " + wanted : "") + ": " + available
                + (result == TextToSpeech.Engine.CHECK_VOICE_DATA_PASS ? ", there" : ", missing"));
        }
        if (caller != null && request >= 0) new Handler(Looper.getMainLooper()).post(() -> caller.meglerActivityResult(request, result, data));
        return true;
    }

    /* "rus-RUS", as Android's engines name a voice's language in their checks. */
    private static String iso3(Locale l) {
        try {
            return l.getISO3Language() + (l.getCountry().isEmpty() ? "" : "-" + l.getISO3Country());
        } catch (java.util.MissingResourceException e) {
            return l.toLanguageTag();
        }
    }

    /* A language as a check names it: "eng", "eng-USA", "en_US". */
    private static Locale checkLocale(String w) {
        String[] p = w.split("[-_]");
        return localeOf(p.length > 0 ? p[0] : "", p.length > 1 ? p[1] : "", p.length > 2 ? p[2] : "");
    }

    private static boolean isWanted(List<String> wanted, Locale l) {
        for (String w : wanted) {
            Locale x = checkLocale(w);
            if (sameLanguage(x, l) && (x.getCountry().isEmpty() || x.getCountry().equals(l.getCountry()))) return true;
        }
        return false;
    }
}
