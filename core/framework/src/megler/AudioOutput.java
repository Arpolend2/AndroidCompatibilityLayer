package megler;

import android.content.Intent;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.os.Handler;
import android.os.Looper;
import java.util.ArrayList;

/**
 * Where the phone's sound goes, as Android's audio service tells an app: the output Windows plays to now (the shell says it
 * to the core, megler_set_audio_output; Native.audioOutput reads it), among the phone's own devices.
 *
 * AudioManager's getDevices lists the phone's earpiece, loudspeaker and microphone, and what is plugged in or connected:
 * wired headphones or a headset (and its microphone), Bluetooth, USB, HDMI. isWiredHeadsetOn and isBluetoothA2dpOn say it,
 * AudioTrack's routed device is it, and the sticky ACTION_HEADSET_PLUG says whether the jack has something in it. When it
 * changes (changed, from the Java driver on the main thread), the app is told as on Android, in Android's order: first
 * ACTION_AUDIO_BECOMING_NOISY when an output of the listener's own -- headphones, a headset, Bluetooth, USB, a line out,
 * HDMI -- goes, so that a music app pauses before the loudspeaker plays its sound to the room (Spotify does); then
 * ACTION_HEADSET_PLUG where the jack's state changed; then each AudioDeviceCallback, the devices removed and those added,
 * on its Handler's thread. Before, an app was told of a loudspeaker and an earpiece alone, whatever was plugged in, and
 * nothing when it changed: Spotify played on to the loudspeaker as headphones were pulled out, or (Windows.Media's player
 * being lost with the output, player/AudioHost.cpp) went silent.
 */
public final class AudioOutput {
    private AudioOutput() {}

    /** Each AudioDeviceCallback registered, {callback, Handler}. */
    private static final ArrayList<Object[]> sCallbacks = new ArrayList<>();

    /** Sound through it is the listener's own, which a room should not hear: it going makes the sound "noisy" (Android's AudioService, mBecomingNoisyIntentDevices). */
    private static boolean personal(int type) {
        return type == AudioDeviceInfo.TYPE_WIRED_HEADSET || type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES || type == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP
            || type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO || type == AudioDeviceInfo.TYPE_USB_HEADSET || type == AudioDeviceInfo.TYPE_USB_DEVICE
            || type == AudioDeviceInfo.TYPE_HDMI || type == AudioDeviceInfo.TYPE_LINE_ANALOG || type == AudioDeviceInfo.TYPE_BLE_HEADSET;
    }

    /** In the jack, as ACTION_HEADSET_PLUG and isWiredHeadsetOn say it (Android counts a USB headset too). */
    public static boolean wired(int type) {
        return type == AudioDeviceInfo.TYPE_WIRED_HEADSET || type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES || type == AudioDeviceInfo.TYPE_USB_HEADSET;
    }

    /** With a microphone of its own, which Android lists among the inputs while it is there. */
    private static boolean hasMicrophone(int type) {
        return type == AudioDeviceInfo.TYPE_WIRED_HEADSET || type == AudioDeviceInfo.TYPE_USB_HEADSET || type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO;
    }

    /** The type of the output sound goes to now (AudioDeviceInfo.TYPE_*). */
    public static int type() { return Native.audioOutput()[0]; }

    /** The output sound goes to now: the phone's loudspeaker, or what is plugged in or connected. */
    public static AudioDeviceInfo current() {
        int[] o = Native.audioOutput();
        return outputOf(o[0], o[1], Native.audioOutputName());
    }

    private static AudioDeviceInfo outputOf(int type, int id, String name) {
        return type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER ? AudioDeviceInfo.meglerSpeaker() : AudioDeviceInfo.meglerDevice(type, id, true, name);
    }

    /* (A microphone's id beside its output's: the core numbers outputs from 100 a change at a time.) */
    private static AudioDeviceInfo inputOf(int type, int id, String name) { return AudioDeviceInfo.meglerDevice(type, id + 100000, false, name); }

    /** What is plugged in or connected, as the devices Android lists for it: none for the loudspeaker; its output, and its microphone where it has one. */
    private static ArrayList<AudioDeviceInfo> external(int type, int id, String name, int flags) {
        ArrayList<AudioDeviceInfo> list = new ArrayList<>();
        if (type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER) return list;
        if ((flags & AudioManager.GET_DEVICES_OUTPUTS) != 0) list.add(outputOf(type, id, name));
        if ((flags & AudioManager.GET_DEVICES_INPUTS) != 0 && hasMicrophone(type)) list.add(inputOf(type, id, name));
        return list;
    }

