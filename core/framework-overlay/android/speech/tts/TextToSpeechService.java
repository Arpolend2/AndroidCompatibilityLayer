// Overlay of core/framework/gen-src/android/speech/tts/TextToSpeechService.java (tools/build-framework.sh). It differs in
// being Android's (9's): the generated stub bound nothing (onBind null) and an engine written on it never heard a request.
// Now an engine -- Megler's own, megler.Speech, or one of an engine app's hosted here (megler.HostedApps) -- answers
// TextToSpeech through ITextToSpeechService as on Android: its requests queued on its synthesis thread ("SynthThread"), each
// caller's flushed by QUEUE_FLUSH and stop, the engine's sound played on its playback thread (AudioPlaybackHandler) through
// an AudioTrack of the app's own, which is what a phone's engine plays through too; or written to a file
// (synthesizeToFile, a WAV). The rate, the pitch and the language a request has are the app's, else the user's defaults
// (Settings.Secure.TTS_DEFAULT_RATE, TTS_DEFAULT_PITCH, TTS_DEFAULT_LOCALE: Android's Settings sets them, for every app).
//
// The engine and its clients are in one process here, so a request comes on the client's own thread and its callbacks go
// to it directly (ITextToSpeechCallback is its TextToSpeech's own Binder); the queue's threads are the same as Android's.
package android.speech.tts;

import android.app.Service;
import android.content.Intent;
import android.media.AudioAttributes;
import android.net.Uri;
import android.os.Binder;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.os.Looper;
import android.os.Message;
import android.os.MessageQueue;
import android.os.ParcelFileDescriptor;
import android.os.RemoteException;
import android.provider.Settings;
import android.text.TextUtils;
import android.util.Log;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.MissingResourceException;
import java.util.Set;

public abstract class TextToSpeechService extends Service {
    private static final String TAG = "TextToSpeechService";
    private static final String SYNTH_THREAD_NAME = "SynthThread";

    private SynthHandler mSynthHandler;
    private AudioPlaybackHandler mAudioPlaybackHandler;
    private TtsEngines mEngineHelper;
    private CallbackMap mCallbacks;
    private String mPackageName;

    protected abstract int onIsLanguageAvailable(String lang, String country, String variant);
    protected abstract String[] onGetLanguage();
    protected abstract int onLoadLanguage(String lang, String country, String variant);
    protected abstract void onStop();
    protected abstract void onSynthesizeText(SynthesisRequest request, SynthesisCallback callback);

    @Override
    public void onCreate() {
        super.onCreate();
        SynthThread synthThread = new SynthThread();
        synthThread.start();
        mSynthHandler = new SynthHandler(synthThread.getLooper());
        mAudioPlaybackHandler = new AudioPlaybackHandler();
        mAudioPlaybackHandler.start();
        mEngineHelper = new TtsEngines(this);
        mCallbacks = new CallbackMap();
        mPackageName = getApplicationInfo().packageName;
        String[] defaultLocale = getSettingsLocale();
        onLoadLanguage(defaultLocale[0], defaultLocale[1], defaultLocale[2]);
    }

    @Override
    public void onDestroy() {
        mSynthHandler.quit();
        mAudioPlaybackHandler.quit();
        mCallbacks.kill();
        super.onDestroy();
    }

    protected Set<String> onGetFeaturesForLanguage(String lang, String country, String variant) { return new HashSet<>(); }

    private int getExpectedLanguageAvailableStatus(Locale locale) {
        if (!locale.getVariant().isEmpty()) return TextToSpeech.LANG_COUNTRY_VAR_AVAILABLE;
        if (!locale.getCountry().isEmpty()) return TextToSpeech.LANG_COUNTRY_AVAILABLE;
        return TextToSpeech.LANG_AVAILABLE;
    }

    /** An engine of the old API's voices: a voice of each locale it has, named by its language tag. */
    public List<Voice> onGetVoices() {
        ArrayList<Voice> voices = new ArrayList<>();
        for (Locale locale : Locale.getAvailableLocales()) {
            int expectedStatus = getExpectedLanguageAvailableStatus(locale);
            try {
                if (onIsLanguageAvailable(locale.getISO3Language(), locale.getISO3Country(), locale.getVariant()) != expectedStatus) continue;
                Set<String> features = onGetFeaturesForLanguage(locale.getISO3Language(), locale.getISO3Country(), locale.getVariant());
                String voiceName = onGetDefaultVoiceNameFor(locale.getISO3Language(), locale.getISO3Country(), locale.getVariant());
                voices.add(new Voice(voiceName, locale, Voice.QUALITY_NORMAL, Voice.LATENCY_NORMAL, false, features));
            } catch (MissingResourceException e) {
                // (a locale with no ISO 639-2 or 3166 code: not one of an engine's)
            }
        }
        return voices;
    }

