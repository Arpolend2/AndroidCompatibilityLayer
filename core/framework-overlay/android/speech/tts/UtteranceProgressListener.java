// Overlay of core/framework/gen-src/android/speech/tts/UtteranceProgressListener.java (tools/build-framework.sh). It differs
// in being Android's: the generated stub's onError(id, code) and onRangeStart did nothing, where Android's pass on to the
// older onError(id) and onUtteranceRangeStart that apps written before them override; and the listener an
// OnUtteranceCompletedListener stands for (from), which TextToSpeech.setOnUtteranceCompletedListener sets.
package android.speech.tts;

public abstract class UtteranceProgressListener {
    public abstract void onStart(String utteranceId);
    public abstract void onDone(String utteranceId);
    @Deprecated public abstract void onError(String utteranceId);
    public void onError(String utteranceId, int errorCode) { onError(utteranceId); }
    public void onStop(String utteranceId, boolean interrupted) {}
    public void onBeginSynthesis(String utteranceId, int sampleRateInHz, int audioFormat, int channelCount) {}
    public void onAudioAvailable(String utteranceId, byte[] audio) {}
    public void onRangeStart(String utteranceId, int start, int end, int frame) { onUtteranceRangeStart(utteranceId, start, end); }
    @Deprecated public void onUtteranceRangeStart(String utteranceId, int start, int end) {}

    static UtteranceProgressListener from(final TextToSpeech.OnUtteranceCompletedListener listener) {
        return new UtteranceProgressListener() {
            @Override public synchronized void onDone(String utteranceId) { listener.onUtteranceCompleted(utteranceId); }
            @Override public void onError(String utteranceId) { listener.onUtteranceCompleted(utteranceId); }
            @Override public void onStart(String utteranceId) {}
            @Override public void onStop(String utteranceId, boolean interrupted) { listener.onUtteranceCompleted(utteranceId); }
        };
    }
}
