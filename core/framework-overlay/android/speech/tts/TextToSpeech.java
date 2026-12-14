// Overlay of core/framework/gen-src/android/speech/tts/TextToSpeech.java (tools/build-framework.sh). It differs in being
// Android's (9's, with the later calls apps make): the generated stub bound no engine and never called its OnInitListener,
// and every speak went nowhere. Top Reader said "Модуль синтеза речи не готов" (the speech module is not ready) at each word
// it was asked to read out (a Lumia 550, 0.1.0.734). Now it binds an engine as Android's does -- the one asked for, else the
// user's default (Settings.Secure.TTS_DEFAULT_SYNTH), else the first system engine the package manager lists for the action
// TTS_SERVICE -- and talks to its TextToSpeechService through ITextToSpeechService: the engine every app has is Megler's own,
// megler.Speech, with Windows' voices; an engine app the phone has is found too (megler.PhoneApps, megler.HostedApps).
// OnInitListener hears SUCCESS on the main thread once the engine is bound and the default language set up, ERROR where no
// engine binds. An UtteranceProgressListener hears an engine's onStart, onDone, onError, onStop, onRangeStart and the rest on
// the engine's threads, as Android's hears them on a binder thread; onError with the engine's error code, as Android 10 and
// later give it.
package android.speech.tts;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.media.AudioAttributes;
import android.net.Uri;
import android.os.AsyncTask;
import android.os.Bundle;
import android.os.IBinder;
import android.os.ParcelFileDescriptor;
import android.os.RemoteException;
import android.text.TextUtils;
import android.util.Log;
import java.io.File;
import java.io.IOException;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.MissingResourceException;
import java.util.Set;

public class TextToSpeech {
    private static final String TAG = "TextToSpeech";

    public static final int SUCCESS = 0, ERROR = -1, STOPPED = -2;
    public static final int ERROR_SYNTHESIS = -3, ERROR_SERVICE = -4, ERROR_OUTPUT = -5, ERROR_NETWORK = -6, ERROR_NETWORK_TIMEOUT = -7,
        ERROR_INVALID_REQUEST = -8, ERROR_NOT_INSTALLED_YET = -9;
    public static final int QUEUE_FLUSH = 0, QUEUE_ADD = 1;
    static final int QUEUE_DESTROY = 2;
    public static final int LANG_COUNTRY_VAR_AVAILABLE = 2, LANG_COUNTRY_AVAILABLE = 1, LANG_AVAILABLE = 0, LANG_MISSING_DATA = -1, LANG_NOT_SUPPORTED = -2;
    public static final String ACTION_TTS_QUEUE_PROCESSING_COMPLETED = "android.speech.tts.TTS_QUEUE_PROCESSING_COMPLETED";

    public interface OnInitListener { void onInit(int status); }

    @Deprecated
    public interface OnUtteranceCompletedListener { void onUtteranceCompleted(String utteranceId); }