    public String onGetDefaultVoiceNameFor(String lang, String country, String variant) {
        Locale iso3Locale;
        switch (onIsLanguageAvailable(lang, country, variant)) {
            case TextToSpeech.LANG_AVAILABLE: iso3Locale = new Locale(lang); break;
            case TextToSpeech.LANG_COUNTRY_AVAILABLE: iso3Locale = new Locale(lang, country); break;
            case TextToSpeech.LANG_COUNTRY_VAR_AVAILABLE: iso3Locale = new Locale(lang, country, variant); break;
            default: return null;
        }
        String voiceName = TtsEngines.normalizeTTSLocale(iso3Locale).toLanguageTag();
        return onIsValidVoiceName(voiceName) == TextToSpeech.SUCCESS ? voiceName : null;
    }

    public int onLoadVoice(String voiceName) {
        Locale locale = Locale.forLanguageTag(voiceName);
        if (locale == null) return TextToSpeech.ERROR;
        try {
            if (onIsLanguageAvailable(locale.getISO3Language(), locale.getISO3Country(), locale.getVariant()) != getExpectedLanguageAvailableStatus(locale))
                return TextToSpeech.ERROR;
            onLoadLanguage(locale.getISO3Language(), locale.getISO3Country(), locale.getVariant());
            return TextToSpeech.SUCCESS;
        } catch (MissingResourceException e) {
            return TextToSpeech.ERROR;
        }
    }

    public int onIsValidVoiceName(String voiceName) {
        Locale locale = Locale.forLanguageTag(voiceName);
        if (locale == null) return TextToSpeech.ERROR;
        try {
            return onIsLanguageAvailable(locale.getISO3Language(), locale.getISO3Country(), locale.getVariant()) == getExpectedLanguageAvailableStatus(locale)
                ? TextToSpeech.SUCCESS : TextToSpeech.ERROR;
        } catch (MissingResourceException e) {
            return TextToSpeech.ERROR;
        }
    }

    private int getDefaultSpeechRate() { return getSecureSettingInt(Settings.Secure.TTS_DEFAULT_RATE, TextToSpeech.Engine.DEFAULT_RATE); }
    private int getDefaultPitch() { return getSecureSettingInt(Settings.Secure.TTS_DEFAULT_PITCH, TextToSpeech.Engine.DEFAULT_PITCH); }

    /* The user's language for this engine, as { ISO 639-2, ISO 3166 alpha-3, variant }: the phone's where none was chosen. */
    private String[] getSettingsLocale() { return TtsEngines.toOldLocaleStringFormat(mEngineHelper.getLocalePrefForEngine(mPackageName)); }

    private int getSecureSettingInt(String name, int defaultValue) { return Settings.Secure.getInt(getContentResolver(), name, defaultValue); }

    /* The synthesis thread, which says the queue has been worked through (ACTION_TTS_QUEUE_PROCESSING_COMPLETED) each time it is idle. */
    private class SynthThread extends HandlerThread implements MessageQueue.IdleHandler {
        private boolean mFirstIdle = true;
        SynthThread() { super(SYNTH_THREAD_NAME, android.os.Process.THREAD_PRIORITY_DEFAULT); }
        @Override protected void onLooperPrepared() { getLooper().getQueue().addIdleHandler(this); }
        @Override
        public boolean queueIdle() {
            if (mFirstIdle) mFirstIdle = false;
            else sendBroadcast(new Intent(TextToSpeech.ACTION_TTS_QUEUE_PROCESSING_COMPLETED));
            return true;
        }
    }

    private class SynthHandler extends Handler {
        private SpeechItem mCurrentSpeechItem;
        /* The callers whose items are being flushed, and how many flushes of all are under way. */
        private final List<Object> mFlushedObjects = new ArrayList<>();
        private int mFlushAll;

        SynthHandler(Looper looper) { super(looper); }