    /** AudioManager.getDevices: the phone's own and what is plugged in or connected, of the kinds `flags` asks for. */
    public static AudioDeviceInfo[] devices(int flags) {
        ArrayList<AudioDeviceInfo> list = new ArrayList<>();
        int[] o = Native.audioOutput();
        if ((flags & AudioManager.GET_DEVICES_OUTPUTS) != 0) {
            list.add(AudioDeviceInfo.meglerEarpiece());
            list.add(AudioDeviceInfo.meglerSpeaker());
        }
        if ((flags & AudioManager.GET_DEVICES_INPUTS) != 0) list.add(AudioDeviceInfo.meglerMicrophone());
        list.addAll(external(o[0], o[1], Native.audioOutputName(), flags));
        return list.toArray(new AudioDeviceInfo[0]);
    }

    /** AudioManager.registerAudioDeviceCallback: told at once of every device there is (onAudioDevicesAdded, as Android tells a new callback), then of each change. */
    public static void register(AudioDeviceCallback cb, Handler handler) {
        if (cb == null) return;
        final Handler on = handler != null ? handler : new Handler(Looper.getMainLooper());
        synchronized (sCallbacks) {
            for (Object[] e : sCallbacks) if (e[0] == cb) return;
            sCallbacks.add(new Object[] { cb, on });
        }
        final AudioDeviceInfo[] all = devices(AudioManager.GET_DEVICES_ALL);
        on.post(() -> { if (registered(cb)) cb.onAudioDevicesAdded(all); });
    }

    public static void unregister(AudioDeviceCallback cb) {
        synchronized (sCallbacks) { for (int i = sCallbacks.size() - 1; i >= 0; i--) if (sCallbacks.get(i)[0] == cb) sCallbacks.remove(i); }
    }

    private static boolean registered(AudioDeviceCallback cb) {
        synchronized (sCallbacks) { for (Object[] e : sCallbacks) if (e[0] == cb) return true; }
        return false;
    }

    /** The sticky ACTION_HEADSET_PLUG as Android's audio service sends it: whether the jack has something in it, its name, whether it has a microphone. */
    public static Intent headsetPlug() {
        int[] o = Native.audioOutput();
        return headsetPlug(o[0], Native.audioOutputName());
    }

    private static Intent headsetPlug(int type, String name) {
        Intent i = new Intent(AudioManager.ACTION_HEADSET_PLUG);
        boolean in = wired(type);
        i.putExtra("state", in ? 1 : 0);
        i.putExtra("name", in ? (name != null && !name.isEmpty() ? name : type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES ? "Headphones" : "Headset") : "");
        i.putExtra("microphone", in && hasMicrophone(type) ? 1 : 0);
        return i;
    }

    private static String said(int type, String name) {
        return "type " + type + (name != null && !name.isEmpty() ? " \"" + name + "\"" : "");
    }

    /**
     * The output has become another (the Java driver, on the main thread, mg_java.c's audio_output_news): `type`, `id` and
     * `name` are the one the app knew before. The app is told as the top of this file says.
     */
    public static void changed(int type, int id, String name) {
        int[] o = Native.audioOutput();
        String nowName = Native.audioOutputName();
        android.util.Log.i("Megler", "the sound's output: " + said(type, name) + " -> " + said(o[0], nowName));
        if (personal(type) && (o[0] != type || o[1] != id)) Broadcasts.sendSystem(new Intent(AudioManager.ACTION_AUDIO_BECOMING_NOISY), 26);
        // (To the receivers registered while the app runs alone, as Android sends it: FLAG_RECEIVER_REGISTERED_ONLY.)
        if (wired(type) != wired(o[0]) || wired(o[0]) && o[1] != id) Broadcasts.sendSystem(headsetPlug(o[0], nowName), Integer.MIN_VALUE);
        final AudioDeviceInfo[] removed = external(type, id, name, AudioManager.GET_DEVICES_ALL).toArray(new AudioDeviceInfo[0]);
        final AudioDeviceInfo[] added = external(o[0], o[1], nowName, AudioManager.GET_DEVICES_ALL).toArray(new AudioDeviceInfo[0]);
        ArrayList<Object[]> targets;
        synchronized (sCallbacks) { targets = new ArrayList<>(sCallbacks); }
        for (Object[] t : targets) {
            final AudioDeviceCallback cb = (AudioDeviceCallback) t[0];
            ((Handler) t[1]).post(() -> {
                if (!registered(cb)) return;
                if (removed.length > 0) cb.onAudioDevicesRemoved(removed);
                if (added.length > 0) cb.onAudioDevicesAdded(added);
            });
        }
    }
}