    public class Engine {
        public static final int DEFAULT_RATE = 100, DEFAULT_PITCH = 100;
        public static final float DEFAULT_VOLUME = 1.0f, DEFAULT_PAN = 0.0f;
        @Deprecated public static final int USE_DEFAULTS = 0;
        @Deprecated public static final String DEFAULT_ENGINE = "com.svox.pico";
        public static final int DEFAULT_STREAM = 3;
        public static final int CHECK_VOICE_DATA_PASS = 1, CHECK_VOICE_DATA_FAIL = 0;
        @Deprecated public static final int CHECK_VOICE_DATA_BAD_DATA = -1, CHECK_VOICE_DATA_MISSING_DATA = -2, CHECK_VOICE_DATA_MISSING_VOLUME = -3;
        public static final String INTENT_ACTION_TTS_SERVICE = "android.intent.action.TTS_SERVICE";
        public static final String SERVICE_META_DATA = "android.speech.tts";
        public static final String ACTION_INSTALL_TTS_DATA = "android.speech.tts.engine.INSTALL_TTS_DATA";
        public static final String ACTION_TTS_DATA_INSTALLED = "android.speech.tts.engine.TTS_DATA_INSTALLED";
        public static final String ACTION_CHECK_TTS_DATA = "android.speech.tts.engine.CHECK_TTS_DATA";
        public static final String ACTION_GET_SAMPLE_TEXT = "android.speech.tts.engine.GET_SAMPLE_TEXT";
        public static final String EXTRA_SAMPLE_TEXT = "sampleText";
        public static final String EXTRA_AVAILABLE_VOICES = "availableVoices";
        public static final String EXTRA_UNAVAILABLE_VOICES = "unavailableVoices";
        @Deprecated public static final String EXTRA_VOICE_DATA_ROOT_DIRECTORY = "dataRoot";
        @Deprecated public static final String EXTRA_VOICE_DATA_FILES = "dataFiles";
        @Deprecated public static final String EXTRA_VOICE_DATA_FILES_INFO = "dataFilesInfo";
        public static final String EXTRA_CHECK_VOICE_DATA_FOR = "checkVoiceDataFor";
        @Deprecated public static final String EXTRA_TTS_DATA_INSTALLED = "dataInstalled";
        @Deprecated public static final String KEY_PARAM_RATE = "rate";
        @Deprecated public static final String KEY_PARAM_VOICE_NAME = "voiceName";
        @Deprecated public static final String KEY_PARAM_LANGUAGE = "language";
        @Deprecated public static final String KEY_PARAM_COUNTRY = "country";
        @Deprecated public static final String KEY_PARAM_VARIANT = "variant";
        @Deprecated public static final String KEY_PARAM_ENGINE = "engine";
        @Deprecated public static final String KEY_PARAM_PITCH = "pitch";
        public static final String KEY_PARAM_STREAM = "streamType";
        public static final String KEY_PARAM_AUDIO_ATTRIBUTES = "audioAttributes";
        public static final String KEY_PARAM_UTTERANCE_ID = "utteranceId";
        public static final String KEY_PARAM_VOLUME = "volume";
        public static final String KEY_PARAM_PAN = "pan";
        @Deprecated public static final String KEY_FEATURE_NETWORK_SYNTHESIS = "networkTts";
        @Deprecated public static final String KEY_FEATURE_EMBEDDED_SYNTHESIS = "embeddedTts";
        public static final String KEY_PARAM_SESSION_ID = "sessionId";
        public static final String KEY_FEATURE_NETWORK_TIMEOUT_MS = "networkTimeoutMs";
        public static final String KEY_FEATURE_NETWORK_RETRIES_COUNT = "networkRetriesCount";
        public static final String KEY_FEATURE_NOT_INSTALLED = "notInstalled";
    }

    public static class EngineInfo {
        public String name, label;
        public int icon, priority;
        public boolean system;
        public EngineInfo() {}
        @Override public String toString() { return "EngineInfo{name=" + name + "}"; }
    }

    /* A call of the engine's, made with its interface. */
    private interface Action<R> { R run(ITextToSpeechService service) throws RemoteException; }

    private final Context mContext;
    private Connection mConnectingServiceConnection, mServiceConnection;
    private OnInitListener mInitListener;
    private volatile UtteranceProgressListener mUtteranceProgressListener;
    private final Object mStartLock = new Object();
    private String mRequestedEngine;
    private final boolean mUseFallback;
    private final Map<String, Uri> mEarcons = new HashMap<>();
    private final Map<CharSequence, Uri> mUtterances = new HashMap<>();
    private final Bundle mParams = new Bundle();
    private final TtsEngines mEnginesHelper;
    private volatile String mCurrentEngine;

    public TextToSpeech(Context context, OnInitListener listener) { this(context, listener, null); }
    public TextToSpeech(Context context, OnInitListener listener, String engine) { this(context, listener, engine, null, true); }
    public TextToSpeech(Context context, OnInitListener listener, String engine, String packageName, boolean useFallback) {
        mContext = context;
        mInitListener = listener;
        mRequestedEngine = engine;
        mUseFallback = useFallback;
        mEnginesHelper = new TtsEngines(mContext);
        initTts();
    }

    private <R> R runActionNoReconnect(Action<R> action, R errorResult, String method, boolean onlyEstablishedConnection) {
        return runAction(action, errorResult, method, false, onlyEstablishedConnection);
    }
    private <R> R runAction(Action<R> action, R errorResult, String method) { return runAction(action, errorResult, method, true, true); }
    private <R> R runAction(Action<R> action, R errorResult, String method, boolean reconnect, boolean onlyEstablishedConnection) {
        synchronized (mStartLock) {
            if (mServiceConnection == null) {
                Log.w(TAG, method + " failed: not bound to TTS engine");
                return errorResult;
            }
            return mServiceConnection.runAction(action, errorResult, method, reconnect, onlyEstablishedConnection);
        }
    }