        private void startFlushingSpeechItems(Object callerIdentity) {
            synchronized (mFlushedObjects) {
                if (callerIdentity == null) mFlushAll++;
                else mFlushedObjects.add(callerIdentity);
            }
        }
        private void endFlushingSpeechItems(Object callerIdentity) {
            synchronized (mFlushedObjects) {
                if (callerIdentity == null) mFlushAll--;
                else mFlushedObjects.remove(callerIdentity);
            }
        }
        private boolean isFlushed(SpeechItem speechItem) {
            synchronized (mFlushedObjects) { return mFlushAll > 0 || mFlushedObjects.contains(speechItem.getCallerIdentity()); }
        }

        private synchronized SpeechItem getCurrentSpeechItem() { return mCurrentSpeechItem; }
        private synchronized boolean setCurrentSpeechItem(SpeechItem speechItem) {
            if (speechItem != null && isFlushed(speechItem)) return false;
            mCurrentSpeechItem = speechItem;
            return true;
        }
        private synchronized SpeechItem removeCurrentSpeechItem() {
            SpeechItem current = mCurrentSpeechItem;
            mCurrentSpeechItem = null;
            return current;
        }
        private synchronized SpeechItem maybeRemoveCurrentSpeechItem(Object callerIdentity) {
            if (mCurrentSpeechItem != null && mCurrentSpeechItem.getCallerIdentity() == callerIdentity) {
                SpeechItem current = mCurrentSpeechItem;
                mCurrentSpeechItem = null;
                return current;
            }
            return null;
        }

        boolean isSpeaking() { return getCurrentSpeechItem() != null; }

        void quit() {
            getLooper().quit();
            SpeechItem current = removeCurrentSpeechItem();
            if (current != null) current.stop();
        }

        int enqueueSpeechItem(int queueMode, final SpeechItem speechItem) {
            UtteranceProgressDispatcher utterenceProgress = speechItem instanceof UtteranceProgressDispatcher ? (UtteranceProgressDispatcher) speechItem : null;
            if (!speechItem.isValid()) {
                if (utterenceProgress != null) utterenceProgress.dispatchOnError(TextToSpeech.ERROR_INVALID_REQUEST);
                return TextToSpeech.ERROR;
            }
            if (queueMode == TextToSpeech.QUEUE_FLUSH) stopForApp(speechItem.getCallerIdentity());
            else if (queueMode == TextToSpeech.QUEUE_DESTROY) stopAll();
            Runnable runnable = () -> {
                if (setCurrentSpeechItem(speechItem)) {
                    speechItem.play();
                    removeCurrentSpeechItem();
                } else {
                    // (flushed while it waited)
                    speechItem.stop();
                }
            };
            Message msg = Message.obtain(this, runnable);
            // (the caller, by which removeCallbacksAndMessages would find its messages)
            msg.obj = speechItem.getCallerIdentity();
            if (sendMessage(msg)) return TextToSpeech.SUCCESS;
            Log.w(TAG, "SynthThread has quit");
            if (utterenceProgress != null) utterenceProgress.dispatchOnError(TextToSpeech.ERROR_SERVICE);
            return TextToSpeech.ERROR;
        }

        /* Stops what the caller has being spoken and played; what it has queued is flushed as the thread reaches it. */
        int stopForApp(final Object callerIdentity) {
            if (callerIdentity == null) return TextToSpeech.ERROR;
            startFlushingSpeechItems(callerIdentity);
            SpeechItem current = maybeRemoveCurrentSpeechItem(callerIdentity);
            if (current != null) current.stop();
            mAudioPlaybackHandler.stopForApp(callerIdentity);
            sendMessage(Message.obtain(this, () -> endFlushingSpeechItems(callerIdentity)));
            return TextToSpeech.SUCCESS;
        }

        int stopAll() {
            startFlushingSpeechItems(null);
            SpeechItem current = removeCurrentSpeechItem();
            if (current != null) current.stop();
            mAudioPlaybackHandler.stop();
            sendMessage(Message.obtain(this, () -> endFlushingSpeechItems(null)));
            return TextToSpeech.SUCCESS;
        }
    }

    interface UtteranceProgressDispatcher {
        void dispatchOnStop();
        void dispatchOnSuccess();
        void dispatchOnStart();
        void dispatchOnError(int errorCode);
        void dispatchOnBeginSynthesis(int sampleRateInHz, int audioFormat, int channelCount);
        void dispatchOnAudioAvailable(byte[] audio);
        void dispatchOnRangeStart(int start, int end, int frame);
    }

