// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's: what
// TextToSpeechService's playback thread (AudioPlaybackHandler) plays in turn -- synthesized speech, a file, a silence -- and
// whose it is.
package android.speech.tts;

abstract class PlaybackQueueItem implements Runnable {
    private final TextToSpeechService.UtteranceProgressDispatcher mDispatcher;
    private final Object mCallerIdentity;

    PlaybackQueueItem(TextToSpeechService.UtteranceProgressDispatcher dispatcher, Object callerIdentity) {
        mDispatcher = dispatcher;
        mCallerIdentity = callerIdentity;
    }

    Object getCallerIdentity() { return mCallerIdentity; }

    protected TextToSpeechService.UtteranceProgressDispatcher getDispatcher() { return mDispatcher; }

    @Override public abstract void run();

    /* Stopped (or ended with an error): what it plays ends now, and the dispatcher is told so once. */
    abstract void stop(int errorCode);
}