    private int initTts() {
        if (mRequestedEngine != null) {
            if (mEnginesHelper.isEngineInstalled(mRequestedEngine)) {
                if (connectToEngine(mRequestedEngine)) {
                    mCurrentEngine = mRequestedEngine;
                    return SUCCESS;
                } else if (!mUseFallback) {
                    mCurrentEngine = null;
                    dispatchOnInit(ERROR);
                    return ERROR;
                }
            } else if (!mUseFallback) {
                Log.i(TAG, "Requested engine not installed: " + mRequestedEngine);
                mCurrentEngine = null;
                dispatchOnInit(ERROR);
                return ERROR;
            }
        }
        final String defaultEngine = getDefaultEngine();
        if (defaultEngine != null && !defaultEngine.equals(mRequestedEngine) && connectToEngine(defaultEngine)) {
            mCurrentEngine = defaultEngine;
            return SUCCESS;
        }
        final String highestRanked = mEnginesHelper.getHighestRankedEngineName();
        if (highestRanked != null && !highestRanked.equals(mRequestedEngine) && !highestRanked.equals(defaultEngine) && connectToEngine(highestRanked)) {
            mCurrentEngine = highestRanked;
            return SUCCESS;
        }
        mCurrentEngine = null;
        dispatchOnInit(ERROR);
        return ERROR;
    }

    private boolean connectToEngine(String engine) {
        Connection connection = new Connection();
        Intent intent = new Intent(Engine.INTENT_ACTION_TTS_SERVICE).setPackage(engine);
        if (!mContext.bindService(intent, connection, Context.BIND_AUTO_CREATE)) {
            Log.e(TAG, "Failed to bind to " + engine);
            return false;
        }
        Log.i(TAG, "Sucessfully bound to " + engine);
        mConnectingServiceConnection = connection;
        return true;
    }

    private void dispatchOnInit(int result) {
        synchronized (mStartLock) {
            if (mInitListener != null) {
                mInitListener.onInit(result);
                mInitListener = null;
            }
        }
    }

    private IBinder getCallerIdentity() { return mServiceConnection.getCallerIdentity(); }

    public void shutdown() {
        synchronized (mStartLock) {
            if (mConnectingServiceConnection != null) {
                mContext.unbindService(mConnectingServiceConnection);
                mConnectingServiceConnection = null;
                return;
            }
        }
        runActionNoReconnect(service -> {
            service.setCallback(getCallerIdentity(), null);
            service.stop(getCallerIdentity());
            mServiceConnection.disconnect();
            mServiceConnection = null;
            mCurrentEngine = null;
            return null;
        }, null, "shutdown", false);
    }

    public int addSpeech(String text, String packagename, int resourceId) { return addSpeech((CharSequence) text, packagename, resourceId); }
    public int addSpeech(CharSequence text, String packagename, int resourceId) {
        synchronized (mStartLock) { mUtterances.put(text, makeResourceUri(packagename, resourceId)); }
        return SUCCESS;
    }
    public int addSpeech(String text, String filename) {
        synchronized (mStartLock) { mUtterances.put(text, Uri.parse(filename)); }
        return SUCCESS;
    }
    public int addSpeech(CharSequence text, File file) {
        synchronized (mStartLock) { mUtterances.put(text, Uri.fromFile(file)); }
        return SUCCESS;
    }
    public int addSpeech(CharSequence text, Uri uri) {
        synchronized (mStartLock) { mUtterances.put(text, uri); }
        return SUCCESS;
    }
    public int addEarcon(String earcon, String packagename, int resourceId) {
        synchronized (mStartLock) { mEarcons.put(earcon, makeResourceUri(packagename, resourceId)); }
        return SUCCESS;
    }
    @Deprecated public int addEarcon(String earcon, String filename) {
        synchronized (mStartLock) { mEarcons.put(earcon, Uri.parse(filename)); }
        return SUCCESS;
    }
    public int addEarcon(String earcon, File file) {
        synchronized (mStartLock) { mEarcons.put(earcon, Uri.fromFile(file)); }
        return SUCCESS;
    }
    public int addEarcon(String earcon, Uri uri) {
        synchronized (mStartLock) { mEarcons.put(earcon, uri); }
        return SUCCESS;
    }
    private static Uri makeResourceUri(String packageName, int resourceId) {
        return new Uri.Builder().scheme("android.resource").encodedAuthority(packageName).appendEncodedPath(String.valueOf(resourceId)).build();
    }

    public int speak(final CharSequence text, final int queueMode, final Bundle params, final String utteranceId) {
        return runAction(service -> {
            Uri utteranceUri = mUtterances.get(text);
            if (utteranceUri != null) return service.playAudio(getCallerIdentity(), utteranceUri, queueMode, getParams(params), utteranceId);
            return service.speak(getCallerIdentity(), text, queueMode, getParams(params), utteranceId);
        }, ERROR, "speak");
    }
    @Deprecated public int speak(String text, int queueMode, HashMap<String, String> params) {
        return speak(text, queueMode, convertParamsHashMaptoBundle(params), params == null ? null : params.get(Engine.KEY_PARAM_UTTERANCE_ID));
    }

