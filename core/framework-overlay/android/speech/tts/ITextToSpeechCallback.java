// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's hidden
// interface by which an engine's TextToSpeechService tells a TextToSpeech how its utterances go, with Android 9's methods.
// In one process with the engine, as every engine is here, it is the TextToSpeech's own Binder (queryLocalInterface); there
// is no proxy.
package android.speech.tts;

import android.os.IBinder;
import android.os.RemoteException;

public interface ITextToSpeechCallback extends android.os.IInterface {
    void onStop(String utteranceId, boolean isStarted) throws RemoteException;
    void onSuccess(String utteranceId) throws RemoteException;
    void onStart(String utteranceId) throws RemoteException;
    void onError(String utteranceId, int errorCode) throws RemoteException;
    void onBeginSynthesis(String utteranceId, int sampleRateInHz, int audioFormat, int channelCount) throws RemoteException;
    void onAudioAvailable(String utteranceId, byte[] audio) throws RemoteException;
    void onRangeStart(String utteranceId, int start, int end, int frame) throws RemoteException;

    abstract class Stub extends android.os.Binder implements ITextToSpeechCallback {
        public static final String DESCRIPTOR = "android.speech.tts.ITextToSpeechCallback";
        public Stub() { attachInterface(this, DESCRIPTOR); }
        public static ITextToSpeechCallback asInterface(IBinder b) {
            if (b == null) return null;
            android.os.IInterface local = b.queryLocalInterface(DESCRIPTOR);
            return local instanceof ITextToSpeechCallback ? (ITextToSpeechCallback) local : null;
        }
        @Override public IBinder asBinder() { return this; }
    }
}