    /* Where a request's sound goes: its session, volume, pan and attributes (the stream it asks for, as speech). */
    static class AudioOutputParams {
        public final int mSessionId;
        public final float mVolume, mPan;
        public final AudioAttributes mAudioAttributes;

        AudioOutputParams() { this(0, TextToSpeech.Engine.DEFAULT_VOLUME, TextToSpeech.Engine.DEFAULT_PAN, null); }
        AudioOutputParams(int sessionId, float volume, float pan, AudioAttributes audioAttributes) {
            mSessionId = sessionId;
            mVolume = volume;
            mPan = pan;
            mAudioAttributes = audioAttributes;
        }

        static AudioOutputParams createFromParamsBundle(Bundle paramsBundle, boolean isSpeech) {
            if (paramsBundle == null) return new AudioOutputParams();
            AudioAttributes audioAttributes = paramsBundle.getParcelable(TextToSpeech.Engine.KEY_PARAM_AUDIO_ATTRIBUTES);
            if (audioAttributes == null) {
                int streamType = paramsBundle.getInt(TextToSpeech.Engine.KEY_PARAM_STREAM, TextToSpeech.Engine.DEFAULT_STREAM);
                audioAttributes = new AudioAttributes.Builder().setLegacyStreamType(streamType)
                    .setContentType(isSpeech ? AudioAttributes.CONTENT_TYPE_SPEECH : AudioAttributes.CONTENT_TYPE_SONIFICATION).build();
            }
            return new AudioOutputParams(paramsBundle.getInt(TextToSpeech.Engine.KEY_PARAM_SESSION_ID, 0),
                paramsBundle.getFloat(TextToSpeech.Engine.KEY_PARAM_VOLUME, TextToSpeech.Engine.DEFAULT_VOLUME),
                paramsBundle.getFloat(TextToSpeech.Engine.KEY_PARAM_PAN, TextToSpeech.Engine.DEFAULT_PAN), audioAttributes);
        }
    }

    /* A request of a caller's in the queue: played once, stopped once. */
    private abstract class SpeechItem {
        private final Object mCallerIdentity;
        private final int mCallerUid, mCallerPid;
        private boolean mStarted, mStopped;

        SpeechItem(Object caller, int callerUid, int callerPid) {
            mCallerIdentity = caller;
            mCallerUid = callerUid;
            mCallerPid = callerPid;
        }

        Object getCallerIdentity() { return mCallerIdentity; }
        int getCallerUid() { return mCallerUid; }
        int getCallerPid() { return mCallerPid; }

        abstract boolean isValid();

        void play() {
            synchronized (this) {
                if (mStarted) throw new IllegalStateException("play() called twice");
                mStarted = true;
            }
            playImpl();
        }
        protected abstract void playImpl();

        void stop() {
            synchronized (this) {
                if (mStopped) throw new IllegalStateException("stop() called twice");
                mStopped = true;
            }
            stopImpl();
        }
        protected abstract void stopImpl();

        protected synchronized boolean isStopped() { return mStopped; }
        protected synchronized boolean isStarted() { return mStarted; }
    }

    /* A request that tells its caller how it goes, by its utterance id. */
    private abstract class UtteranceSpeechItem extends SpeechItem implements UtteranceProgressDispatcher {
        UtteranceSpeechItem(Object caller, int callerUid, int callerPid) { super(caller, callerUid, callerPid); }

        abstract String getUtteranceId();

        @Override public void dispatchOnSuccess() {
            String id = getUtteranceId();
            if (id != null) mCallbacks.dispatchOnSuccess(getCallerIdentity(), id);
        }
        @Override public void dispatchOnStop() {
            String id = getUtteranceId();
            if (id != null) mCallbacks.dispatchOnStop(getCallerIdentity(), id, isStarted());
        }
        @Override public void dispatchOnStart() {
            String id = getUtteranceId();
            if (id != null) mCallbacks.dispatchOnStart(getCallerIdentity(), id);
        }
        @Override public void dispatchOnError(int errorCode) {
            String id = getUtteranceId();
            if (id != null) mCallbacks.dispatchOnError(getCallerIdentity(), id, errorCode);
        }
        @Override public void dispatchOnBeginSynthesis(int sampleRateInHz, int audioFormat, int channelCount) {
            String id = getUtteranceId();
            if (id != null) mCallbacks.dispatchOnBeginSynthesis(getCallerIdentity(), id, sampleRateInHz, audioFormat, channelCount);
        }
        @Override public void dispatchOnAudioAvailable(byte[] audio) {
            String id = getUtteranceId();
            if (id != null) mCallbacks.dispatchOnAudioAvailable(getCallerIdentity(), id, audio);
        }
        @Override public void dispatchOnRangeStart(int start, int end, int frame) {
            String id = getUtteranceId();
            if (id != null) mCallbacks.dispatchOnRangeStart(getCallerIdentity(), id, start, end, frame);
        }