    public int playEarcon(final String earcon, final int queueMode, final Bundle params, final String utteranceId) {
        return runAction(service -> {
            Uri earconUri = mEarcons.get(earcon);
            if (earconUri == null) return ERROR;
            return service.playAudio(getCallerIdentity(), earconUri, queueMode, getParams(params), utteranceId);
        }, ERROR, "playEarcon");
    }
    @Deprecated public int playEarcon(String earcon, int queueMode, HashMap<String, String> params) {
        return playEarcon(earcon, queueMode, convertParamsHashMaptoBundle(params), params == null ? null : params.get(Engine.KEY_PARAM_UTTERANCE_ID));
    }

    public int playSilentUtterance(final long durationInMs, final int queueMode, final String utteranceId) {
        return runAction(service -> service.playSilence(getCallerIdentity(), durationInMs, queueMode, utteranceId), ERROR, "playSilentUtterance");
    }
    @Deprecated public int playSilence(long durationInMs, int queueMode, HashMap<String, String> params) {
        return playSilentUtterance(durationInMs, queueMode, params == null ? null : params.get(Engine.KEY_PARAM_UTTERANCE_ID));
    }

    @Deprecated public Set<String> getFeatures(final Locale locale) {
        return runAction(service -> {
            String[] features;
            try {
                features = service.getFeaturesForLanguage(locale.getISO3Language(), locale.getISO3Country(), locale.getVariant());
            } catch (MissingResourceException e) {
                Log.w(TAG, "Couldn't retrieve 3 letter ISO 639-2/T language and/or ISO 3166 country code for locale: " + locale, e);
                return null;
            }
            if (features == null) return null;
            Set<String> set = new HashSet<>();
            Collections.addAll(set, features);
            return set;
        }, null, "getFeatures");
    }

    public boolean isSpeaking() { return runAction(service -> service.isSpeaking(), false, "isSpeaking"); }

    public int stop() { return runAction(service -> service.stop(getCallerIdentity()), ERROR, "stop"); }

    public int setSpeechRate(float speechRate) {
        if (speechRate > 0.0f) {
            int intRate = (int) (speechRate * 100);
            if (intRate > 0) {
                synchronized (mStartLock) { mParams.putInt(Engine.KEY_PARAM_RATE, intRate); }
                return SUCCESS;
            }
        }
        return ERROR;
    }

    public int setPitch(float pitch) {
        if (pitch > 0.0f) {
            int intPitch = (int) (pitch * 100);
            if (intPitch > 0) {
                synchronized (mStartLock) { mParams.putInt(Engine.KEY_PARAM_PITCH, intPitch); }
                return SUCCESS;
            }
        }
        return ERROR;
    }

    public int setAudioAttributes(AudioAttributes audioAttributes) {
        if (audioAttributes == null) return ERROR;
        synchronized (mStartLock) { mParams.putParcelable(Engine.KEY_PARAM_AUDIO_ATTRIBUTES, audioAttributes); }
        return SUCCESS;
    }

    public String getCurrentEngine() { return mCurrentEngine; }

    @Deprecated public Locale getDefaultLanguage() {
        return runAction(service -> {
            String[] l = service.getClientDefaultLanguage();
            return new Locale(l[0], l[1], l[2]);
        }, null, "getDefaultLanguage");
    }

