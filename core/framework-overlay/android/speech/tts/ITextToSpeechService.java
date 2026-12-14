// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's hidden
// interface between TextToSpeech and an engine's TextToSpeechService, with Android 9's methods. An engine and the app that
// binds it are in one process here (Megler's own, megler.Speech, or another app's hosted by megler.HostedApps), so the
// engine's binder is the interface itself (queryLocalInterface); there is no proxy.
package android.speech.tts;

import android.net.Uri;
import android.os.Bundle;
import android.os.IBinder;
import android.os.ParcelFileDescriptor;
import android.os.RemoteException;
import java.util.List;

public interface ITextToSpeechService extends android.os.IInterface {
    int speak(IBinder caller, CharSequence text, int queueMode, Bundle params, String utteranceId) throws RemoteException;
    int synthesizeToFileDescriptor(IBinder caller, CharSequence text, ParcelFileDescriptor fd, Bundle params, String utteranceId) throws RemoteException;
    int playAudio(IBinder caller, Uri audioUri, int queueMode, Bundle params, String utteranceId) throws RemoteException;
    int playSilence(IBinder caller, long duration, int queueMode, String utteranceId) throws RemoteException;
    boolean isSpeaking() throws RemoteException;
    int stop(IBinder caller) throws RemoteException;
    String[] getLanguage() throws RemoteException;
    String[] getClientDefaultLanguage() throws RemoteException;
    int isLanguageAvailable(String lang, String country, String variant) throws RemoteException;
    String[] getFeaturesForLanguage(String lang, String country, String variant) throws RemoteException;
    int loadLanguage(IBinder caller, String lang, String country, String variant) throws RemoteException;
    void setCallback(IBinder caller, ITextToSpeechCallback cb) throws RemoteException;
    List<Voice> getVoices() throws RemoteException;
    int loadVoice(IBinder caller, String voiceName) throws RemoteException;
    String getDefaultVoiceNameFor(String lang, String country, String variant) throws RemoteException;

    abstract class Stub extends android.os.Binder implements ITextToSpeechService {
        public static final String DESCRIPTOR = "android.speech.tts.ITextToSpeechService";
        public Stub() { attachInterface(this, DESCRIPTOR); }
        public static ITextToSpeechService asInterface(IBinder b) {
            if (b == null) return null;
            android.os.IInterface local = b.queryLocalInterface(DESCRIPTOR);
            return local instanceof ITextToSpeechService ? (ITextToSpeechService) local : null;
        }
        @Override public IBinder asBinder() { return this; }
    }
}