        String getStringParam(Bundle params, String key, String defaultValue) { return params == null ? defaultValue : params.getString(key, defaultValue); }
        int getIntParam(Bundle params, String key, int defaultValue) { return params == null ? defaultValue : params.getInt(key, defaultValue); }
        float getFloatParam(Bundle params, String key, float defaultValue) { return params == null ? defaultValue : params.getFloat(key, defaultValue); }
    }

    private abstract class UtteranceSpeechItemWithParams extends UtteranceSpeechItem {
        protected final Bundle mParams;
        protected final String mUtteranceId;

        UtteranceSpeechItemWithParams(Object callerIdentity, int callerUid, int callerPid, Bundle params, String utteranceId) {
            super(callerIdentity, callerUid, callerPid);
            mParams = params;
            mUtteranceId = utteranceId;
        }

        boolean hasLanguage() { return !TextUtils.isEmpty(getStringParam(mParams, TextToSpeech.Engine.KEY_PARAM_LANGUAGE, null)); }
        int getSpeechRate() { return getIntParam(mParams, TextToSpeech.Engine.KEY_PARAM_RATE, getDefaultSpeechRate()); }
        int getPitch() { return getIntParam(mParams, TextToSpeech.Engine.KEY_PARAM_PITCH, getDefaultPitch()); }
        @Override String getUtteranceId() { return mUtteranceId; }
        AudioOutputParams getAudioParams() { return AudioOutputParams.createFromParamsBundle(mParams, true); }
    }

    class SynthesisSpeechItem extends UtteranceSpeechItemWithParams {
        private final CharSequence mText;
        private final SynthesisRequest mSynthesisRequest;
        private final String[] mDefaultLocale;
        private AbstractSynthesisCallback mSynthesisCallback;

        SynthesisSpeechItem(Object callerIdentity, int callerUid, int callerPid, Bundle params, String utteranceId, CharSequence text) {
            super(callerIdentity, callerUid, callerPid, params, utteranceId);
            mText = text;
            mSynthesisRequest = new SynthesisRequest(mText, mParams);
            mDefaultLocale = getSettingsLocale();
            setRequestParams(mSynthesisRequest);
        }

        CharSequence getText() { return mText; }

        @Override
        boolean isValid() {
            if (mText == null) {
                Log.e(TAG, "null synthesis text");
                return false;
            }
            if (mText.length() >= TextToSpeech.getMaxSpeechInputLength()) {
                Log.w(TAG, "Text too long: " + mText.length() + " chars");
                return false;
            }
            return true;
        }

        @Override
        protected void playImpl() {
            AbstractSynthesisCallback synthesisCallback;
            synchronized (this) {
                // (stop may have come before this)
                if (isStopped()) return;
                mSynthesisCallback = createSynthesisCallback();
                synthesisCallback = mSynthesisCallback;
            }
            onSynthesizeText(mSynthesisRequest, synthesisCallback);
            // (an engine that started and did not say done, or said error and not done)
            if (synthesisCallback.hasStarted() && !synthesisCallback.hasFinished()) synthesisCallback.done();
        }

        protected AbstractSynthesisCallback createSynthesisCallback() {
            return new PlaybackSynthesisCallback(getAudioParams(), mAudioPlaybackHandler, this, getCallerIdentity(), false);
        }

        private void setRequestParams(SynthesisRequest request) {
            String voiceName = getVoiceName();
            request.setLanguage(getLanguage(), getCountry(), getVariant());
            if (!TextUtils.isEmpty(voiceName)) request.setVoiceName(voiceName);
            request.setSpeechRate(getSpeechRate());
            request.setCallerUid(getCallerUid());
            request.setPitch(getPitch());
        }

        @Override
        protected void stopImpl() {
            AbstractSynthesisCallback synthesisCallback;
            synchronized (this) { synthesisCallback = mSynthesisCallback; }
            if (synthesisCallback != null) {
                // (the engine is told to stop; the callback tells the caller, once what plays has stopped)
                synthesisCallback.stop();
                TextToSpeechService.this.onStop();
            } else {
                dispatchOnStop();
            }
        }

