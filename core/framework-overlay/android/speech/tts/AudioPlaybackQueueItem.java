// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's: a sound
// file of an app's (an earcon, or a text it gave a recording for: TextToSpeech.addSpeech, addEarcon) in the queue of what is
// heard, played by a MediaPlayer, onDone once it has played to its end.
package android.speech.tts;

import android.content.Context;
import android.media.MediaPlayer;
import android.net.Uri;
import android.os.ConditionVariable;
import android.util.Log;

class AudioPlaybackQueueItem extends PlaybackQueueItem {
    private static final String TAG = "TTS.AudioQueueItem";
    private final Context mContext;
    private final Uri mUri;
    private final TextToSpeechService.AudioOutputParams mAudioParams;
    private final ConditionVariable mDone = new ConditionVariable();
    private volatile boolean mFinished;

    AudioPlaybackQueueItem(TextToSpeechService.UtteranceProgressDispatcher dispatcher, Object callerIdentity, Context context, Uri uri,
            TextToSpeechService.AudioOutputParams audioParams) {
        super(dispatcher, callerIdentity);
        mContext = context;
        mUri = uri;
        mAudioParams = audioParams;
    }

    @Override
    public void run() {
        final TextToSpeechService.UtteranceProgressDispatcher dispatcher = getDispatcher();
        dispatcher.dispatchOnStart();
        MediaPlayer player;
        try {
            player = new MediaPlayer();
            if (mAudioParams.mAudioAttributes != null) player.setAudioAttributes(mAudioParams.mAudioAttributes);
            player.setDataSource(mContext, mUri);
            player.prepare();
        } catch (Exception e) {
            Log.w(TAG, "MediaPlayer failed for " + mUri, e);
            dispatcher.dispatchOnError(TextToSpeech.ERROR_OUTPUT);
            return;
        }
        try {
            player.setOnErrorListener((mp, what, extra) -> {
                Log.w(TAG, "Audio playback error: " + what + ", " + extra);
                mDone.open();
                return true;
            });
            player.setOnCompletionListener(mp -> {
                mFinished = true;
                mDone.open();
            });
            float vol = Math.max(0.0f, Math.min(1.0f, mAudioParams.mVolume)), pan = Math.max(-1.0f, Math.min(1.0f, mAudioParams.mPan));
            player.setVolume(pan > 0.0f ? vol * (1.0f - pan) : vol, pan < 0.0f ? vol * (1.0f + pan) : vol);
            player.start();
            mDone.block();
        } catch (IllegalArgumentException e) {
            Log.w(TAG, "MediaPlayer failed", e);
            mDone.open();
        }
        try {
            player.stop();
        } catch (IllegalStateException e) {
            // (it ended on an error)
        }
        player.release();
        if (mFinished) dispatcher.dispatchOnSuccess();
        else dispatcher.dispatchOnStop();
    }

    @Override
    void stop(int errorCode) { mDone.open(); }
}
