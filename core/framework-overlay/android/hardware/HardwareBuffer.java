// Overlay of core/framework/gen-src/android/hardware/HardwareBuffer.java (tools/build-framework.sh), in place of the
// generated stub, which was no buffer: a Java HardwareBuffer is the native AHardwareBuffer's (core/src/ndk/mg_ahb.c), as on
// Android, where it is the Java half of the very buffer.
//
// Why. Microsoft Office (Word, Excel, PowerPoint) draws its documents into hardware buffers of its own and gives them to
// Java through AHardwareBuffer_toHardwareBuffer, where com.microsoft.office.airspace.Image wraps each in a Bitmap
// (Bitmap.wrapHardwareBuffer) to draw it. It looks the function up at its first content surface, and a lookup that
// finds nothing is an OException no one catches: each of the three apps ended so about two minutes in (issue #75).
//
// What it is: a buffer of the native side (mNativeObject, the AHardwareBuffer, of which this object holds a reference until
// close or finalize), its size, format, layers and usage as the native side describes it. create makes one there
// (AHardwareBuffer_allocate: the formats and usages mg_ahb.c makes). AHardwareBuffer_toHardwareBuffer and
// _fromHardwareBuffer go between the two (core/src/drivers/mg_java_ndk.c). Bitmap.wrapHardwareBuffer gives a bitmap of
// what the buffer holds when it is called (read as a lock for the CPU reads it): Android's shares the buffer itself.
//
// Not done: a buffer through a Parcel (written as before: megler.Parcels), and isSupported answers what create makes.
package android.hardware;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public final class HardwareBuffer implements android.os.Parcelable, java.lang.AutoCloseable {
    public static final int BGRA_1010102 = 67;
    public static final int BGRX_1010102 = 68;
    public static final int BLOB = 33;
    public static final android.os.Parcelable.Creator CREATOR = megler.Parcels.kept(android.hardware.HardwareBuffer.class);
    public static final int DS_24UI8 = 50;
    public static final int DS_FP32UI8 = 52;
    public static final int D_16 = 48;
    public static final int D_24 = 49;
    public static final int D_FP32 = 51;
    public static final int RGBA_10101010 = 59;
    public static final int RGBA_1010102 = 43;
    public static final int RGBA_12121212 = 65;
    public static final int RGBA_14141414 = 66;
    public static final int RGBA_8888 = 1;
    public static final int RGBA_FP16 = 22;
    public static final int RGBX_8888 = 2;
    public static final int RGB_565 = 4;
    public static final int RGB_888 = 3;
    public static final int RG_1212 = 63;
    public static final int RG_1414 = 64;
    public static final int RG_1616 = 58;
    public static final int R_12 = 61;
    public static final int R_14 = 62;
    public static final int R_16 = 57;
    public static final int R_8 = 56;
    public static final int S_UI8 = 53;
    public static final long USAGE_COMPOSER_OVERLAY = 2048L;
    public static final long USAGE_CPU_READ_OFTEN = 3L;
    public static final long USAGE_CPU_READ_RARELY = 2L;
    public static final long USAGE_CPU_WRITE_OFTEN = 48L;
    public static final long USAGE_CPU_WRITE_RARELY = 32L;
    public static final long USAGE_FRONT_BUFFER = 4294967296L;
    public static final long USAGE_GPU_COLOR_OUTPUT = 512L;
    public static final long USAGE_GPU_CUBE_MAP = 33554432L;
    public static final long USAGE_GPU_DATA_BUFFER = 16777216L;
    public static final long USAGE_GPU_MIPMAP_COMPLETE = 67108864L;
    public static final long USAGE_GPU_SAMPLED_IMAGE = 256L;
    public static final long USAGE_PROTECTED_CONTENT = 16384L;
    public static final long USAGE_SENSOR_DIRECT_DATA = 8388608L;
    public static final long USAGE_VIDEO_ENCODE = 65536L;
    public static final int YCBCR_420_888 = 35;
    public static final int YCBCR_P010 = 54;
    public static final int YCBCR_P210 = 60;

    /* The AHardwareBuffer (a reference of this object's), 0 once closed; what AHardwareBuffer_fromHardwareBuffer gives. */
    private long mNativeObject;
    private final int mWidth, mHeight, mFormat, mLayers;
    private final long mUsage;

    private HardwareBuffer(long buffer, int width, int height, int format, int layers, long usage) {
        mNativeObject = buffer; mWidth = width; mHeight = height; mFormat = format; mLayers = layers; mUsage = usage;
    }
    protected HardwareBuffer() { this(0, 0, 0, 0, 0, 0); }

    /** AHardwareBuffer_toHardwareBuffer's object (mg_java_ndk.c), which holds the reference it was given. */
    static HardwareBuffer meglerOf(long buffer, int width, int height, int format, int layers, long usage) {
        return new HardwareBuffer(buffer, width, height, format, layers, usage);
    }

    public static HardwareBuffer create(int width, int height, int format, int layers, long usage) {
        if (width <= 0 || height <= 0) throw new IllegalArgumentException("Invalid width or height");
        if (layers <= 0) throw new IllegalArgumentException("Invalid layer count " + layers);
        if (format == BLOB && height != 1) throw new IllegalArgumentException("Height must be 1 when using the BLOB format");
        long buffer = nCreate(width, height, format, layers, usage);
        if (buffer == 0) throw new IllegalArgumentException("Unable to create a HardwareBuffer of " + width + "x" + height + ", format " + format);
        return new HardwareBuffer(buffer, width, height, format, layers, usage);
    }
    public static HardwareBuffer createFromGraphicBuffer(android.graphics.GraphicBuffer buffer) {
        throw new UnsupportedOperationException("no GraphicBuffer here");
    }
    public static boolean isSupported(int width, int height, int format, int layers, long usage) {
        return width > 0 && height > 0 && layers == 1 && (format == RGBA_8888 || format == RGBX_8888 || format == RGB_888 || format == RGB_565 || (format == BLOB && height == 1))
            && (usage & (USAGE_PROTECTED_CONTENT | USAGE_GPU_DATA_BUFFER | USAGE_GPU_CUBE_MAP)) == 0;
    }

    public int getWidth() { checkClosed("width"); return mWidth; }
    public int getHeight() { checkClosed("height"); return mHeight; }
    public int getFormat() { checkClosed("format"); return mFormat; }
    public int getLayers() { checkClosed("layer count"); return mLayers; }
    public long getUsage() { checkClosed("usage"); return mUsage; }
    public long getId() { checkClosed("id"); return mNativeObject; }
    public synchronized boolean isClosed() { return mNativeObject == 0; }
    public synchronized void close() {
        if (mNativeObject == 0) return;
        nRelease(mNativeObject);
        mNativeObject = 0;
    }
    protected void finalize() throws Throwable {
        try { close(); } finally { super.finalize(); }
    }
    private void checkClosed(String what) {
        if (isClosed()) throw new IllegalStateException("This HardwareBuffer has been closed and its " + what + " cannot be obtained.");
    }

    /** Bitmap.wrapHardwareBuffer: what the buffer holds now, into a bitmap of its size; false when it cannot be read. */
    public synchronized boolean meglerCopyTo(android.graphics.Bitmap bitmap) {
        return mNativeObject != 0 && nCopy(mNativeObject, bitmap);
    }

    private static native long nCreate(int width, int height, int format, int layers, long usage);
    private static native void nRelease(long buffer);
    private static native boolean nCopy(long buffer, android.graphics.Bitmap bitmap);

    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel p0, int p1) { megler.Parcels.write(p0, this); }
}