        private String getCountry() { return !hasLanguage() ? mDefaultLocale[1] : getStringParam(mParams, TextToSpeech.Engine.KEY_PARAM_COUNTRY, ""); }
        private String getVariant() { return !hasLanguage() ? mDefaultLocale[2] : getStringParam(mParams, TextToSpeech.Engine.KEY_PARAM_VARIANT, ""); }
        String getLanguage() { return getStringParam(mParams, TextToSpeech.Engine.KEY_PARAM_LANGUAGE, mDefaultLocale[0]); }
        String getVoiceName() { return getStringParam(mParams, TextToSpeech.Engine.KEY_PARAM_VOICE_NAME, ""); }
    }

    private class SynthesisToFileOutputStreamSpeechItem extends SynthesisSpeechItem {
        private final FileOutputStream mFileOutputStream;

        SynthesisToFileOutputStreamSpeechItem(Object callerIdentity, int callerUid, int callerPid, Bundle params, String utteranceId, CharSequence text,
                FileOutputStream fileOutputStream) {
            super(callerIdentity, callerUid, callerPid, params, utteranceId, text);
            mFileOutputStream = fileOutputStream;
        }

        @Override
        protected AbstractSynthesisCallback createSynthesisCallback() { return new FileSynthesisCallback(mFileOutputStream.getChannel(), this, false); }

        @Override
        protected void playImpl() {
            // (onStart comes from the callback as the engine starts, as in later Androids: Android 9 said it here as well, twice)
            super.playImpl();
            try {
                mFileOutputStream.close();
            } catch (IOException e) {
                Log.w(TAG, "Failed to close output file", e);
            }
        }

        @Override
        protected void stopImpl() {
            super.stopImpl();
            // (a file never written to is not left open: playImpl closes it otherwise)
            if (!isStarted()) {
                try { mFileOutputStream.close(); } catch (IOException e) {}
            }
        }
    }

    private class AudioSpeechItem extends UtteranceSpeechItemWithParams {
        private final AudioPlaybackQueueItem mItem;

        AudioSpeechItem(Object callerIdentity, int callerUid, int callerPid, Bundle params, String utteranceId, Uri uri) {
            super(callerIdentity, callerUid, callerPid, params, utteranceId);
            mItem = new AudioPlaybackQueueItem(this, getCallerIdentity(), TextToSpeechService.this, uri, getAudioParams());
        }

        @Override boolean isValid() { return true; }
        @Override protected void playImpl() { mAudioPlaybackHandler.enqueue(mItem); }
        @Override protected void stopImpl() {}
        @Override String getUtteranceId() { return getStringParam(mParams, TextToSpeech.Engine.KEY_PARAM_UTTERANCE_ID, mUtteranceId); }
        @Override AudioOutputParams getAudioParams() { return AudioOutputParams.createFromParamsBundle(mParams, false); }
    }

    private class SilenceSpeechItem extends UtteranceSpeechItem {
        private final long mDuration;
        private final String mUtteranceId;

        SilenceSpeechItem(Object callerIdentity, int callerUid, int callerPid, String utteranceId, long duration) {
            super(callerIdentity, callerUid, callerPid);
            mUtteranceId = utteranceId;
            mDuration = duration;
        }

        @Override boolean isValid() { return true; }
        @Override protected void playImpl() { mAudioPlaybackHandler.enqueue(new SilencePlaybackQueueItem(this, getCallerIdentity(), mDuration)); }
        @Override protected void stopImpl() {}
        @Override String getUtteranceId() { return mUtteranceId; }
    }

    private class LoadLanguageItem extends SpeechItem {
        private final String mLanguage, mCountry, mVariant;

        LoadLanguageItem(Object callerIdentity, int callerUid, int callerPid, String language, String country, String variant) {
            super(callerIdentity, callerUid, callerPid);
            mLanguage = language;
            mCountry = country;
            mVariant = variant;
        }

        @Override boolean isValid() { return true; }
        @Override protected void playImpl() { onLoadLanguage(mLanguage, mCountry, mVariant); }
        @Override protected void stopImpl() {}
    }

    private class LoadVoiceItem extends SpeechItem {
        private final String mVoiceName;

