// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's: a
// silence of an app's (TextToSpeech.playSilentUtterance) in the queue of what is heard, with onStart and onDone of its own.
package android.speech.tts;

import android.os.ConditionVariable;

class SilencePlaybackQueueItem extends PlaybackQueueItem {
    private final ConditionVariable mCondVar = new ConditionVariable();
    private final long mSilenceDurationMs;

    SilencePlaybackQueueItem(TextToSpeechService.UtteranceProgressDispatcher dispatcher, Object callerIdentity, long silenceDurationMs) {
        super(dispatcher, callerIdentity);
        mSilenceDurationMs = silenceDurationMs;
    }

    @Override
    public void run() {
        getDispatcher().dispatchOnStart();
        boolean wasStopped = mSilenceDurationMs > 0 && mCondVar.block(mSilenceDurationMs);
        if (wasStopped) getDispatcher().dispatchOnStop();
        else getDispatcher().dispatchOnSuccess();
    }

    @Override
    void stop(int errorCode) { mCondVar.open(); }
}
