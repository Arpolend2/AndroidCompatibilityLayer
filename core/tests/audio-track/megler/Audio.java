package megler;

public final class Audio {
    public static volatile long frames;
    public static volatile boolean playing;
    public static int trackOpen(int rate, int channels) { return 1; }
    public static void trackStream(int id, int stream) {}
    public static int trackBuffer(int id, int frames) { return frames; }
    public static int trackWrite(int id, short[] data, int off, int size, boolean blocking) { throw new AssertionError("Unexpected write"); }
    public static int trackWriteBytes(int id, byte[] data, int off, int size, int encoding, boolean blocking) { return size; }
    public static int trackWriteFloat(int id, float[] data, int off, int size, boolean blocking) { throw new AssertionError("Unexpected write"); }
    public static void trackPlay(int id, boolean play) { playing = play; }
    public static void trackVolume(int id, float l, float r) {}
    public static void trackFlush(int id) {}
    public static long trackPosition(int id) { return frames; }
    public static int trackPending(int id) { return 0; }
    public static void trackClose(int id) {}
}
