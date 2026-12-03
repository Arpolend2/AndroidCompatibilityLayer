package android.media;

public final class AudioRecordTest {
    private static void check(boolean value) {
        if (!value) throw new AssertionError();
    }
    private static AudioRecord record() {
        return new AudioRecord(1, 8000, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT, 1024);
    }
    public static void main(String[] args) {
        megler.Permissions.allowed = false;
        AudioRecord denied = record();
        try {
            denied.startRecording((MediaSyncEvent) null);
            throw new AssertionError("denied recording started");
        } catch (SecurityException expected) {}
        check(megler.Native.starts == 0 && denied.getRecordingState() == AudioRecord.RECORDSTATE_STOPPED);

        megler.Permissions.allowed = true;
        AudioRecord first = record(), second = record();
        first.startRecording();
        check(megler.Native.starts == 1 && first.getRecordingState() == AudioRecord.RECORDSTATE_RECORDING);
        second.startRecording();
        check(megler.Native.starts == 2 && megler.Native.stops == 1);
        check(first.getRecordingState() == AudioRecord.RECORDSTATE_STOPPED);
        first.release();
        check(megler.Native.stops == 1);
        second.stop();
        second.stop();
        check(megler.Native.stops == 2);
        second.release();
        try {
            second.startRecording();
            throw new AssertionError("released recording started");
        } catch (IllegalStateException expected) {}
    }
}