    public int setLanguage(final Locale loc) {
        return runAction(service -> {
            if (loc == null) return LANG_NOT_SUPPORTED;
            String language, country;
            try {
                language = loc.getISO3Language();
            } catch (MissingResourceException e) {
                Log.w(TAG, "Couldn't retrieve ISO 639-2/T language code for locale: " + loc, e);
                return LANG_NOT_SUPPORTED;
            }
            try {
                country = loc.getISO3Country();
            } catch (MissingResourceException e) {
                Log.w(TAG, "Couldn't retrieve ISO 3166 country code for locale: " + loc, e);
                return LANG_NOT_SUPPORTED;
            }
            String variant = loc.getVariant();
            int result = service.isLanguageAvailable(language, country, variant);
            if (result >= LANG_AVAILABLE) {
                // The engine's voice for the language, which becomes this one's voice.
                String voiceName = service.getDefaultVoiceNameFor(language, country, variant);
                if (TextUtils.isEmpty(voiceName)) {
                    Log.w(TAG, "Couldn't find the default voice for " + language + "-" + country + "-" + variant);
                    return LANG_NOT_SUPPORTED;
                }
                if (service.loadVoice(getCallerIdentity(), voiceName) == ERROR) {
                    Log.w(TAG, "The service claimed " + language + "-" + country + "-" + variant + " was available with voice name " + voiceName
                        + " but loadVoice returned ERROR");
                    return LANG_NOT_SUPPORTED;
                }
                Voice voice = getVoice(service, voiceName);
                if (voice == null) {
                    Log.w(TAG, "getDefaultVoiceNameFor returned " + voiceName + " for locale " + language + "-" + country + "-" + variant + " but getVoice returns null");
                    return LANG_NOT_SUPPORTED;
                }
                synchronized (mStartLock) {
                    mParams.putString(Engine.KEY_PARAM_VOICE_NAME, voiceName);
                    putLocale(voice.getLocale());
                }
            }
            return result;
        }, LANG_NOT_SUPPORTED, "setLanguage");
    }

    /* The locale's codes of three letters in the parameters every request takes ("rus", "RUS"), as Android keeps them. */
    private void putLocale(Locale l) {
        String language = "", country = "";
        try { language = l.getISO3Language(); } catch (MissingResourceException e) { Log.w(TAG, "Couldn't retrieve ISO 639-2/T language code for locale: " + l, e); }
        try { country = l.getISO3Country(); } catch (MissingResourceException e) { Log.w(TAG, "Couldn't retrieve ISO 3166 country code for locale: " + l, e); }
        mParams.putString(Engine.KEY_PARAM_LANGUAGE, language);
        mParams.putString(Engine.KEY_PARAM_COUNTRY, country);
        mParams.putString(Engine.KEY_PARAM_VARIANT, l.getVariant());
    }

    @Deprecated public Locale getLanguage() {
        return runAction(service -> new Locale(mParams.getString(Engine.KEY_PARAM_LANGUAGE, ""), mParams.getString(Engine.KEY_PARAM_COUNTRY, ""),
            mParams.getString(Engine.KEY_PARAM_VARIANT, "")), null, "getLanguage");
    }

    public Set<Locale> getAvailableLanguages() {
        return runAction(service -> {
            List<Voice> voices = service.getVoices();
            HashSet<Locale> locales = new HashSet<>();
            if (voices != null) for (Voice v : voices) locales.add(v.getLocale());
            return locales;
        }, null, "getAvailableLanguages");
    }

    public Set<Voice> getVoices() {
        return runAction(service -> {
            List<Voice> voices = service.getVoices();
            return voices != null ? new HashSet<>(voices) : new HashSet<Voice>();
        }, null, "getVoices");
    }

    public int setVoice(final Voice voice) {
        return runAction(service -> {
            int result = service.loadVoice(getCallerIdentity(), voice.getName());
            if (result == SUCCESS) {
                synchronized (mStartLock) {
                    mParams.putString(Engine.KEY_PARAM_VOICE_NAME, voice.getName());
                    putLocale(voice.getLocale());
                }
            }
            return result;
        }, LANG_NOT_SUPPORTED, "setVoice");
    }

    public Voice getVoice() {
        return runAction(service -> {
            String voiceName = mParams.getString(Engine.KEY_PARAM_VOICE_NAME, "");
            return TextUtils.isEmpty(voiceName) ? null : getVoice(service, voiceName);
        }, null, "getVoice");
    }

    private Voice getVoice(ITextToSpeechService service, String voiceName) throws RemoteException {
        List<Voice> voices = service.getVoices();
        if (voices == null) {
            Log.w(TAG, "getVoices returned null");
            return null;
        }
        for (Voice v : voices) if (v.getName().equals(voiceName)) return v;
        Log.w(TAG, "Could not find voice " + voiceName + " in voice list");
        return null;
    }

    public Voice getDefaultVoice() {
        return runAction(service -> {
            String[] l = service.getClientDefaultLanguage();
            if (l == null || l.length == 0) {
                Log.e(TAG, "service.getClientDefaultLanguage() returned empty array");
                return null;
            }
            String language = l[0], country = l.length > 1 ? l[1] : "", variant = l.length > 2 ? l[2] : "";
            if (service.isLanguageAvailable(language, country, variant) < LANG_AVAILABLE) return null;
            String voiceName = service.getDefaultVoiceNameFor(language, country, variant);
            if (TextUtils.isEmpty(voiceName)) return null;
            List<Voice> voices = service.getVoices();
            if (voices == null) return null;
            for (Voice v : voices) if (v.getName().equals(voiceName)) return v;
            return null;
        }, null, "getDefaultVoice");
    }

