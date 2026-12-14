// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's: what
// both of TextToSpeechService's callbacks are, the one that plays an utterance (PlaybackSynthesisCallback) and the one that
// writes it to a file (FileSynthesisCallback), with stop for the service.
package android.speech.tts;

abstract class AbstractSynthesisCallback implements SynthesisCallback {
    /* Whether the client asked by Android's second API, which hears STOPPED from a call after a stop. */
    protected final boolean mClientIsUsingV2;

    AbstractSynthesisCallback(boolean clientIsUsingV2) { mClientIsUsingV2 = clientIsUsingV2; }

    abstract void stop();

    int errorCodeOnStop() { return mClientIsUsingV2 ? TextToSpeech.STOPPED : TextToSpeech.ERROR; }

    /* Bytes a sample of the encoding takes (AudioFormat's ENCODING_PCM_8BIT 3, _16BIT 2, _FLOAT 4). */
    static int bytesPerSample(int encoding) {
        return encoding == android.media.AudioFormat.ENCODING_PCM_8BIT ? 1 : encoding == android.media.AudioFormat.ENCODING_PCM_FLOAT ? 4 : 2;
    }
}
