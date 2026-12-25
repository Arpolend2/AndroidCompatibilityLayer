package megler;

/** Decoders behind android.media.MediaCodec (core/src/drivers/mg_java_media.c): the phone's decoders, for H.264/HEVC and AAC/MP3. */
public final class MediaCodecNative {
    private MediaCodecNative() {}
    public static native boolean supported(String mime);
    /** How large and how fast a picture decoder's pictures may be on this device: out = { longer side, shorter side, frames a second at that size, 1 on the graphics processor }. */
    public static native void limits(String mime, int[] out);
    public static native long create(String mime);
    public static native boolean configure(long h, int width, int height, int rate, int channels, byte[] csd0, byte[] csd1, byte[] csd2);
    /** AAC's DRC keys from the format, before configure (Integer.MIN_VALUE for one it has not): aac-target-ref-level, aac-encoded-target-level, aac-drc-cut-level, aac-drc-boost-level, aac-drc-heavy-compression, aac-drc-effect-type. */
    public static native void setDrc(long h, int targetRefLevel, int encodedTargetLevel, int cut, int boost, int heavy, int effect);
    public static native int decode(long h, byte[] data, int len, long ptsUs, int flags);
    /** The next decoded frame in display order, 0 when none; info = { ptsUs, width, height }. */
    public static native long nextFrame(long h, long[] info);
    /** The next decoded 16-bit PCM, null when none; info = { ptsUs, sampleRate, channels }. */
    public static native byte[] nextPcm(long h, long[] info);
    public static native boolean renderFrame(long frame, android.graphics.Bitmap dst);
    public static native void videoDrawBegin();
    public static native void videoDrawEnd();
    /** A frame decoded on the graphics processor made the newest of a TextureView's texture there (SurfaceTexture.meglerGpuId): 1, for the view to draw; 2, shown already under the views; 0: renderFrame instead. */
    public static native int showFrame(long frame, int texture);
    public static native void freeFrame(long frame);
    public static native void flush(long h);
    public static native void destroy(long h);
    public static native int size(long h);
}