    public int isLanguageAvailable(final Locale loc) {
        return runAction(service -> {
            String language, country;
            try {
                language = loc.getISO3Language();
            } catch (MissingResourceException e) {
                Log.w(TAG, "Couldn't retrieve ISO 639-2/T language code for locale: " + loc, e);
                return LANG_NOT_SUPPORTED;
            }
            try {
                country = loc.getISO3Country();
            } catch (MissingResourceException e) {
                Log.w(TAG, "Couldn't retrieve ISO 3166 country code for locale: " + loc, e);
                return LANG_NOT_SUPPORTED;
            }
            return service.isLanguageAvailable(language, country, loc.getVariant());
        }, LANG_NOT_SUPPORTED, "isLanguageAvailable");
    }

    public int synthesizeToFile(final CharSequence text, final Bundle params, final ParcelFileDescriptor fileDescriptor, final String utteranceId) {
        return runAction(service -> service.synthesizeToFileDescriptor(getCallerIdentity(), text, fileDescriptor, getParams(params), utteranceId),
            ERROR, "synthesizeToFile");
    }

    public int synthesizeToFile(final CharSequence text, final Bundle params, final File file, final String utteranceId) {
        if (file.exists() && !file.canWrite()) {
            Log.e(TAG, "Can't write to " + file);
            return ERROR;
        }
        try (ParcelFileDescriptor fd = ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_WRITE_ONLY | ParcelFileDescriptor.MODE_CREATE
                | ParcelFileDescriptor.MODE_TRUNCATE)) {
            return synthesizeToFile(text, params, fd, utteranceId);
        } catch (IOException e) {
            Log.e(TAG, "Opening file " + file + " failed", e);
            return ERROR;
        }
    }

    @Deprecated public int synthesizeToFile(String text, HashMap<String, String> params, String filename) {
        return synthesizeToFile(text, convertParamsHashMaptoBundle(params), new File(filename), params == null ? null : params.get(Engine.KEY_PARAM_UTTERANCE_ID));
    }

    private Bundle convertParamsHashMaptoBundle(HashMap<String, String> params) {
        if (params == null || params.isEmpty()) return null;
        Bundle bundle = new Bundle();
        copyIntParam(bundle, params, Engine.KEY_PARAM_STREAM);
        copyIntParam(bundle, params, Engine.KEY_PARAM_SESSION_ID);
        copyStringParam(bundle, params, Engine.KEY_PARAM_UTTERANCE_ID);
        copyFloatParam(bundle, params, Engine.KEY_PARAM_VOLUME);
        copyFloatParam(bundle, params, Engine.KEY_PARAM_PAN);
        copyStringParam(bundle, params, Engine.KEY_FEATURE_NETWORK_SYNTHESIS);
        copyStringParam(bundle, params, Engine.KEY_FEATURE_EMBEDDED_SYNTHESIS);
        copyIntParam(bundle, params, Engine.KEY_FEATURE_NETWORK_TIMEOUT_MS);
        copyIntParam(bundle, params, Engine.KEY_FEATURE_NETWORK_RETRIES_COUNT);
        // An engine's own parameters, named with its package.
        if (!TextUtils.isEmpty(mCurrentEngine))
            for (Map.Entry<String, String> e : params.entrySet())
                if (e.getKey() != null && e.getKey().startsWith(mCurrentEngine)) bundle.putString(e.getKey(), e.getValue());
        return bundle;
    }

    private Bundle getParams(Bundle params) {
        synchronized (mStartLock) {
            if (params == null || params.isEmpty()) return new Bundle(mParams);
            Bundle bundle = new Bundle(mParams);
            bundle.putAll(params);
            verifyIntegerBundleParam(bundle, Engine.KEY_PARAM_STREAM);
            verifyIntegerBundleParam(bundle, Engine.KEY_PARAM_SESSION_ID);
            verifyStringBundleParam(bundle, Engine.KEY_PARAM_UTTERANCE_ID);
            verifyFloatBundleParam(bundle, Engine.KEY_PARAM_VOLUME);
            verifyFloatBundleParam(bundle, Engine.KEY_PARAM_PAN);
            verifyBooleanBundleParam(bundle, Engine.KEY_FEATURE_NETWORK_SYNTHESIS);
            verifyBooleanBundleParam(bundle, Engine.KEY_FEATURE_EMBEDDED_SYNTHESIS);
            verifyIntegerBundleParam(bundle, Engine.KEY_FEATURE_NETWORK_TIMEOUT_MS);
            verifyIntegerBundleParam(bundle, Engine.KEY_FEATURE_NETWORK_RETRIES_COUNT);
            return bundle;
        }
    }

    private static void verifyIntegerBundleParam(Bundle bundle, String key) {
        if (bundle.containsKey(key) && !(bundle.get(key) instanceof Integer || bundle.get(key) instanceof Long)) {
            bundle.remove(key);
            Log.w(TAG, "Synthesis request paramter " + key + " containst value  with invalid type. Should be an Integer or a Long");
        }
    }
    private static void verifyStringBundleParam(Bundle bundle, String key) {
        if (bundle.containsKey(key) && !(bundle.get(key) instanceof String)) {
            bundle.remove(key);
            Log.w(TAG, "Synthesis request paramter " + key + " containst value  with invalid type. Should be a String");
        }
    }
    private static void verifyBooleanBundleParam(Bundle bundle, String key) {
        if (bundle.containsKey(key) && !(bundle.get(key) instanceof Boolean || bundle.get(key) instanceof String)) {
            bundle.remove(key);
            Log.w(TAG, "Synthesis request paramter " + key + " containst value  with invalid type. Should be a Boolean or String");
        }
    }
    private static void verifyFloatBundleParam(Bundle bundle, String key) {
        if (bundle.containsKey(key) && !(bundle.get(key) instanceof Float || bundle.get(key) instanceof Double)) {
            bundle.remove(key);
            Log.w(TAG, "Synthesis request paramter " + key + " containst value  with invalid type. Should be a Float or a Double");
        }
    }
    private static void copyStringParam(Bundle bundle, HashMap<String, String> params, String key) {
        String value = params.get(key);
        if (value != null) bundle.putString(key, value);
    }
    private static void copyIntParam(Bundle bundle, HashMap<String, String> params, String key) {
        String value = params.get(key);
        if (!TextUtils.isEmpty(value)) {
            try { bundle.putInt(key, Integer.parseInt(value)); } catch (NumberFormatException e) {}
        }
    }
    private static void copyFloatParam(Bundle bundle, HashMap<String, String> params, String key) {
        String value = params.get(key);
        if (!TextUtils.isEmpty(value)) {
            try { bundle.putFloat(key, Float.parseFloat(value)); } catch (NumberFormatException e) {}
        }
    }

    @Deprecated public int setOnUtteranceCompletedListener(OnUtteranceCompletedListener listener) {
        mUtteranceProgressListener = UtteranceProgressListener.from(listener);
        return SUCCESS;
    }

    public int setOnUtteranceProgressListener(UtteranceProgressListener listener) {
        mUtteranceProgressListener = listener;
        return SUCCESS;
    }

    @Deprecated public int setEngineByPackageName(String enginePackageName) {
        mRequestedEngine = enginePackageName;
        return initTts();
    }

    public String getDefaultEngine() { return mEnginesHelper.getDefaultEngine(); }

    @Deprecated public boolean areDefaultsEnforced() { return false; }

    public List<EngineInfo> getEngines() { return mEnginesHelper.getEngines(); }

    public static int getMaxSpeechInputLength() { return 4000; }

    /* The binding of an engine: its interface, and the callback it tells this TextToSpeech's utterances by. */
    private class Connection implements ServiceConnection {
        private ITextToSpeechService mService;
        private SetupConnectionAsyncTask mOnSetupConnectionAsyncTask;
        private boolean mEstablished;

        private final ITextToSpeechCallback.Stub mCallback = new ITextToSpeechCallback.Stub() {
            @Override public void onStop(String utteranceId, boolean isStarted) {
                UtteranceProgressListener l = mUtteranceProgressListener;
                if (l != null) l.onStop(utteranceId, isStarted);
            }
            @Override public void onSuccess(String utteranceId) {
                UtteranceProgressListener l = mUtteranceProgressListener;
                if (l != null) l.onDone(utteranceId);
            }
            @Override public void onError(String utteranceId, int errorCode) {
                UtteranceProgressListener l = mUtteranceProgressListener;
                if (l != null) l.onError(utteranceId, errorCode);
            }
            @Override public void onStart(String utteranceId) {
                UtteranceProgressListener l = mUtteranceProgressListener;
                if (l != null) l.onStart(utteranceId);
            }
            @Override public void onBeginSynthesis(String utteranceId, int sampleRateInHz, int audioFormat, int channelCount) {
                UtteranceProgressListener l = mUtteranceProgressListener;
                if (l != null) l.onBeginSynthesis(utteranceId, sampleRateInHz, audioFormat, channelCount);
            }
            @Override public void onAudioAvailable(String utteranceId, byte[] audio) {
                UtteranceProgressListener l = mUtteranceProgressListener;
                if (l != null) l.onAudioAvailable(utteranceId, audio);
            }
            @Override public void onRangeStart(String utteranceId, int start, int end, int frame) {
                UtteranceProgressListener l = mUtteranceProgressListener;
                if (l != null) l.onRangeStart(utteranceId, start, end, frame);
            }
        };

        /* The callback given to the engine and the default language and voice set up, off the main thread; then onInit on it. */
        private class SetupConnectionAsyncTask extends AsyncTask<Void, Void, Integer> {
            private final ComponentName mName;
            SetupConnectionAsyncTask(ComponentName name) { mName = name; }

            @Override
            protected Integer doInBackground(Void... params) {
                synchronized (mStartLock) {
                    if (isCancelled()) return null;
                    try {
                        mService.setCallback(getCallerIdentity(), mCallback);
                        if (mParams.getString(Engine.KEY_PARAM_LANGUAGE) == null) {
                            String[] l = mService.getClientDefaultLanguage();
                            mParams.putString(Engine.KEY_PARAM_LANGUAGE, l[0]);
                            mParams.putString(Engine.KEY_PARAM_COUNTRY, l[1]);
                            mParams.putString(Engine.KEY_PARAM_VARIANT, l[2]);
                            // (the default voice of the default language, which may be none: the engine has no voice of it)
                            mParams.putString(Engine.KEY_PARAM_VOICE_NAME, mService.getDefaultVoiceNameFor(l[0], l[1], l[2]));
                        }
                        Log.i(TAG, "Set up connection to " + mName);
                        return SUCCESS;
                    } catch (RemoteException e) {
                        Log.e(TAG, "Error connecting to service, setCallback() failed");
                        return ERROR;
                    }
                }
            }

            @Override
            protected void onPostExecute(Integer result) {
                synchronized (mStartLock) {
                    if (mOnSetupConnectionAsyncTask == this) mOnSetupConnectionAsyncTask = null;
                    mEstablished = true;
                    dispatchOnInit(result);
                }
            }
        }

        @Override
        public void onServiceConnected(ComponentName name, IBinder service) {
            synchronized (mStartLock) {
                mConnectingServiceConnection = null;
                Log.i(TAG, "Connected to " + name);
                if (mOnSetupConnectionAsyncTask != null) mOnSetupConnectionAsyncTask.cancel(false);
                mService = ITextToSpeechService.Stub.asInterface(service);
                mServiceConnection = Connection.this;
                mEstablished = false;
                mOnSetupConnectionAsyncTask = new SetupConnectionAsyncTask(name);
                mOnSetupConnectionAsyncTask.execute();
            }
        }

        public IBinder getCallerIdentity() { return mCallback; }

        /* Clears the connection; true when the setup that ran was cancelled, whose onInit then never came. */
        private boolean clearServiceConnection() {
            synchronized (mStartLock) {
                boolean result = false;
                if (mOnSetupConnectionAsyncTask != null) {
                    result = mOnSetupConnectionAsyncTask.cancel(false);
                    mOnSetupConnectionAsyncTask = null;
                }
                mService = null;
                if (mServiceConnection == this) mServiceConnection = null;
                return result;
            }
        }

        @Override
        public void onServiceDisconnected(ComponentName name) {
            Log.i(TAG, "Asked to disconnect from " + name);
            if (clearServiceConnection()) dispatchOnInit(ERROR);
        }

        public void disconnect() {
            mContext.unbindService(this);
            clearServiceConnection();
        }

        public boolean isEstablished() { return mService != null && mEstablished; }

        public <R> R runAction(Action<R> action, R errorResult, String method, boolean reconnect, boolean onlyEstablishedConnection) {
            synchronized (mStartLock) {
                try {
                    if (mService == null) {
                        Log.w(TAG, method + " failed: not connected to TTS engine");
                        return errorResult;
                    }
                    if (onlyEstablishedConnection && !isEstablished()) {
                        Log.w(TAG, method + " failed: TTS engine connection not fully set up");
                        return errorResult;
                    }
                    return action.run(mService);
                } catch (RemoteException e) {
                    Log.e(TAG, method + " failed", e);
                    if (reconnect) {
                        disconnect();
                        initTts();
                    }
                    return errorResult;
                }
            }
        }
    }
}
