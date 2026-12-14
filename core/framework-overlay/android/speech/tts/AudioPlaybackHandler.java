// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's: the
// thread of a TextToSpeechService that plays what its synthesis thread queues, one item at a time, so that synthesis runs
// ahead of what is heard; a caller's items are taken away and stopped as it stops.
package android.speech.tts;

import java.util.Iterator;
import java.util.concurrent.LinkedBlockingQueue;

class AudioPlaybackHandler {
    private final LinkedBlockingQueue<PlaybackQueueItem> mQueue = new LinkedBlockingQueue<>();
    private final Thread mHandlerThread = new Thread(this::loop, "TTS.AudioPlaybackThread");
    private volatile PlaybackQueueItem mCurrentWorkItem;

    void start() { mHandlerThread.start(); }

    private static void stop(PlaybackQueueItem item) {
        if (item != null) item.stop(TextToSpeech.STOPPED);
    }

    void enqueue(PlaybackQueueItem item) {
        try {
            mQueue.put(item);
        } catch (InterruptedException e) {
            // (never: the queue has no bound)
        }
    }

    void stopForApp(Object callerIdentity) {
        for (Iterator<PlaybackQueueItem> it = mQueue.iterator(); it.hasNext();) {
            PlaybackQueueItem item = it.next();
            if (item.getCallerIdentity() == callerIdentity) {
                it.remove();
                stop(item);
            }
        }
        PlaybackQueueItem current = mCurrentWorkItem;
        if (current != null && current.getCallerIdentity() == callerIdentity) stop(current);
    }

    void stop() {
        mQueue.clear();
        stop(mCurrentWorkItem);
    }

    boolean isSpeaking() { return mQueue.peek() != null || mCurrentWorkItem != null; }

    void quit() {
        mQueue.clear();
        stop(mCurrentWorkItem);
        mHandlerThread.interrupt();
    }

    private void loop() {
        for (;;) {
            PlaybackQueueItem item;
            try {
                item = mQueue.take();
            } catch (InterruptedException e) {
                return;
            }
            mCurrentWorkItem = item;
            try {
                item.run();
            } catch (RuntimeException e) {
                android.util.Log.e("TTS.AudioPlaybackHandler", "playing an item failed", e);
            }
            mCurrentWorkItem = null;
        }
    }
}