        LoadVoiceItem(Object callerIdentity, int callerUid, int callerPid, String voiceName) {
            super(callerIdentity, callerUid, callerPid);
            mVoiceName = voiceName;
        }

        @Override boolean isValid() { return true; }
        @Override protected void playImpl() { onLoadVoice(mVoiceName); }
        @Override protected void stopImpl() {}
    }

    @Override
    public IBinder onBind(Intent intent) {
        return TextToSpeech.Engine.INTENT_ACTION_TTS_SERVICE.equals(intent.getAction()) ? mBinder : null;
    }

    private static boolean checkNonNull(Object... args) {
        for (Object o : args) if (o == null) return false;
        return true;
    }

    private final ITextToSpeechService.Stub mBinder = new ITextToSpeechService.Stub() {
        @Override
        public int speak(IBinder caller, CharSequence text, int queueMode, Bundle params, String utteranceId) {
            if (!checkNonNull(caller, text, params)) return TextToSpeech.ERROR;
            return mSynthHandler.enqueueSpeechItem(queueMode, new SynthesisSpeechItem(caller, Binder.getCallingUid(), Binder.getCallingPid(), params, utteranceId, text));
        }

        @Override
        public int synthesizeToFileDescriptor(IBinder caller, CharSequence text, ParcelFileDescriptor fileDescriptor, Bundle params, String utteranceId) {
            if (!checkNonNull(caller, text, fileDescriptor, params)) return TextToSpeech.ERROR;
            // A descriptor of the service's own, as a binder would hand it over: the caller closes its own when this returns.
            ParcelFileDescriptor sameFileDescriptor;
            try {
                sameFileDescriptor = fileDescriptor.dup();
            } catch (IOException e) {
                Log.e(TAG, "The file's descriptor cannot be had", e);
                return TextToSpeech.ERROR;
            }
            return mSynthHandler.enqueueSpeechItem(TextToSpeech.QUEUE_ADD, new SynthesisToFileOutputStreamSpeechItem(caller, Binder.getCallingUid(),
                Binder.getCallingPid(), params, utteranceId, text, new ParcelFileDescriptor.AutoCloseOutputStream(sameFileDescriptor)));
        }

        @Override
        public int playAudio(IBinder caller, Uri audioUri, int queueMode, Bundle params, String utteranceId) {
            if (!checkNonNull(caller, audioUri, params)) return TextToSpeech.ERROR;
            return mSynthHandler.enqueueSpeechItem(queueMode, new AudioSpeechItem(caller, Binder.getCallingUid(), Binder.getCallingPid(), params, utteranceId, audioUri));
        }

        @Override
        public int playSilence(IBinder caller, long duration, int queueMode, String utteranceId) {
            if (!checkNonNull(caller)) return TextToSpeech.ERROR;
            return mSynthHandler.enqueueSpeechItem(queueMode, new SilenceSpeechItem(caller, Binder.getCallingUid(), Binder.getCallingPid(), utteranceId, duration));
        }

        @Override public boolean isSpeaking() { return mSynthHandler.isSpeaking() || mAudioPlaybackHandler.isSpeaking(); }

        @Override public int stop(IBinder caller) { return checkNonNull(caller) ? mSynthHandler.stopForApp(caller) : TextToSpeech.ERROR; }

        @Override public String[] getLanguage() { return onGetLanguage(); }

        @Override public String[] getClientDefaultLanguage() { return getSettingsLocale(); }

        @Override
        public int isLanguageAvailable(String lang, String country, String variant) {
            return checkNonNull(lang) ? onIsLanguageAvailable(lang, country, variant) : TextToSpeech.ERROR;
        }

        @Override
        public String[] getFeaturesForLanguage(String lang, String country, String variant) {
            Set<String> features = onGetFeaturesForLanguage(lang, country, variant);
            return features != null ? features.toArray(new String[0]) : new String[0];
        }

        @Override
        public int loadLanguage(IBinder caller, String lang, String country, String variant) {
            if (!checkNonNull(lang)) return TextToSpeech.ERROR;
            int retVal = onIsLanguageAvailable(lang, country, variant);
            if (retVal >= TextToSpeech.LANG_AVAILABLE) {
                if (mSynthHandler.enqueueSpeechItem(TextToSpeech.QUEUE_ADD, new LoadLanguageItem(caller, Binder.getCallingUid(), Binder.getCallingPid(), lang, country, variant))
                        != TextToSpeech.SUCCESS)
                    return TextToSpeech.ERROR;
            }
            return retVal;
        }

        @Override public List<Voice> getVoices() { return onGetVoices(); }

        @Override
        public int loadVoice(IBinder caller, String voiceName) {
            if (!checkNonNull(voiceName)) return TextToSpeech.ERROR;
            int retVal = onIsValidVoiceName(voiceName);
            if (retVal == TextToSpeech.SUCCESS) {
                if (mSynthHandler.enqueueSpeechItem(TextToSpeech.QUEUE_ADD, new LoadVoiceItem(caller, Binder.getCallingUid(), Binder.getCallingPid(), voiceName))
                        != TextToSpeech.SUCCESS)
                    return TextToSpeech.ERROR;
            }
            return retVal;
        }

        @Override
        public String getDefaultVoiceNameFor(String lang, String country, String variant) {
            if (!checkNonNull(lang)) return null;
            return onIsLanguageAvailable(lang, country, variant) >= TextToSpeech.LANG_AVAILABLE ? onGetDefaultVoiceNameFor(lang, country, variant) : null;
        }

        @Override public void setCallback(IBinder caller, ITextToSpeechCallback cb) { if (checkNonNull(caller)) mCallbacks.setCallback(caller, cb); }
    };

    /* Each caller's callback, by its identity (its TextToSpeech's ITextToSpeechCallback). */
    private static final class CallbackMap {
        private final HashMap<IBinder, ITextToSpeechCallback> mCallerToCallback = new HashMap<>();

        void setCallback(IBinder caller, ITextToSpeechCallback cb) {
            synchronized (mCallerToCallback) {
                if (cb != null) mCallerToCallback.put(caller, cb);
                else mCallerToCallback.remove(caller);
            }
        }

        void kill() { synchronized (mCallerToCallback) { mCallerToCallback.clear(); } }

        private ITextToSpeechCallback getCallbackFor(Object caller) {
            synchronized (mCallerToCallback) { return mCallerToCallback.get((IBinder) caller); }
        }

        /*
         * Each callback is the app's code: what it throws is said and goes no further than here, as across a binder. And each
         * is called in turn on one thread of its own, the caller not waiting, as Android's oneway calls to one binder arrive:
         * called where they were made, the audio thread's onStop of the utterance it played and the synthesis thread's of the
         * one queued behind it ran at once, and an app's listener, written for one call at a time, was called from two threads
         * together (the data app's step text-to-speech saw its events interleaved).
         */
        private interface Call { void on(ITextToSpeechCallback cb) throws RemoteException; }
        private final java.util.concurrent.ExecutorService mCalls = java.util.concurrent.Executors.newSingleThreadExecutor(r -> {
            Thread t = new Thread(r, "TTS callbacks");
            t.setDaemon(true);
            return t;
        });
        private void tell(Object caller, String what, Call call) {
            ITextToSpeechCallback cb = getCallbackFor(caller);
            if (cb == null) return;
            mCalls.execute(() -> {
                try {
                    call.on(cb);
                } catch (RemoteException | RuntimeException e) {
                    Log.e(TAG, "Callback " + what + " failed: " + e, e);
                }
            });
        }

        void dispatchOnStop(Object caller, String utteranceId, boolean started) { tell(caller, "onStop", cb -> cb.onStop(utteranceId, started)); }
        void dispatchOnSuccess(Object caller, String utteranceId) { tell(caller, "onDone", cb -> cb.onSuccess(utteranceId)); }
        void dispatchOnStart(Object caller, String utteranceId) { tell(caller, "onStart", cb -> cb.onStart(utteranceId)); }
        void dispatchOnError(Object caller, String utteranceId, int errorCode) { tell(caller, "onError", cb -> cb.onError(utteranceId, errorCode)); }
        void dispatchOnBeginSynthesis(Object caller, String utteranceId, int sampleRateInHz, int audioFormat, int channelCount) {
            tell(caller, "onBeginSynthesis", cb -> cb.onBeginSynthesis(utteranceId, sampleRateInHz, audioFormat, channelCount));
        }
        void dispatchOnAudioAvailable(Object caller, String utteranceId, byte[] buffer) { tell(caller, "onAudioAvailable", cb -> cb.onAudioAvailable(utteranceId, buffer)); }
        void dispatchOnRangeStart(Object caller, String utteranceId, int start, int end, int frame) {
            tell(caller, "onRangeStart", cb -> cb.onRangeStart(utteranceId, start, end, frame));
        }
    }
}
